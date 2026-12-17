<?php
declare(strict_types=1);
require_once __DIR__.'/../src/db.php';
require_once __DIR__.'/../src/tour-archive.php';
function taAssert(bool $ok,string $msg):void{if(!$ok)throw new RuntimeException($msg);}
function taTestRemove(string $dir):void{foreach(new DirectoryIterator($dir) as $f){if($f->isDot())continue;if($f->isDir())taTestRemove($f->getPathname());else unlink($f->getPathname());}rmdir($dir);}
$root=sys_get_temp_dir().'/minivr-archive-test-'.bin2hex(random_bytes(8));mkdir($root);mkdir($root.'/uploads');mkdir($root.'/uploads/depth');
try{
 $png=base64_decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jRZkAAAAASUVORK5CYII=');
 file_put_contents($root.'/uploads/source.png',$png);file_put_contents($root.'/uploads/depth/map.png',$png);
 $db=new PDO('sqlite::memory:',null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC]);
 dbInitializeSqlite($db);taEnsureTables($db);
 $db->exec("INSERT INTO tour_categories(id,title,slug,description) VALUES(7,'Педиатрия','pediatriya','Детская медицина')");
 $db->prepare("INSERT INTO panoramas(id,title,slug,image,effects) VALUES(10,'Панорама','source','/uploads/source.png',?)")->execute([taJson(['parallaxDepth'=>'/uploads/depth/map.png','rotation'=>true])]);
 $db->exec("INSERT INTO tours(id,title,slug,start_scene_id,category_id) VALUES(20,'Тур','tour',32,7)");
 $db->exec("INSERT INTO tour_scenes(id,tour_id,panorama_id,title,sort_order) VALUES(31,20,10,'Первая',10),(32,20,10,'Вторая',20)");
 $db->exec("INSERT INTO hotspots(scene_id,target_scene_id,label) VALUES(31,32,'Вперёд')");
 $db->exec("INSERT INTO panorama_tags(name) VALUES('Тест')");
 $db->exec("INSERT INTO panorama_tag_map VALUES(10,1)");
 taExport($db,20,$root,$root.'/tour.zip');
 $new=taImport($db,$root.'/tour.zip',$root);
 taAssert($new!==20,'New tour');
 $scenes=taRows($db,'SELECT * FROM tour_scenes WHERE tour_id=? ORDER BY sort_order',[$new]);
 taAssert(count($scenes)===2&&$scenes[0]['panorama_id']===$scenes[1]['panorama_id']&&(int)$scenes[0]['panorama_id']!==10,'Shared panorama remapping');
 $tour=taRows($db,'SELECT * FROM tours WHERE id=?',[$new])[0];
 taAssert((int)$tour['category_id']===7,'Tour category preserved on archive roundtrip');
 taAssert((int)$tour['start_scene_id']===(int)$scenes[1]['id']&&(int)$tour['published']===0,'Start and draft');
 $hot=taRows($db,'SELECT * FROM hotspots WHERE scene_id=?',[$scenes[0]['id']])[0];
 taAssert((int)$hot['target_scene_id']===(int)$scenes[1]['id'],'Hotspot remapping');
 $p=taRows($db,'SELECT * FROM panoramas WHERE id=?',[$scenes[0]['panorama_id']])[0];
 $fx=json_decode($p['effects'],true);
 taAssert($p['image']!=='/uploads/source.png'&&is_file($root.$p['image'])&&is_file($root.$fx['parallaxDepth'])&&$fx['rotation'],'Media and effects');
 taAssert(count(taRows($db,'SELECT * FROM panorama_tag_map WHERE panorama_id=?',[$p['id']]))===1,'Tags');
 $zip=new ZipArchive();$zip->open($root.'/bad.zip',ZipArchive::CREATE);$zip->addFromString('../bad.php','invalid');$zip->close();
 $rejected=false;try{taImport($db,$root.'/bad.zip',$root);}catch(RuntimeException $e){$rejected=true;}
 taAssert($rejected&&!is_file($root.'/bad.php'),'Traversal rejection');
 echo "Tour archive roundtrip OK\n";
}finally{taTestRemove($root);}
