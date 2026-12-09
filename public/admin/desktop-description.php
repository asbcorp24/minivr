<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: no-store');
function desktopReply(array $data,int $status=200):void {
 http_response_code($status);
 echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_INVALID_UTF8_SUBSTITUTE);exit;
}
if(!($_SESSION['admin']??false))desktopReply(['error'=>'Требуется вход администратора'],403);
if(!isset($_SESSION['desktop_description_csrf']))$_SESSION['desktop_description_csrf']=bin2hex(random_bytes(32));
$csrf=$_SESSION['desktop_description_csrf'];
session_write_close();
try{
 $db=db();
 $fields='id,title,description,audio_description,image,preview,published';
 if($_SERVER['REQUEST_METHOD']==='GET'){
  desktopReply(['panoramas'=>$db->query("SELECT $fields FROM panoramas ORDER BY id")->fetchAll(PDO::FETCH_ASSOC),'csrf'=>$csrf]);
 }
 if($_SERVER['REQUEST_METHOD']!=='POST')desktopReply(['error'=>'Требуется POST'],405);
 if(!hash_equals($csrf,(string)($_POST['csrf']??'')))desktopReply(['error'=>'Неверный защитный токен'],403);
 $id=filter_var($_POST['id']??null,FILTER_VALIDATE_INT);
 $title=trim((string)($_POST['title']??''));
 $text=trim((string)($_POST['description']??''));
 if(!$id||$title===''||strlen($title)>2000||strlen($text)>40000)desktopReply(['error'=>'Некорректное название или описание'],400);
 $sync=($_POST['sync_audio']??'')==='1';
 $oldTitle=(string)($_POST['old_title']??'');
 $oldText=(string)($_POST['old_description']??'');
 $oldAudio=(string)($_POST['old_audio_description']??'');
 $sql="UPDATE panoramas SET title=?,description=?";
 $args=[$title,$text];
 if($sync){$sql.=',audio_description=?';$args[]=$text;}
 $sql.=" WHERE id=? AND title=? AND COALESCE(description,'')=?";
 array_push($args,$id,$oldTitle,$oldText);
 if($sync){$sql.=" AND COALESCE(audio_description,'')=?";$args[]=$oldAudio;}
 $db->beginTransaction();
 $q=$db->prepare($sql);$q->execute($args);
 if($q->rowCount()!==1){$db->rollBack();desktopReply(['error'=>'Панорама удалена или изменена на сайте. Обновите список.'],409);}
 $q=$db->prepare("SELECT $fields FROM panoramas WHERE id=?");$q->execute([$id]);$row=$q->fetch(PDO::FETCH_ASSOC);
 $db->commit();
 desktopReply(['ok'=>true,'panorama'=>$row]);
}catch(Throwable $e){
 if(isset($db)&&$db->inTransaction())$db->rollBack();
 error_log('desktop description: '.$e->getMessage());
 desktopReply(['error'=>'Ошибка обработки запроса на сервере'],500);
}
