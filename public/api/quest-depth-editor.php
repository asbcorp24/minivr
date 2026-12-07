<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/quest-depth-versions.php';
header('Content-Type: application/json; charset=utf-8');header('Cache-Control: no-store');header('X-Content-Type-Options: nosniff');
function result(array $data,int $status=200):never{http_response_code($status);echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_INVALID_UTF8_SUBSTITUTE);exit;}
try{
 $key=(string)($_SERVER['HTTP_X_MINIVR_EDITOR_KEY']??'');
 if(!preg_match('/^[a-f0-9]{32}$/D',$key))result(['error'=>'Устройство не авторизовано'],403);
 $db=db();questDepthSchema($db);
 $q=$db->prepare('SELECT 1 FROM quest_depth_devices WHERE token_hash=? AND expires>?');$q->execute([hash('sha256',$key),time()]);if(!$q->fetchColumn())result(['error'=>'Активируйте код устройства в админке'],403);
 $action=(string)($_GET['action']??'catalog');
 if($_SERVER['REQUEST_METHOD']==='GET'&&$action==='catalog'){
  $rows=$db->query("SELECT id,title,preview,projection,stereo,effects FROM panoramas WHERE projection='360' AND stereo='mono' ORDER BY id DESC")->fetchAll();
  $items=[];foreach($rows as $p){$fx=json_decode($p['effects'],true)?:[];if(!questDepthPath((int)$p['id'],$fx['parallaxDepth']??null))continue;unset($p['effects']);$items[]=$p;}
  result(['panoramas'=>$items,'tours'=>[]]);
 }
 $id=(int)($_GET['id']??0);
 if($_SERVER['REQUEST_METHOD']==='GET'&&$action==='panorama'){
  $p=questDepthPanorama($db,$id);$p['effects']=json_decode($p['effects'],true)?:[];
  if(!questDepthPath($id,$p['effects']['parallaxDepth']??null))throw new RuntimeException('Нет карты глубины');
  $p['effects']['parallaxEnabled']=true;$p['tiles_manifest']=null;
  $name=pathinfo(basename($p['image']),PATHINFO_FILENAME);
  if(preg_match('/^[a-zA-Z0-9_.-]+$/D',$name)&&is_file(__DIR__.'/../tiles/'.$name.'/manifest.json'))$p['tiles_manifest']='/tiles/'.$name.'/manifest.json';
  result(['panorama'=>$p]);
 }
 if($_SERVER['REQUEST_METHOD']==='POST'&&$action==='save'){
  $file=$_FILES['depth']??null;if(!is_array($file)||$file['error']!==UPLOAD_ERR_OK||!is_uploaded_file($file['tmp_name']))throw new RuntimeException('PNG не получен');
  result(questDepthReplace($db,$id,(string)($_POST['expected']??''),(string)($_POST['image']??''),$file['tmp_name']));
 }
 result(['error'=>'Неверный запрос'],405);
}catch(Throwable $e){error_log('Quest editor: '.$e->getMessage());result(['error'=>$e instanceof RuntimeException?$e->getMessage():'Ошибка сохранения'],400);}
