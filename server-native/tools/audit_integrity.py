#!/usr/bin/env python3
"""Read-only MiniVR SQLite/media integrity audit. Creates HTML and CSV reports."""
import argparse, csv, html, json, re, sqlite3
from collections import Counter
from pathlib import Path
from urllib.parse import unquote, urlparse

MEDIA_EXTS = {".jpg",".jpeg",".png",".webp",".avif",".mp3",".m4a",".ogg",".wav",".mp4",".webm",".glb",".gltf",".bin",".ktx2"}
FILE_RE = re.compile(r"""(?i)(?:[A-Za-z0-9_./%\\-]+\.(?:jpg|jpeg|png|webp|avif|mp3|m4a|ogg|wav|mp4|webm|glb|gltf|bin|ktx2))""")
def norm_ref(raw):
    raw = unquote(str(raw)).replace("\\", "/").strip()
    if not raw or raw.startswith(("data:", "blob:")): return None
    if "://" in raw:
        raw = urlparse(raw).path
    raw = raw.split("?",1)[0].split("#",1)[0].lstrip("/")
    for prefix in ("public/", "uploads/", "tiles/", "depth/", "guided-audio/", "music/", "objects/", "objects360/"):
        if raw.startswith(prefix):
            raw = raw[len("public/"):] if raw.startswith("public/") else raw
            break
    p = Path(raw)
    if p.is_absolute() or ".." in p.parts: return None
    return p.as_posix() if p.suffix.lower() in MEDIA_EXTS else None

def main():
    ap=argparse.ArgumentParser(description="Audit MiniVR SQLite references against public media files (read-only).")
    ap.add_argument("--db", required=True, help="Path to minivr.sqlite")
    ap.add_argument("--media", required=True, help="Path to public media root")
    ap.add_argument("--out", default="audit-report", help="Output basename (without extension)")
    args=ap.parse_args()
    db=Path(args.db).resolve(); media=Path(args.media).resolve(); out=Path(args.out).resolve()
    if not db.is_file(): ap.error(f"Database not found: {db}")
    if not media.is_dir(): ap.error(f"Media directory not found: {media}")
    con=sqlite3.connect(f"file:{db.as_posix()}?mode=ro", uri=True)
    refs={}
    scanned=0
    for (table,) in con.execute("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'"):
        cols=con.execute(f'PRAGMA table_info("{table}")').fetchall()
        textcols=[c[1] for c in cols if "CHAR" in str(c[2]).upper() or "TEXT" in str(c[2]).upper() or not str(c[2]).strip()]
        if not textcols: continue
        names=",".join('"'+c.replace('"','""')+'"' for c in textcols)
        try: rows=con.execute(f'SELECT rowid,{names} FROM "{table}"')
        except sqlite3.Error: continue
        for row in rows:
            scanned+=1; rowid=row[0]
            for col,val in zip(textcols,row[1:]):
                if not isinstance(val,str): continue
                for match in FILE_RE.findall(val):
                    rel=norm_ref(match)
                    if rel:
                        key=(rel,table,col,str(rowid))
                        refs[key]=refs.get(key,0)+1
    con.close()
    referenced=set(k[0] for k in refs)
    missing=[]
    for (rel,table,col,rowid),count in refs.items():
        if not (media/rel).is_file():
            missing.append({"status":"MISSING","path":rel,"table":table,"column":col,"rowid":rowid,"occurrences":count})
    files=[p for p in media.rglob("*") if p.is_file()]
    existing_rel={p.relative_to(media).as_posix() for p in files}
    # Orphan detection is basename-based because DBs may store URL prefixes or generated relative paths.
    referenced_basenames={Path(x).name.lower() for x in referenced}
    orphan=[{"status":"UNREFERENCED","path":p.relative_to(media).as_posix(),"table":"","column":"","rowid":"","occurrences":0}
            for p in files if p.name.lower() not in referenced_basenames]
    rows=missing+orphan
    out.parent.mkdir(parents=True,exist_ok=True)
    csvpath=out.with_suffix(".csv"); htmlpath=out.with_suffix(".html")
    with csvpath.open("w",newline="",encoding="utf-8-sig") as f:
        w=csv.DictWriter(f,fieldnames=["status","path","table","column","rowid","occurrences"]);w.writeheader();w.writerows(rows)
    counts=Counter(x["status"] for x in rows)
    body="".join("<tr>"+ "".join("<td>"+html.escape(str(x[k]))+"</td>" for k in ("status","path","table","column","rowid","occurrences"))+"</tr>" for x in rows)
    htmlpath.write_text("""<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>MiniVR — аудит целостности</title><style>body{font:14px Segoe UI,Arial;margin:28px;color:#20242a}h1{font-size:24px}.stats{display:flex;gap:12px;flex-wrap:wrap}.card{padding:14px 18px;border:1px solid #ddd;border-radius:10px}table{border-collapse:collapse;width:100%;margin-top:20px}th,td{padding:8px;border-bottom:1px solid #ddd;text-align:left;overflow-wrap:anywhere}th{background:#f4f5f7;position:sticky;top:0}input{padding:9px;width: min(500px,90%);margin:16px 0}</style><h1>MiniVR — аудит целостности данных</h1><p>База открыта только для чтения. Файлы не изменялись и не удалялись.</p><div class="stats"><div class="card">Строк БД проверено: <b>"""+str(scanned)+"""</b></div><div class="card">Файлов в media: <b>"""+str(len(files))+"""</b></div><div class="card">Отсутствующих ссылок: <b>"""+str(counts["MISSING"])+"""</b></div><div class="card">Неиспользуемых файлов (по имени): <b>"""+str(counts["UNREFERENCED"])+"""</b></div></div><input id="q" placeholder="Фильтр по имени, таблице или статусу" oninput="let q=this.value.toLowerCase();document.querySelectorAll('tbody tr').forEach(r=>r.hidden=!r.innerText.toLowerCase().includes(q))"><table><thead><tr><th>Статус</th><th>Путь</th><th>Таблица</th><th>Поле</th><th>RowID</th><th>Повторы</th></tr></thead><tbody>"""+body+"""</tbody></table></html>""",encoding="utf-8")
    print(f"Database: {db}\nMedia: {media}\nRows scanned: {scanned}\nFiles: {len(files)}\nMissing references: {len(missing)}\nUnreferenced files: {len(orphan)}\nHTML: {htmlpath}\nCSV: {csvpath}")
if __name__=="__main__": main()
