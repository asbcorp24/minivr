<?php
declare(strict_types=1);

require_once __DIR__ . '/../config.php';
require_once __DIR__ . '/mysql-db.php';

function dbConnection(bool $reconnect=false): PDO
{
    static $db = null;

    if ($reconnect) $db=null;
    if ($db instanceof PDO) {
        return $db;
    }

    $config=dbMysqlConfig();
    if(($config['driver']??'sqlite')==='mysql')return $db=dbMysqlConnect($config);

    $dir = dirname(DB_PATH);
    if (!is_dir($dir)) {
        mkdir($dir, 0775, true);
    }

    $db = new PDO(
        'sqlite:' . DB_PATH,
        null,
        null,
        [
            PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
            PDO::ATTR_TIMEOUT => 5,
            PDO::ATTR_DEFAULT_FETCH_MODE => PDO::FETCH_ASSOC,
        ]
    );

    $db->exec("PRAGMA busy_timeout=5000");
    return $db;
}

/** Only retry native MySQL connection-loss errors, never arbitrary SQL errors. */
function dbConnectionLost(Throwable $e):bool {
    return $e instanceof PDOException && in_array((int)($e->errorInfo[1]??0),[2006,2013],true);
}
/** Call only outside a transaction, after slow filesystem/image work. */
function dbEnsureAlive(PDO $db):PDO {
    if(!dbIsMysql($db))return $db;
    try{$db->query('SELECT 1')->closeCursor();return $db;}
    catch(PDOException $e){if(!dbConnectionLost($e))throw $e;return dbConnection(true);}
}

function db(): PDO
{
    static $initialized = false;
    $db = dbConnection();
    if ($initialized || dbIsMysql($db)) return $db;
    dbInitializeSqlite($db);
    $initialized=true;
    return $db;
}

