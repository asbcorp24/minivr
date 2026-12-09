<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: no-store');
function reply(array $data,int $status=200):void {
 http_response_code($status);echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES);exit;
}
if(!($_SESSION['admin']??false))reply(['error'=>'Требуется вход администратора'],403);
if(!isset($_SESSION['desktop_audio_csrf']))$_SESSION['desktop_audio_csrf']=bin2hex(random_bytes(32));
$db=db();
try {
 if($_SERVER['REQUEST_METHOD']==='GET'){
  $id=(int)($_GET['tour_id']??0);
  if(!$id)reply(['tours'=>$db->query('SELECT id,title,published FROM tours ORDER BY title,id')->fetchAll(PDO::FETCH_ASSOC),'csrf'=>$_SESSION['desktop_audio_csrf']]);
  $q=$db->prepare("SELECT s.id,s.panorama_id,COALESCE(NULLIF(s.title,''),p.title) AS title,p.description,p.audio_description,p.preview,p.image,s.scene_audio FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? ORDER BY s.sort_order,s.id");
  $q->execute([$id]);reply(['scenes'=>$q->fetchAll(PDO::FETCH_ASSOC),'csrf'=>$_SESSION['desktop_audio_csrf']]);
 }
 if($_SERVER['REQUEST_METHOD']!=='POST')reply(['error'=>'Требуется POST'],405);
 if(!hash_equals($_SESSION['desktop_audio_csrf'],(string)($_POST['csrf']??'')))reply(['error'=>'Неверный защитный токен'],403);
 $tour=(int)($_POST['tour_id']??0);$scene=(int)($_POST['scene_id']??0);
 $q=$db->prepare('SELECT scene_audio FROM tour_scenes WHERE id=? AND tour_id=?');$q->execute([$scene,$tour]);$row=$q->fetch(PDO::FETCH_ASSOC);
 if(!$row)reply(['error'=>'Сцена не найдена'],404);
 $old=(string)($row['scene_audio']??'');
 if($old!==(string)($_POST['expected_audio']??''))reply(['error'=>'Аудио изменилось на сервере. Обновите список.'],409);
 $f=$_FILES['audio']??null;
 if(!$f||$f['error']!==UPLOAD_ERR_OK||$f['size']<4||$f['size']>20*1024*1024)reply(['error'=>'Требуется OGG до 20 МБ'],400);
 $mime=(new finfo(FILEINFO_MIME_TYPE))->file($f['tmp_name']);
 if(!in_array($mime,['audio/ogg','application/ogg'],true)||file_get_contents($f['tmp_name'],false,null,0,4)!=='OggS')reply(['error'=>'Неверный OGG'],400);
 $dir=__DIR__.'/../uploads/guided-audio';
 if(!is_dir($dir)&&!mkdir($dir,0755,true)&&!is_dir($dir))throw new RuntimeException('Каталог недоступен');
 $name=bin2hex(random_bytes(16)).'.ogg';$path=$dir.'/'.$name;$url='/uploads/guided-audio/'.$name;
 if(!move_uploaded_file($f['tmp_name'],$path))throw new RuntimeException('Не удалось сохранить файл');
 try{
  $q=$db->prepare("UPDATE tour_scenes SET scene_audio=? WHERE id=? AND tour_id=? AND COALESCE(scene_audio,'')=?");
  $q->execute([$url,$scene,$tour,$old]);
  if($q->rowCount()!==1){@unlink($path);reply(['error'=>'Сцена изменилась. Обновите список.'],409);}
 }catch(Throwable $e){@unlink($path);throw $e;}
 reply(['ok'=>true,'tour_id'=>$tour,'scene_id'=>$scene,'scene_audio'=>$url]);
}catch(Throwable $e){error_log('desktop tour audio: '.$e->getMessage());reply(['error'=>'Ошибка обработки запроса на сервере'],500);}
