<?php
declare(strict_types=1);
require_once __DIR__.'/db.php';


/** Make a consistent snapshot, including committed WAL data, on SQLite <3.27.
 * The legacy path reads the original through an attached database and writes
 * only to a new private database. A single transaction pins the read snapshot.
 */
function sqliteMigrationSnapshot(string $source,string $destination,bool $forceLegacy=false):void {
    if(!is_file($source)||file_exists($destination))throw new RuntimeException('Invalid snapshot paths');
    $opts=[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC];
    $original=new PDO('sqlite:'.$source,null,null,$opts);
    $original->exec('PRAGMA busy_timeout=10000');
    $version=(string)$original->query('SELECT sqlite_version()')->fetchColumn();
    if(!$forceLegacy&&version_compare($version,'3.27.0','>=')){
        $original->exec('VACUUM INTO '.$original->quote($destination));
        return;
    }
    $original=null;
    $db=new PDO('sqlite:'.$destination,null,null,$opts);
    $db->exec('PRAGMA busy_timeout=10000');
    $db->exec('PRAGMA foreign_keys=OFF');
    $db->exec('ATTACH DATABASE '.$db->quote($source).' AS source_db');
    $quote=static fn(string $name):string=>'"'.str_replace('"','""',$name).'"';
    $db->beginTransaction();
    try{
        $schema=$db->query("SELECT type,name,sql FROM source_db.sqlite_master WHERE sql IS NOT NULL AND name NOT LIKE 'sqlite_%' ORDER BY CASE type WHEN 'table' THEN 0 WHEN 'index' THEN 1 WHEN 'view' THEN 2 ELSE 3 END")->fetchAll();
        foreach($schema as $row){
            if($row['type']!=='table')continue;
            // MiniVR uses ordinary tables; virtual tables need a separate migration.
            if(preg_match('/^\s*CREATE\s+VIRTUAL\s+TABLE/i',$row['sql']))throw new RuntimeException('Unsupported virtual table: '.$row['name']);
            $db->exec($row['sql']);
            $name=$quote($row['name']);
            $db->exec('INSERT INTO main.'.$name.' SELECT * FROM source_db.'.$name);
        }
        $hasSequence=$db->query("SELECT 1 FROM source_db.sqlite_master WHERE name='sqlite_sequence' AND type='table'")->fetchColumn();
        if($hasSequence){
            $db->exec('DELETE FROM main.sqlite_sequence');
            $db->exec('INSERT INTO main.sqlite_sequence(name,seq) SELECT name,seq FROM source_db.sqlite_sequence');
        }
        foreach($schema as $row)if($row['type']!=='table')$db->exec($row['sql']);
        $db->commit();
    }catch(Throwable $e){if($db->inTransaction())$db->rollBack();throw $e;}
    finally{$db->exec('DETACH DATABASE source_db');}
}