function dbInitializeSqlite(PDO $db):void
{
    $db->exec("
        CREATE TABLE IF NOT EXISTS panoramas (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title TEXT NOT NULL,
            slug TEXT UNIQUE NOT NULL,
            description TEXT DEFAULT '',
            image TEXT NOT NULL,
            preview TEXT,
            published INTEGER NOT NULL DEFAULT 1,
            projection TEXT NOT NULL DEFAULT '360',
            stereo TEXT NOT NULL DEFAULT 'mono',
            created_at TEXT DEFAULT CURRENT_TIMESTAMP
        );

        CREATE TABLE IF NOT EXISTS tours (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title TEXT NOT NULL,
            slug TEXT UNIQUE NOT NULL,
            description TEXT DEFAULT '',
            cover TEXT,
            published INTEGER NOT NULL DEFAULT 1,
            created_at TEXT DEFAULT CURRENT_TIMESTAMP
        );

        CREATE TABLE IF NOT EXISTS tour_scenes (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            tour_id INTEGER NOT NULL,
            panorama_id INTEGER NOT NULL,
            title TEXT,
            sort_order INTEGER DEFAULT 0,
            FOREIGN KEY(tour_id) REFERENCES tours(id) ON DELETE CASCADE,
            FOREIGN KEY(panorama_id) REFERENCES panoramas(id) ON DELETE CASCADE
        );

        CREATE TABLE IF NOT EXISTS hotspots (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            scene_id INTEGER NOT NULL,
            target_scene_id INTEGER,
            label TEXT NOT NULL,
            yaw REAL NOT NULL DEFAULT 0,
            pitch REAL NOT NULL DEFAULT 0,
            type TEXT NOT NULL DEFAULT 'scene',
            content TEXT DEFAULT '',
            FOREIGN KEY(scene_id) REFERENCES tour_scenes(id) ON DELETE CASCADE
        );

        CREATE TABLE IF NOT EXISTS embed_links (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            kind TEXT NOT NULL CHECK(kind IN ('panorama', 'tour')),
            target_id INTEGER NOT NULL,
            token_hash TEXT NOT NULL UNIQUE,
            label TEXT NOT NULL DEFAULT '',
            created_at TEXT DEFAULT CURRENT_TIMESTAMP,
            revoked_at TEXT DEFAULT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_embed_links_target
            ON embed_links(kind, target_id);

        CREATE TABLE IF NOT EXISTS panorama_tags (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL COLLATE NOCASE UNIQUE
        );

        CREATE TABLE IF NOT EXISTS panorama_tag_map (
            panorama_id INTEGER NOT NULL,
            tag_id INTEGER NOT NULL,
            PRIMARY KEY(panorama_id, tag_id)
        );

        CREATE INDEX IF NOT EXISTS idx_panorama_tag_map_tag
            ON panorama_tag_map(tag_id);

        CREATE TABLE IF NOT EXISTS objects360 (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title TEXT NOT NULL,
            description TEXT NOT NULL DEFAULT '',
            published INTEGER NOT NULL DEFAULT 1,
            created_at TEXT DEFAULT CURRENT_TIMESTAMP
        );

        CREATE TABLE IF NOT EXISTS object360_views (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            object_id INTEGER NOT NULL,
            direction TEXT NOT NULL CHECK(direction IN ('front','back','left','right','top','bottom')),
            image_path TEXT NOT NULL,
            depth_path TEXT NOT NULL,
            width INTEGER NOT NULL DEFAULT 1024,
            height INTEGER NOT NULL DEFAULT 1024,
            UNIQUE(object_id,direction),
            FOREIGN KEY(object_id) REFERENCES objects360(id) ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_object360_views_object
            ON object360_views(object_id);
    ");

    $db->exec("
        CREATE TABLE IF NOT EXISTS object360_cylinders (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            scene_id INTEGER NOT NULL,
            title TEXT NOT NULL DEFAULT '',
            yaw REAL NOT NULL DEFAULT 0,
            pitch REAL NOT NULL DEFAULT 0,
            distance REAL NOT NULL DEFAULT 5,
            scale REAL NOT NULL DEFAULT 1,
            sort_order INTEGER NOT NULL DEFAULT 0,
            FOREIGN KEY(scene_id) REFERENCES objects360(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS object360_cylinder_views (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            cylinder_id INTEGER NOT NULL,
            direction TEXT NOT NULL CHECK(direction IN ('front','right','back','left','top','bottom')),
            image_path TEXT NOT NULL,
            depth_path TEXT NOT NULL,
            width INTEGER NOT NULL DEFAULT 1024,
            height INTEGER NOT NULL DEFAULT 1024,
            UNIQUE(cylinder_id,direction),
            FOREIGN KEY(cylinder_id) REFERENCES object360_cylinders(id) ON DELETE CASCADE
        );
        CREATE INDEX IF NOT EXISTS idx_object360_cylinders_scene ON object360_cylinders(scene_id);
        CREATE INDEX IF NOT EXISTS idx_object360_cylinder_views_cylinder ON object360_cylinder_views(cylinder_id);
    ");


    // Object 360 supports 4- or 8-angle turntable sets. Migrate legacy six-name
    // direction constraint to numeric angle keys while preserving existing rows.
    $viewSql = (string)$db->query("SELECT sql FROM sqlite_master WHERE type='table' AND name='object360_cylinder_views'")->fetchColumn();
    if ($viewSql && str_contains($viewSql, "CHECK(direction IN ('front'")) {
        $db->beginTransaction();
        try {
            $db->exec("ALTER TABLE object360_cylinder_views RENAME TO object360_cylinder_views_legacy");
            $db->exec("CREATE TABLE object360_cylinder_views (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                cylinder_id INTEGER NOT NULL,
                direction TEXT NOT NULL,
                image_path TEXT NOT NULL,
                depth_path TEXT NOT NULL,
                width INTEGER NOT NULL DEFAULT 1024,
                height INTEGER NOT NULL DEFAULT 1024,
                UNIQUE(cylinder_id,direction),
                FOREIGN KEY(cylinder_id) REFERENCES object360_cylinders(id) ON DELETE CASCADE
            )");
            $db->exec("INSERT INTO object360_cylinder_views(id,cylinder_id,direction,image_path,depth_path,width,height)
                SELECT id,cylinder_id,CASE direction WHEN 'front' THEN '0' WHEN 'right' THEN '60' WHEN 'back' THEN '120' WHEN 'left' THEN '180' WHEN 'top' THEN '240' WHEN 'bottom' THEN '300' END,image_path,depth_path,width,height FROM object360_cylinder_views_legacy");
            $db->exec("DROP TABLE object360_cylinder_views_legacy");
            $db->commit();
        } catch (Throwable $e) { $db->rollBack(); throw $e; }
    } elseif ($db->query("SELECT 1 FROM object360_cylinder_views WHERE direction IN ('front','right','back','left','top','bottom') LIMIT 1")->fetchColumn()) {
        // Convert rows if a prior deployment already has unconstrained text keys.
        $db->exec("UPDATE object360_cylinder_views SET direction=CASE direction WHEN 'front' THEN '0' WHEN 'right' THEN '60' WHEN 'back' THEN '120' WHEN 'left' THEN '180' WHEN 'top' THEN '240' WHEN 'bottom' THEN '300' ELSE direction END WHERE direction IN ('front','right','back','left','top','bottom')");
    }
    $cylinderCols = array_column($db->query("PRAGMA table_info(object360_cylinders)")->fetchAll(), 'name');
    if (!in_array('view_count', $cylinderCols, true)) $db->exec("ALTER TABLE object360_cylinders ADD COLUMN view_count INTEGER NOT NULL DEFAULT 4");

    $object360Columns = array_column($db->query("PRAGMA table_info(objects360)")->fetchAll(), 'name');
    if (!in_array('environment_path', $object360Columns, true)) {
        $db->exec("ALTER TABLE objects360 ADD COLUMN environment_path TEXT NOT NULL DEFAULT ''");
    }

    $cols = $db->query("PRAGMA table_info(panoramas)")->fetchAll();
    $names = array_column($cols, 'name');

    if (!in_array('projection', $names, true)) {
        $db->exec("ALTER TABLE panoramas ADD COLUMN projection TEXT NOT NULL DEFAULT '360'");
    }

    if (!in_array('stereo', $names, true)) {
        $db->exec("ALTER TABLE panoramas ADD COLUMN stereo TEXT NOT NULL DEFAULT 'mono'");
    }

    if (!in_array('effects', $names, true)) {
        $db->exec("ALTER TABLE panoramas ADD COLUMN effects TEXT NOT NULL DEFAULT '{}'");
    }

    $tourCols = $db->query("PRAGMA table_info(tours)")->fetchAll();
    $tourNames = array_column($tourCols, 'name');

    if (!in_array('start_scene_id', $tourNames, true)) {
        $db->exec("ALTER TABLE tours ADD COLUMN start_scene_id INTEGER");
    }

    $hotspotColumns=array_column($db->query("PRAGMA table_info(hotspots)")->fetchAll(),'name');
    if(!in_array('image_stereo',$hotspotColumns,true))$db->exec("ALTER TABLE hotspots ADD COLUMN image_stereo TEXT NOT NULL DEFAULT 'mono'");
    if(!in_array('depth_map',$hotspotColumns,true))$db->exec("ALTER TABLE hotspots ADD COLUMN depth_map TEXT DEFAULT NULL");
    // A narration sequence belongs to a tour scene, not to its shared panorama.
    $sceneColumns=array_column($db->query("PRAGMA table_info(tour_scenes)")->fetchAll(),'name');
    if(!in_array('guided_points',$sceneColumns,true)){
        $db->exec("ALTER TABLE tour_scenes ADD COLUMN guided_points TEXT");
        // Preserve existing authored stops by copying them into independent scene records.
        $rows=$db->query("SELECT ts.id,p.effects FROM tour_scenes ts JOIN panoramas p ON p.id=ts.panorama_id")->fetchAll();
        $update=$db->prepare("UPDATE tour_scenes SET guided_points=? WHERE id=?");
        foreach($rows as $row){
            $effects=json_decode((string)$row['effects'],true);
            $points=is_array($effects['guidedPoints']??null)?$effects['guidedPoints']:[];
            $update->execute([json_encode($points,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES),(int)$row['id']]);
        }
    }
    // A scene-level voice-over is independent from both music and guided stops.
    if (!in_array('camera_keyframes', $sceneColumns, true)) $db->exec("ALTER TABLE tour_scenes ADD COLUMN camera_keyframes TEXT NOT NULL DEFAULT '[]'");
    if (!in_array('scene_audio', $sceneColumns, true)) {
        $db->exec("ALTER TABLE tour_scenes ADD COLUMN scene_audio TEXT NOT NULL DEFAULT ''");
    }
    if (!in_array('duration_seconds', $sceneColumns, true)) {
        $db->exec('ALTER TABLE tour_scenes ADD COLUMN duration_seconds INTEGER DEFAULT NULL');
    }
    // Positions belong to tour stops, so shared panorama assets stay reusable.
    foreach (['start_yaw','start_pitch','start_fov'] as $column) {
        if (!in_array($column, $sceneColumns, true)) $db->exec("ALTER TABLE tour_scenes ADD COLUMN $column REAL DEFAULT NULL");
    }
    if (!in_array('geo_lat', $sceneColumns, true)) {
        $db->exec('ALTER TABLE tour_scenes ADD COLUMN geo_lat REAL DEFAULT NULL');
    }
    if (!in_array('geo_lng', $sceneColumns, true)) {
        $db->exec('ALTER TABLE tour_scenes ADD COLUMN geo_lng REAL DEFAULT NULL');
    }
    if ($db->query("SELECT 1 FROM tour_scenes WHERE guided_points IS NULL LIMIT 1")->fetchColumn()) {
        $db->exec("UPDATE tour_scenes SET guided_points='[]' WHERE guided_points IS NULL");
    }
}
