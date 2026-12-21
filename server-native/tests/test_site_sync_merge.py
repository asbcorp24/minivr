import pathlib, sqlite3, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from sync_site_apply_windows import merge_snapshot

def make_db(path, remote=False):
    db = sqlite3.connect(path)
    db.executescript("""
    CREATE TABLE tour_categories(id INTEGER PRIMARY KEY,title TEXT,slug TEXT,description TEXT,cover TEXT,published INTEGER,sort_order INTEGER,created_at TEXT);
    CREATE TABLE panoramas(id INTEGER PRIMARY KEY,title TEXT,slug TEXT,description TEXT,image TEXT,preview TEXT,published INTEGER,projection TEXT,stereo TEXT,effects TEXT,created_at TEXT);
    CREATE TABLE tours(id INTEGER PRIMARY KEY,title TEXT,slug TEXT,description TEXT,cover TEXT,published INTEGER,start_scene_id INTEGER,category_id INTEGER,created_at TEXT);
    CREATE TABLE tour_scenes(id INTEGER PRIMARY KEY,tour_id INTEGER,panorama_id INTEGER,title TEXT,sort_order INTEGER,guided_points TEXT,camera_keyframes TEXT,scene_audio TEXT,duration_seconds INTEGER,start_yaw REAL,start_pitch REAL,start_fov REAL,geo_lat REAL,geo_lng REAL);
    CREATE TABLE hotspots(id INTEGER PRIMARY KEY,scene_id INTEGER,target_scene_id INTEGER,label TEXT,yaw REAL,pitch REAL,type TEXT,content TEXT,image_stereo TEXT,depth_map TEXT);
    CREATE TABLE music_tracks(id INTEGER PRIMARY KEY,title TEXT,artist TEXT,file_path TEXT,sort_order INTEGER,is_active INTEGER,created_at TEXT);
    CREATE TABLE panorama_3d_objects(id INTEGER PRIMARY KEY,panorama_id INTEGER,name TEXT,file_url TEXT,format TEXT,settings TEXT,sort_order INTEGER,created_at TEXT);
    CREATE TABLE edu_items(id INTEGER PRIMARY KEY,tour_id INTEGER,scene_id INTEGER,kind TEXT,body TEXT);
    CREATE TABLE edu_tour_settings(tour_id INTEGER PRIMARY KEY,launch_mode TEXT);
    CREATE TABLE users(id INTEGER PRIMARY KEY,username TEXT,display_name TEXT);
    CREATE TABLE teaching_groups(id INTEGER PRIMARY KEY,name TEXT);
    """)
    if remote:
        db.executescript("""
        INSERT INTO tour_categories VALUES(1,'История','history','Описание','/uploads/cat.webp',1,1,'2026-01-01');
        INSERT INTO panoramas VALUES(1,'Кремль','kremlin','Описание','/uploads/new.webp','/uploads/new-card.webp',1,'360','mono','{}','2026-01-01');
        INSERT INTO panoramas VALUES(2,'Новая панорама','site-new','Описание','/uploads/new2.webp','/uploads/new2-card.webp',1,'360','mono','{}','2026-01-01');
        INSERT INTO tours VALUES(1,'История России','history-tour','Описание','',1,1,1,'2026-01-01');
        INSERT INTO tours VALUES(2,'Новая экскурсия','site-tour','Описание','',1,2,1,'2026-01-01');
        INSERT INTO tour_scenes VALUES(1,1,1,'Кремль',0,'[]','[]','/uploads/guide.mp3',60,0,0,75,NULL,NULL);
        INSERT INTO tour_scenes VALUES(2,2,2,'Новая панорама',0,'[]','[]','/uploads/guide2.mp3',60,0,0,75,NULL,NULL);
        INSERT INTO hotspots VALUES(1,1,NULL,'Точка',10,5,'info','Текст','mono',NULL);
        INSERT INTO music_tracks VALUES(1,'Музыка','Автор','/uploads/music-new.mp3',0,1,'2026-01-01');
        INSERT INTO panorama_3d_objects VALUES(1,2,'Модель','/uploads/model.glb','glb','{}',0,'2026-01-01');
        INSERT INTO edu_items VALUES(1,2,2,'find','{}');
        INSERT INTO edu_tour_settings VALUES(2,'manual');
        """)
    else:
        db.executescript("""
        INSERT INTO tour_categories VALUES(1,'История старая','history','',NULL,1,1,'2025-01-01');
        INSERT INTO tour_categories VALUES(2,'Локальная категория','local-category','',NULL,1,2,'2025-01-01');
        INSERT INTO panoramas VALUES(1,'Кремль старый','kremlin','','/uploads/old.webp','',1,'360','mono','{}','2025-01-01');
        INSERT INTO panoramas VALUES(2,'Локальная панорама','local-panorama','','/uploads/local.webp','',1,'360','mono','{}','2025-01-01');
        INSERT INTO tours VALUES(1,'История старая','history-tour','',NULL,1,1,1,'2025-01-01');
        INSERT INTO tours VALUES(2,'Локальная экскурсия','local-tour','',NULL,1,NULL,2,'2025-01-01');
        INSERT INTO tour_scenes VALUES(1,1,1,'Кремль',0,'[]','[]','',60,0,0,75,NULL,NULL);
        INSERT INTO tour_scenes VALUES(2,2,2,'Локальная сцена',0,'[]','[]','',60,0,0,75,NULL,NULL);
        INSERT INTO music_tracks VALUES(1,'Музыка','Автор','/uploads/old.mp3',0,1,'2025-01-01');
        INSERT INTO users VALUES(7,'local-teacher','Локальный преподаватель');
        INSERT INTO teaching_groups VALUES(7,'Локальная группа');
        """)
    db.commit()
    db.close()

