<?php
declare(strict_types=1);
require_once __DIR__.'/../src/admin-panorama-list.php';
$db=new PDO('sqlite::memory:',null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC]);
$db->exec("CREATE TABLE panoramas(id INTEGER PRIMARY KEY,title TEXT,slug TEXT,description TEXT,image TEXT,published INTEGER,projection TEXT,stereo TEXT,created_at TEXT);
CREATE TABLE panorama_tags(id INTEGER PRIMARY KEY,name TEXT);
CREATE TABLE panorama_tag_map(panorama_id INTEGER,tag_id INTEGER);
INSERT INTO panorama_tags VALUES(1,'Космос');");
$q=$db->prepare("INSERT INTO panoramas VALUES(?,?,?,?,?,?,?,?,CURRENT_TIMESTAMP)");
for($i=1;$i<=35;$i++)$q->execute([$i,$i===2?'ЮПИТЕР':'Панорама '.$i,'p'.$i,'','/uploads/x.jpg',$i%2,'360','mono']);
$db->exec('INSERT INTO panorama_tag_map VALUES(2,1)');
function check($condition,$message){if(!$condition)throw new RuntimeException($message);}
$r=adminPanoramaPage($db,[]);
check($r['total']===35&&count($r['items'])===25&&$r['items'][0]['id']==35,'default page');
$r=adminPanoramaPage($db,['page'=>99,'limit'=>10]);
check($r['page']===4&&count($r['items'])===5,'clamp last page');
$r=adminPanoramaPage($db,['q'=>'юпитер','tag'=>1,'published'=>'0']);
check($r['total']===1&&$r['items'][0]['id']==2,'combined Cyrillic filters');
$r=adminPanoramaPage($db,['q'=>'КОСМОС']);
check($r['total']===1,'tag search');
$r=adminPanoramaPage($db,['sort'=>'old','limit'=>10]);
check($r['items'][0]['id']==1&&count($r['items'])===10,'ascending sort');
$r=adminPanoramaPage($db,['q'=>'%','limit'=>-1,'sort'=>'DROP TABLE']);
check($r['total']===0&&$r['limit']===25&&$r['params']['sort']==='new','literal search and allowlist');
echo "admin panorama list OK\n";
