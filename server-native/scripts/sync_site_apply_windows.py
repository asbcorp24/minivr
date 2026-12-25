#!/usr/bin/env python3
"""Incrementally sync website content into the active MiniVR Windows or Linux database.

The local classroom users/groups and lesson state are deliberately not replaced.
Website media is downloaded into the configured public directory; catalog rows are
upserted with a persistent remote-to-local ID map so local-only rows survive ID collisions.
"""
import argparse, datetime, json, pathlib, shutil, sqlite3, sys, tempfile, time
from urllib.parse import urlsplit

import sync_site_windows as transport

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, 'reconfigure'):
        _stream.reconfigure(encoding='utf-8', errors='replace')

CONTENT_TABLES = (
    "tour_categories", "panoramas", "tours", "tour_scenes", "hotspots",
    "music_tracks", "panorama_3d_objects", "edu_items", "edu_tour_settings",
)
REQUIRED = {"tour_categories", "panoramas", "tours", "tour_scenes", "music_tracks"}

def log(message):
    print(message, flush=True)

def qi(name):
    if not name.replace("_", "").isalnum():
        raise ValueError("Unsafe SQL identifier")
    return '"' + name.replace('"', '""') + '"'

def table_exists(db, name):
    return db.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name=?", (name,)).fetchone() is not None

def table_info(db, name):
    return db.execute("PRAGMA table_info(" + qi(name) + ")").fetchall()

def primary_key(info):
    return [r[1] for r in sorted((x for x in info if x[5]), key=lambda x: x[5])]

def mapped_id(db, table, remote_id):
    if remote_id is None:
        return None
    row = db.execute("SELECT local_key FROM _site_sync_map WHERE table_name=? AND remote_key=?",
                     (table, json.dumps(remote_id, ensure_ascii=False, separators=(",", ":")))).fetchone()
    return int(json.loads(row[0])) if row else int(remote_id)

def map_key(db, table, remote_key, local_key):
    db.execute("INSERT INTO _site_sync_map(table_name,remote_key,local_key) VALUES(?,?,?) "
               "ON CONFLICT(table_name,remote_key) DO UPDATE SET local_key=excluded.local_key",
               (table, json.dumps(remote_key, ensure_ascii=False, separators=(",", ":")),
                json.dumps(local_key, ensure_ascii=False, separators=(",", ":"))))

def remap_row(db, table, row):
    r = dict(row)
    if table == "tours":
        r["category_id"] = mapped_id(db, "tour_categories", r.get("category_id")) if r.get("category_id") is not None else None
        # start_scene_id is mapped after all tour_scenes have been processed.
        r["start_scene_id"] = None
    elif table == "tour_scenes":
        r["tour_id"] = mapped_id(db, "tours", r["tour_id"])
        r["panorama_id"] = mapped_id(db, "panoramas", r["panorama_id"])
    elif table == "hotspots":
        r["scene_id"] = mapped_id(db, "tour_scenes", r["scene_id"])
        if r.get("target_scene_id") is not None:
            r["target_scene_id"] = mapped_id(db, "tour_scenes", r["target_scene_id"])
    elif table == "panorama_3d_objects":
        r["panorama_id"] = mapped_id(db, "panoramas", r["panorama_id"])
    elif table == "edu_items":
        r["tour_id"] = mapped_id(db, "tours", r["tour_id"])
        if int(r.get("scene_id") or 0) != 0:
            r["scene_id"] = mapped_id(db, "tour_scenes", r["scene_id"])
    elif table == "edu_tour_settings":
        r["tour_id"] = mapped_id(db, "tours", r["tour_id"])
    return r

def natural_row(db, table, row):
    keys = {
        "tour_categories": ("slug",),
        "panoramas": ("slug",),
        "tours": ("slug",),
        "tour_scenes": ("tour_id", "panorama_id"),
        "hotspots": ("scene_id", "label", "type"),
        "music_tracks": ("title", "artist"),
        "panorama_3d_objects": ("panorama_id", "name"),
        "edu_items": ("tour_id", "scene_id", "kind", "body"),
        "edu_tour_settings": ("tour_id",),
    }.get(table)
    if not keys or any(k not in row for k in keys):
        return None
    if any(row[k] is None for k in keys):
        return None
    where = " AND ".join(qi(k) + " IS ?" for k in keys)
    return db.execute("SELECT * FROM " + qi(table) + " WHERE " + where + " LIMIT 1",
                      tuple(row[k] for k in keys)).fetchone()