def check(ok, message):
    if not ok:
        raise AssertionError(message)

with tempfile.TemporaryDirectory() as td:
    root = pathlib.Path(td)
    local_path, remote_path = root/'local.sqlite', root/'remote.sqlite'
    make_db(local_path)
    make_db(remote_path, remote=True)
    remote_db = sqlite3.connect(remote_path)
    remote_db.execute('ALTER TABLE panoramas ADD COLUMN quality_note TEXT')
    remote_db.execute("UPDATE panoramas SET quality_note='Обновлённое качество' WHERE slug='site-new'")
    remote_db.commit(); remote_db.close()
    counts, backup = merge_snapshot(local_path, remote_path, root/'backups')
    check(backup.is_file(), 'backup created')
    db = sqlite3.connect(local_path)
    check(db.execute("SELECT title FROM panoramas WHERE slug='kremlin'").fetchone()[0]=='Кремль', 'existing site panorama updated')
    check(db.execute("SELECT image FROM panoramas WHERE slug='kremlin'").fetchone()[0]=='/uploads/new.webp', 'improved panorama image reference updated')
    remote_new = db.execute("SELECT id FROM panoramas WHERE slug='site-new'").fetchone()[0]
    check(remote_new != 2, 'remote ID collision remapped')
    check('quality_note' in {r[1] for r in db.execute('PRAGMA table_info(panoramas)')}, 'new website column added locally')
    check(db.execute("SELECT quality_note FROM panoramas WHERE id=?", (remote_new,)).fetchone()[0]=='Обновлённое качество', 'new website column value merged')
    check(db.execute("SELECT title FROM panoramas WHERE slug='local-panorama'").fetchone()[0]=='Локальная панорама', 'local-only panorama retained')
    local_tour = db.execute("SELECT id FROM tours WHERE slug='site-tour'").fetchone()[0]
    check(local_tour != 2, 'remote tour collision remapped')
    remote_scene = db.execute("SELECT id,tour_id,panorama_id FROM tour_scenes WHERE title='Новая панорама'").fetchone()
    check(remote_scene[1]==local_tour and remote_scene[2]==remote_new, 'scene references remapped')
    start_scene = db.execute("SELECT start_scene_id FROM tours WHERE id=?", (local_tour,)).fetchone()[0]
    check(start_scene==remote_scene[0], 'tour start scene reference remapped')
    check(db.execute("SELECT scene_audio FROM tour_scenes WHERE id=?", (remote_scene[0],)).fetchone()[0]=='/uploads/guide2.mp3', 'audio guide path synced')
    check(db.execute("SELECT file_path FROM music_tracks WHERE id=1").fetchone()[0]=='/uploads/music-new.mp3', 'music metadata updated')
    check(db.execute("SELECT name FROM panorama_3d_objects").fetchone()[0]=='Модель', '3D object metadata synced')
    check(db.execute("SELECT COUNT(*) FROM edu_items").fetchone()[0]==1, 'education tasks synced')
    check(db.execute("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?", (local_tour,)).fetchone()[0]=='manual', 'education settings synced')
    check(db.execute("SELECT display_name FROM users WHERE id=7").fetchone()[0]=='Локальный преподаватель', 'local teacher retained')
    check(db.execute("SELECT name FROM teaching_groups WHERE id=7").fetchone()[0]=='Локальная группа', 'local group retained')
    check(db.execute("SELECT title FROM tours WHERE slug='local-tour'").fetchone()[0]=='Локальная экскурсия', 'local-only tour retained')
    db.close()
    merge_snapshot(local_path, remote_path, root/'backups')
    db=sqlite3.connect(local_path)
    check(db.execute("SELECT COUNT(*) FROM panoramas WHERE slug='site-new'").fetchone()[0]==1, 'repeat sync does not duplicate remapped panorama')
    check(db.execute("SELECT COUNT(*) FROM tours WHERE slug='site-tour'").fetchone()[0]==1, 'repeat sync does not duplicate remapped tour')
    db.close()
print("site sync merge tests OK")
