<?php
require_once __DIR__.'/../src/panorama-shares.php';
function shareCheck(bool $ok,string $message):void{if(!$ok)throw new RuntimeException($message);}
$db=new PDO('sqlite::memory:',null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC]);
$db->exec("CREATE TABLE panoramas(id INTEGER PRIMARY KEY AUTOINCREMENT,title TEXT NOT NULL,description TEXT,image TEXT NOT NULL)");
$db->exec("INSERT INTO panoramas(title,description,image) VALUES('One','Description one','/one.jpg'),('Two','Description two','/two.jpg'),('Three','Description three','/three.jpg')");
panoramaShareSchema($db);
$share=panoramaShareCreate($db,[1,2,2],24,7);
shareCheck(strlen($share['token'])===64,'random token length');
$q=$db->prepare('SELECT token_hash FROM panorama_edit_shares WHERE id=?');$q->execute([$share['id']]);
shareCheck($q->fetchColumn()===hash('sha256',$share['token']),'only token hash is stored');
$found=panoramaShareFind($db,$share['token']);
shareCheck($found!==null&&count($found['items'])===2,'share exposes only selected panoramas');
panoramaShareSaveItem($db,$share['token'],1,'Updated title','Updated description');
$q=$db->query('SELECT title,description FROM panoramas WHERE id=1')->fetch();
shareCheck($q['title']==='Updated title'&&$q['description']==='Updated description','title and description update');
$blocked=false;try{panoramaShareSaveItem($db,$share['token'],3,'Not allowed','');}catch(RuntimeException $e){$blocked=true;}
shareCheck($blocked,'cannot edit panorama outside the share');
$q=$db->prepare('UPDATE panorama_edit_shares SET expires_at=? WHERE id=?');$q->execute([time()-1,$share['id']]);
shareCheck(panoramaShareFind($db,$share['token'])===null,'expired token is rejected');
$revoked=panoramaShareCreate($db,[2],12);
panoramaShareRevoke($db,$revoked['id']);
shareCheck(panoramaShareFind($db,$revoked['token'])===null,'revoked token is rejected');
$badCount=false;try{panoramaShareCreate($db,[],24);}catch(InvalidArgumentException $e){$badCount=true;}
shareCheck($badCount,'empty selection is rejected');
echo "Panorama shares OK\n";