def merge_snapshot(local_path, snapshot_path, backup_dir):
    local = sqlite3.connect(local_path, timeout=30)
    local.row_factory = sqlite3.Row
    remote = sqlite3.connect(snapshot_path)
    remote.row_factory = sqlite3.Row
    local.execute("PRAGMA busy_timeout=30000")
    local.execute("PRAGMA foreign_keys=ON")
    try:
        present = {r[0] for r in remote.execute("SELECT name FROM sqlite_master WHERE type='table'")}
        missing = REQUIRED - present
        if missing:
            raise ValueError("Website snapshot missing tables: " + ", ".join(sorted(missing)))
        backup_dir.mkdir(parents=True, exist_ok=True)
        stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
        backup_path = backup_dir / ("minivr-before-site-sync-" + stamp + ".sqlite")
        backup = sqlite3.connect(backup_path)
        try:
            local.backup(backup)
        finally:
            backup.close()
        log("Резервная копия локальной базы: " + str(backup_path))

        local.execute("BEGIN IMMEDIATE")
        local.execute("CREATE TABLE IF NOT EXISTS _site_sync_map("
                      "table_name TEXT NOT NULL,remote_key TEXT NOT NULL,local_key TEXT NOT NULL,"
                      "PRIMARY KEY(table_name,remote_key))")

        id_maps = {}
        counts = {}
        for table in CONTENT_TABLES:
            if not table_exists(remote, table) or not table_exists(local, table):
                continue
            rinfo = table_info(remote, table)
            linfo = table_info(local, table)
            rpk = primary_key(rinfo)
            lpk = primary_key(linfo)
            if not rpk or rpk != lpk:
                log("Пропуск таблицы без совместимого первичного ключа: " + table)
                continue
            rcols = [x[1] for x in rinfo]
            lcols = {x[1] for x in linfo}
            # Evolve the local catalog schema additively. New website fields are
            # nullable locally so existing local-only rows remain valid.
            for column in rinfo:
                name = column[1]
                if name not in lcols:
                    declaration = qi(name) + ((" " + column[2]) if column[2] else "")
                    # Do not copy a server default expression into ALTER TABLE:
                    # SQLite rejects non-constant defaults on populated tables.
                    local.execute("ALTER TABLE " + qi(table) + " ADD COLUMN " + declaration)
                    lcols.add(name)
            cols = [c for c in rcols if c in lcols]
            if not set(rpk).issubset(cols):
                continue
            changed = 0
            for raw in remote.execute("SELECT " + ",".join(qi(c) for c in rcols) + " FROM " + qi(table)):
                original = dict(raw)
                remote_key = [original[k] for k in rpk]
                remote_scalar = remote_key[0] if len(remote_key) == 1 else remote_key
                row = remap_row(local, table, original)

                mapped = local.execute("SELECT local_key FROM _site_sync_map WHERE table_name=? AND remote_key=?",
                    (table, json.dumps(remote_scalar, ensure_ascii=False, separators=(",", ":")))).fetchone()
                target = None
                if mapped:
                    target_key = json.loads(mapped[0])
                    target = target_key[0] if isinstance(target_key, list) and len(target_key) == 1 else target_key
                else:
                    pk_where = " AND ".join(qi(k) + " IS ?" for k in rpk)
                    current = local.execute("SELECT * FROM " + qi(table) + " WHERE " + pk_where,
                                            tuple(row[k] for k in rpk)).fetchone()
                    natural = natural_row(local, table, row)
                    if natural:
                        target = [natural[k] for k in rpk]
                    elif current:
                        if "id" not in rpk:
                            # The remote row's natural identity is different; keep the local row.
                            target = None
                        else:
                            next_id = local.execute("SELECT COALESCE(MAX(id),0)+1 FROM " + qi(table)).fetchone()[0]
                            target = [int(next_id) if k == "id" else row[k] for k in rpk]
                    else:
                        target = [row[k] for k in rpk]

                if target is None:
                    log("Локальная запись сохранена из-за конфликта ключа: " + table + " " + str(remote_scalar))
                    continue
                if not isinstance(target, list):
                    target = [target]
                for k, value in zip(rpk, target):
                    row[k] = value
                insert_cols = [c for c in cols if c in row]
                marks = ",".join("?" for _ in insert_cols)
                updates = [c for c in insert_cols if c not in rpk]
                sql = "INSERT INTO " + qi(table) + "(" + ",".join(qi(c) for c in insert_cols) + ") VALUES(" + marks + ")"
                if updates:
                    sql += " ON CONFLICT(" + ",".join(qi(c) for c in rpk) + ") DO UPDATE SET " + ",".join(qi(c)+"=excluded."+qi(c) for c in updates)
                else:
                    sql += " ON CONFLICT(" + ",".join(qi(c) for c in rpk) + ") DO NOTHING"
                local.execute(sql, tuple(row[c] for c in insert_cols))
                local_key = [row[k] for k in rpk]
                local_scalar = local_key[0] if len(local_key) == 1 else local_key
                map_key(local, table, remote_scalar, local_scalar)
                changed += 1
            counts[table] = changed
            log(table + ": синхронизировано записей " + str(changed))

        # Restore tour start-scene pointers after scene IDs have been mapped.
        if table_exists(remote, "tours") and table_exists(local, "tours") and table_exists(remote, "tour_scenes"):
            for t in remote.execute("SELECT id,start_scene_id FROM tours WHERE start_scene_id IS NOT NULL"):
                local_tour = mapped_id(local, "tours", t["id"])
                local_scene = mapped_id(local, "tour_scenes", t["start_scene_id"])
                local.execute("UPDATE tours SET start_scene_id=? WHERE id=?", (local_scene, local_tour))

        local.commit()
        result = local.execute("PRAGMA integrity_check").fetchone()[0]
        if result != "ok":
            raise ValueError("SQLite integrity check failed after sync: " + str(result))
        return counts, backup_path
    except Exception:
        if local.in_transaction:
            local.rollback()
        raise
    finally:
        remote.close()
        local.close()

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--config", type=pathlib.Path, required=True)
    p.add_argument("--root", type=pathlib.Path, required=True)
    p.add_argument("--schema", type=pathlib.Path, required=True)
    p.add_argument("--delay", type=int, default=20)
    a = p.parse_args()
    cfg = json.loads(a.config.read_text(encoding="utf-8"))
    site = str(cfg.get("site", "https://vr.specdpo.ru")).rstrip("/")
    token = str(cfg.get("token", ""))
    u = urlsplit(site)
    if u.scheme != "https" or not u.hostname or u.username or u.password or u.query or u.fragment or u.path:
        raise ValueError("Укажите HTTPS-адрес сайта без пути")
    if len(token) != 64 or any(c not in "0123456789abcdef" for c in token):
        raise ValueError("Неверный токен синхронизации")
    root = a.root.resolve()
    database = pathlib.Path(cfg.get("database", "data/minivr.sqlite"))
    if not database.is_absolute():
        database = root / database
    media_root = pathlib.Path(cfg.get("media_root", "public"))
    if not media_root.is_absolute():
        media_root = root / media_root
    if not database.is_file():
        raise FileNotFoundError("Локальная база не найдена: " + str(database))
    # Keep lock and backups beside the active database. This works for both
    # portable Windows folders and system-wide Linux installs.
    data_dir = database.parent
    lock_path = data_dir / "site-sync.lock"
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    with lock_path.open("a+b") as lock:
        if sys.platform == "win32":
            import msvcrt
            lock.seek(0, 2)
            if lock.tell() == 0:
                lock.write(b"0"); lock.flush()
            lock.seek(0)
            try: msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError: raise RuntimeError("Синхронизация уже выполняется")
        else:
            import fcntl
            try: fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError: raise RuntimeError("Синхронизация уже выполняется")

        fd, name = tempfile.mkstemp(prefix="site-snapshot-", suffix=".sqlite", dir=database.parent)
        import os
        os.close(fd)
        snapshot = pathlib.Path(name)
        try:
            log("Проверка обновлений на сайте " + site)
            log("Получение снимка каталога и настроек...")
            transport.snapshot(site, token, snapshot, a.schema)
            log("Загрузка изменённых изображений, тайлов и аудиофайлов...")
            transport.media(site, token, media_root, a.delay)
            log("Слияние данных с локальной базой (локальные пользователи и группы сохраняются)...")
            counts, backup = merge_snapshot(database, snapshot, data_dir / "backups")
            log("Готово. Обновлены таблицы: " + ", ".join(k + "=" + str(v) for k,v in counts.items()))
            log("Локальная база проверена. Резервная копия: " + str(backup))
        finally:
            snapshot.unlink(missing_ok=True)

if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        raise SystemExit("Синхронизация остановлена.")
    except Exception as e:
        log("ОШИБКА: " + str(e))
        raise SystemExit(1)
