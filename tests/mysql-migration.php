<?php
declare(strict_types=1);
require_once __DIR__.'/../src/classroom-voice.php';
require_once __DIR__.'/../src/mysql-migration.php';
require_once __DIR__.'/../src/admin-panorama-list.php';
require_once __DIR__.'/../src/app-downloads.php';
require_once __DIR__.'/../src/gallery-save.php';
require_once __DIR__.'/../src/gallery-auto-depth.php';
function checkMysql(bool $ok,string $message):void{if(!$ok)throw new RuntimeException($message);}
$path=tempnam(sys_get_temp_dir(),'minivr-sqlite-');
try{
    $s=new PDO('sqlite:'.$path,null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC]);
    dbInitializeSqlite($s);tourCategoryEnsureSchema($s);lessonSchema($s);voiceSchema($s);
    $s->exec("INSERT INTO panoramas(id,title,slug,image) VALUES(17,'ЮПИТЕР','jupiter','/uploads/jupiter.jpg')");
    $s->exec("INSERT INTO tour_categories(id,title,slug,description) VALUES(5,'Астрономия','astronomy','Космос и планеты')");
    $s->exec("INSERT INTO tours(id,title,slug,category_id) VALUES(21,'Космос','space',5)");
    $s->exec("INSERT INTO tour_scenes(id,tour_id,panorama_id,duration_seconds) VALUES(31,21,17,10)");
    $s->exec("INSERT INTO panorama_tags(id,name) VALUES(9,'Космос')");
    $s->exec("INSERT INTO panorama_tag_map VALUES(17,9)");
    authCreateUser($s,'test_teacher','Учитель','test-password-123','teacher');
    authCreateUser($s,'test_student','Ученик','test-password-123','student');
    $s->exec("INSERT INTO teaching_groups(id,owner_id,name) VALUES(11,1,'10А')");
    $s->exec("INSERT INTO teaching_members VALUES(11,2)");
    $s->exec("INSERT INTO classroom_voice(group_id,lesson,token,mime,created) VALUES(11,'lesson','abcdef','audio/ogg',1790000000000)");
    $s->exec("ALTER TABLE panoramas ADD COLUMN audio_description TEXT DEFAULT ''");
    $s->exec("ALTER TABLE panoramas ADD COLUMN description_audio TEXT");
    $s->exec("ALTER TABLE panoramas ADD COLUMN legacy_counter INTEGER");
    $s->exec("ALTER TABLE panoramas ADD COLUMN legacy_binary BLOB");
    $s->prepare("UPDATE panoramas SET audio_description=?,description_audio=?,legacy_counter=? WHERE id=17")->execute([str_repeat('Русский текст ',1000),'/uploads/voice.mp3',42]);
    $s->exec("UPDATE panoramas SET legacy_binary=X'0000FF' WHERE id=17");
    $s->exec("PRAGMA foreign_keys=OFF");
    $s->exec("INSERT INTO tour_scenes(id,tour_id,panorama_id,title) VALUES(67,21,999999,'Orphan')");
    $s->exec("INSERT INTO hotspots(id,scene_id,label) VALUES(68,67,'Orphan child')");
    $s->exec("CREATE TABLE IF NOT EXISTS app_downloads (platform TEXT PRIMARY KEY CHECK(platform IN ('android','quest')), filename TEXT NOT NULL, version TEXT NOT NULL DEFAULT '', notes TEXT NOT NULL DEFAULT '', bytes INTEGER NOT NULL, updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)");
    $s->exec("INSERT INTO app_downloads(platform,filename,bytes) VALUES('android','old.apk',123)");
    appSqliteSchema($s);
    $s->exec("INSERT INTO app_downloads(platform,filename,bytes) VALUES('android-tv','tv.apk',456)");
    checkMysql(count(appDownloads($s))===2,'SQLite TV platform upgrade');
    $s->exec("PRAGMA journal_mode=WAL");
    $s->exec("UPDATE panoramas SET description='Committed WAL data' WHERE id=17");
    $s->exec("INSERT INTO panoramas(id,title,slug,image) VALUES(100,'Deleted','deleted','/uploads/deleted.jpg')");
    $s->exec("DELETE FROM panoramas WHERE id=100");
    $legacy=$path.'.legacy';
    try{
        sqliteMigrationSnapshot($path,$legacy,true);
        $copy=new PDO('sqlite:'.$legacy,null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION]);
        checkMysql($copy->query("SELECT description FROM panoramas WHERE id=17")->fetchColumn()==='Committed WAL data','Legacy snapshot includes WAL');
        checkMysql((int)$copy->query("SELECT seq FROM sqlite_sequence WHERE name='panoramas'")->fetchColumn()===100,'Legacy snapshot preserves sequence');
        checkMysql($copy->query('PRAGMA integrity_check')->fetchColumn()==='ok','Legacy snapshot integrity');
        $copy=null;
    }finally{@unlink($legacy);}
    $s=null;$before=hash_file('sha256',$path);
    $config=['host'=>getenv('MYSQL_HOST')?:'127.0.0.1','database'=>getenv('MYSQL_DATABASE')?:'minivr','user'=>getenv('MYSQL_USER')?:'minivr','password'=>getenv('MYSQL_PASSWORD')?:'test-password'];
    $db=dbMysqlConnect($config,false);$counts=migrateSqliteToMysql($path,$db);
    checkMysql($counts['panoramas']===1&&$counts['users']===2&&$counts['classroom_voice']===1&&$counts['tour_categories']===1,'Row counts include categories');
    checkMysql(hash_file('sha256',$path)===$before,'Source SQLite unchanged');
    $db=dbMysqlConnect($config);
    checkMysql(isset(appDownloads($db)['android-tv']),'Migrated TV APK metadata');
    $db->exec("DELETE FROM app_downloads WHERE platform='android-tv'");
    $version=(string)$db->getAttribute(PDO::ATTR_SERVER_VERSION);
    if(version_compare($version,'8.0.16','>=')){
        $checks=$db->query("SELECT CONSTRAINT_NAME FROM information_schema.TABLE_CONSTRAINTS WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='app_downloads' AND CONSTRAINT_TYPE='CHECK'")->fetchAll(PDO::FETCH_COLUMN);
        foreach($checks as $name)$db->exec('ALTER TABLE app_downloads DROP CHECK '.chr(96).$name.chr(96));
        $db->exec("ALTER TABLE app_downloads ADD CHECK (platform IN ('android','quest'))");
    }
    dbMysqlAllowAndroidTv($db);
    dbMysqlAllowAndroidTv($db);
    $db->exec("INSERT INTO app_downloads(platform,filename,bytes) VALUES('android-tv','tv-new.apk',789)");
    checkMysql(count(appDownloads($db))===2,'Existing MySQL platform constraint upgrade');
    checkMysql($counts['tour_scenes']===2&&$counts['hotspots']===1,'All source rows accounted for');
     checkMysql((int)$db->query('SELECT category_id FROM tours WHERE id=21')->fetchColumn()===5,'Tour direction relation preserved');
    checkMysql((int)$db->query('SELECT COUNT(*) FROM tour_scenes')->fetchColumn()===1,'Only valid scenes active');
    checkMysql((int)$db->query('SELECT COUNT(*) FROM hotspots')->fetchColumn()===0,'Orphan descendants archived');
    checkMysql((int)$db->query('SELECT COUNT(*) FROM migration_orphans')->fetchColumn()===2,'Two archived rows');
    $saved=json_decode($db->query("SELECT row_data FROM migration_orphans WHERE source_table='tour_scenes' AND source_id=67")->fetchColumn(),true,512,JSON_THROW_ON_ERROR);
    checkMysql($saved['panorama_id']['value']===999999&&base64_decode($saved['title']['base64'])==='Orphan','Original orphan values preserved');
    $legacyRow=$db->query('SELECT audio_description,description_audio,legacy_counter,legacy_binary FROM panoramas WHERE id=17')->fetch();
    checkMysql($legacyRow['audio_description']===str_repeat('Русский текст ',1000)&&$legacyRow['description_audio']==='/uploads/voice.mp3','Preserve legacy audio data');
    checkMysql((int)$legacyRow['legacy_counter']===42&&$legacyRow['legacy_binary']===hex2bin('0000ff'),'Preserve legacy integer and binary data');
    checkMysql(password_verify('test-password-123',$db->query("SELECT password_hash FROM users WHERE id=2")->fetchColumn()),'Password preserved');
    checkMysql((int)$db->query('SELECT created FROM classroom_voice')->fetchColumn()===1790000000000,'Millisecond timestamp');
    $r=adminPanoramaPage($db,['q'=>'юпитер','tag'=>9,'sort'=>'bytes_desc']);
    checkMysql($r['total']===1&&(int)$r['items'][0]['id']===17,'Gallery search and file sorting');
    $teacher=['id'=>1,'role'=>'teacher'];$student=['id'=>2,'role'=>'student'];
    lessonAccess($db,$student,11);
    $state=lessonCommand($db,$teacher,11,['action'=>'assign','tour'=>21],1000);
    lessonCommand($db,$teacher,11,['action'=>'start','lesson'=>$state['lesson']],1000);
    checkMysql(lessonRead($db,11,1001)['status']==='running','Classroom transaction');
    $db->exec("INSERT OR IGNORE INTO panorama_tags(name) VALUES('Космос')");
    checkMysql((int)$db->query('SELECT COUNT(*) FROM panorama_tags')->fetchColumn()===1,'Duplicate insert');
    $db->beginTransaction();
    $db->prepare('UPDATE panoramas SET title=?,description=?,effects=? WHERE id=?')->execute(['Новое название','Описание','{}',17]);
    $tags=galleryReplaceTags($db,17,['космос','Космос','Планета']);
    $db->commit();
    checkMysql(count($tags)===2&&in_array('Космос',$tags,true)&&in_array('Планета',$tags,true),'Gallery canonical Cyrillic tags');
    checkMysql((int)$db->query('SELECT COUNT(*) FROM panorama_tag_map WHERE panorama_id=17')->fetchColumn()===2,'Gallery tag links');
    $db->beginTransaction();
    galleryReplaceTags($db,17,[]);
    $db->rollBack();
    checkMysql((int)$db->query('SELECT COUNT(*) FROM panorama_tag_map WHERE panorama_id=17')->fetchColumn()===2,'Gallery tag rollback');
    $db->beginTransaction();
    galleryReplaceTags($db,17,[]);
    $db->commit();
    checkMysql((int)$db->query('SELECT COUNT(*) FROM panorama_tags')->fetchColumn()===0,'Gallery remove unused tags');

    $db->exec("INSERT INTO panoramas(title,slug,image) VALUES('New','new','/uploads/new.jpg')");
    $newId=(int)$db->lastInsertId();
    checkMysql($newId>100,'Auto increment');
    $new=$db->query('SELECT description,effects FROM panoramas WHERE id='.$newId)->fetch();
    checkMysql($new['description']===''&&$new['effects']==='{}','Panorama text defaults');
    $db->exec("INSERT INTO tours(title,slug) VALUES('New tour','new-tour')");
    $tourId=(int)$db->lastInsertId();
    $db->prepare("INSERT INTO tour_scenes(tour_id,panorama_id,title,sort_order,guided_points) VALUES(?,?,?,?,'[]')")->execute([$tourId,$newId,'Scene',0]);
    $scene=$db->query('SELECT camera_keyframes,scene_audio FROM tour_scenes WHERE id='.(int)$db->lastInsertId())->fetch();
    checkMysql($scene['camera_keyframes']==='[]'&&$scene['scene_audio']==='','Scene text defaults');
    try{migrateSqliteToMysql($path,$db);throw new LogicException('Migration should reject nonempty target');}
    catch(RuntimeException $e){checkMysql(str_contains($e->getMessage(),'already contains data'),'Reject overwrite');}
    $fx=galleryAutoEnableEffects(['rotationSpeed'=>0,'parallaxStrength'=>0,'unrelated'=>'keep']);
    checkMysql($fx['rotation']&&$fx['parallaxEnabled']&&$fx['rotationSpeed']===1&&$fx['parallaxStrength']===75&&$fx['unrelated']==='keep','Auto gallery effect patch');
    $step=galleryAutoDepthStep($db,17,'/uploads/jupiter.jpg',sys_get_temp_dir());
    checkMysql($step['needsDepth'],'Missing depth requires generation');
    $rejected=false;
    try{galleryAutoDepthStep($db,17,'/uploads/changed.jpg',sys_get_temp_dir());}catch(RuntimeException $e){$rejected=true;}
    checkMysql($rejected,'Reject stale image in auto gallery');
    echo "MySQL migration and integration OK\n";
}finally{@unlink($path);}