/** Copy a stable, independently upgraded SQLite snapshot to an empty MySQL database. */
function migrateSqliteToMysql(string $source,PDO $target,?callable $progress=null):array {
    if(!is_file($source)||!is_readable($source))throw new RuntimeException('SQLite source not found');
    if(!dbIsMysql($target))throw new RuntimeException('MySQL target required');
    $report=$progress??static function(string $s):void{};
    $lock='minivr-migrate-'.substr(hash('sha256',(string)$target->query('SELECT DATABASE()')->fetchColumn()),0,32);
    $q=$target->prepare('SELECT GET_LOCK(?,0)');$q->execute([$lock]);
    if((int)$q->fetchColumn()!==1)throw new RuntimeException('Another migration is running');
    $oldMask=umask(0077);
    $dir=sys_get_temp_dir().'/minivr-migrate-'.bin2hex(random_bytes(12));
    try{
        if(!mkdir($dir,0700))throw new RuntimeException('Cannot create private temporary directory');
        $snap=$dir.'/snapshot.sqlite';
        $opts=[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC];
        $report('Creating SQLite snapshot...');
        sqliteMigrationSnapshot($source,$snap);
        $report('Checking and upgrading snapshot...');
        $sqlite=new PDO('sqlite:'.$snap,null,null,$opts);
        if($sqlite->query('PRAGMA integrity_check')->fetchColumn()!=='ok')throw new RuntimeException('SQLite integrity check failed');
        dbInitializeSqlite($sqlite);
        if(dbTableExists($sqlite,'panorama_ai_index')&&!in_array('scores',array_column($sqlite->query('PRAGMA table_info(panorama_ai_index)')->fetchAll(),'name'),true))
            $sqlite->exec("ALTER TABLE panorama_ai_index ADD COLUMN scores TEXT NOT NULL DEFAULT '[]'");
        $tables=['panoramas','tours','tour_scenes','hotspots','embed_links','panorama_tags','panorama_tag_map','objects360','object360_views','object360_cylinders','object360_cylinder_views','users','student_tokens','auth_attempts','teaching_groups','teaching_members','group_lessons','classroom_voice','app_downloads','push_subscriptions','push_events','push_deliveries','quest_depth_devices','quest_depth_versions','panorama_ai_index','music_tracks','panorama_3d_objects'];
        $sourceTables=$sqlite->query("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")->fetchAll(PDO::FETCH_COLUMN);
        if($unknown=array_diff($sourceTables,$tables))throw new RuntimeException('Unrecognized SQLite tables: '.implode(', ',$unknown));
        $existing=$target->query("SELECT table_name FROM information_schema.tables WHERE table_schema=DATABASE()")->fetchAll(PDO::FETCH_COLUMN);
        if($unknown=array_diff($existing,array_merge($tables,['minivr_schema'])))throw new RuntimeException('Use a dedicated empty MySQL database; unrelated tables: '.implode(', ',$unknown));
        $report('Creating MySQL tables (server '.$target->getAttribute(PDO::ATTR_SERVER_VERSION).')...');
        dbMysqlInstall($target);
        foreach(array_merge($tables,['minivr_schema']) as $table){
            if((int)$target->query('SELECT COUNT(*) FROM '.$table)->fetchColumn()!==0)
                throw new RuntimeException('Target already contains data: '.$table.'; refusing to overwrite');
        }
        $sequences=dbTableExists($sqlite,'sqlite_sequence')?$sqlite->query('SELECT name,seq FROM sqlite_sequence')->fetchAll():[];
        foreach($sequences as $seq){
            $table=$seq['name'];if(!in_array($table,$tables,true))continue;
            $n=(int)$seq['seq'];if($n>0&&$n<PHP_INT_MAX)$target->exec('ALTER TABLE '.$table.' AUTO_INCREMENT='.($n+1));
        }
        $counts=[];
        $target->beginTransaction();
        try{
            foreach($tables as $table){
                if(!in_array($table,$sourceTables,true)){$counts[$table]=0;continue;}
                $cols=array_column($sqlite->query('PRAGMA table_info('.$table.')')->fetchAll(),'name');
                $mysqlCols=array_column($target->query('SHOW COLUMNS FROM '.$table)->fetchAll(),'Field');
                if($unknown=array_diff($cols,$mysqlCols))throw new RuntimeException('Unknown columns in '.$table.': '.implode(', ',$unknown));
                foreach($cols as $col)if(!preg_match('/^[a-z_0-9]+$/Di',$col))throw new RuntimeException('Unexpected column name');
                $quoted=implode(',',array_map(static fn($c)=>chr(96).$c.chr(96),$cols));
                $insert=$target->prepare('INSERT INTO '.$table.' ('.$quoted.') VALUES ('.implode(',',array_fill(0,count($cols),'?')).')');
                $rows=$sqlite->query('SELECT * FROM '.$table);$count=0;
                while($row=$rows->fetch()){
                    try{$insert->execute(array_map(static fn($c)=>$row[$c],$cols));}
                    catch(Throwable $e){throw new RuntimeException('Copy failed: '.$table.' row '.($count+1).' (SQLSTATE '.$e->getCode().')',0,$e);}
                    ++$count;
                }
                $expected=(int)$sqlite->query('SELECT COUNT(*) FROM '.$table)->fetchColumn();
                $actual=(int)$target->query('SELECT COUNT(*) FROM '.$table)->fetchColumn();
                if($expected!==$count||$actual!==$count)throw new RuntimeException('Row count mismatch: '.$table);
                $counts[$table]=$count;$report($table.': '.$count);
            }
            $target->exec('INSERT INTO minivr_schema(version) VALUES(1)');
            $target->commit();
        }catch(Throwable $e){if($target->inTransaction())$target->rollBack();throw $e;}
        return $counts;
    }finally{
        unset($sqlite,$original);
        if(is_dir($dir)){foreach(glob($dir.'/*')?:[] as $file)@unlink($file);@rmdir($dir);}
        umask($oldMask);
        $q=$target->prepare('SELECT RELEASE_LOCK(?)');$q->execute([$lock]);
    }
}
