<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/classroom-voice.php';
header('Content-Type: application/json; charset=utf-8');header('Cache-Control: private, no-store');
try{
 $action=$_GET['action']??'session';
 if($action==='login'){
  if($_SERVER['REQUEST_METHOD']!=='POST'){http_response_code(405);exit;}
  $raw=file_get_contents('php://input',false,null,0,8193);
  if(strlen($raw)>8192)throw new InvalidArgumentException('Слишком большой запрос.');
  $in=json_decode($raw,true,512,JSON_THROW_ON_ERROR);
  if(!is_string($in['username']??null)||!is_string($in['password']??null)||!in_array($in['role']??null,['teacher','student'],true))throw new InvalidArgumentException('Введите логин и пароль.');
  if(!authLogin(trim($in['username']),$in['password'])){http_response_code(401);echo '{"error":"Неверный логин или пароль"}';exit;}
  $u=authCurrent();
  if(($u['role']??null)!==$in['role']){authLogout();http_response_code(403);echo '{"error":"Учётная запись не соответствует выбранной роли"}';exit;}
 }elseif($action==='logout'){
  if($_SERVER['REQUEST_METHOD']!=='POST'||!hash_equals(authCsrf(),$_SERVER['HTTP_X_CSRF_TOKEN']??'')){http_response_code(403);exit;}
  authLogout();echo '{"ok":true}';exit;
 }elseif($action!=='session'||$_SERVER['REQUEST_METHOD']!=='GET'){http_response_code(405);exit;}
 $u=authCurrent();
 if(!$u||!in_array($u['role'],['teacher','student'],true)){http_response_code(401);echo '{"error":"Войдите в систему"}';exit;}
 $db=db();lessonSchema($db);voiceSchema($db);
 $groups=$u['role']==='teacher'?groupQuery($db,'SELECT id,name FROM teaching_groups WHERE owner_id=? ORDER BY name',[$u['id']])->fetchAll():groupQuery($db,'SELECT g.id,g.name FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name',[$u['id']])->fetchAll();
 echo json_encode(['role'=>$u['role'],'name'=>$u['display_name'],'csrf'=>authCsrf(),'groups'=>$groups],JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);
}catch(Throwable $e){error_log('Desktop session: '.$e->getMessage());http_response_code(400);echo '{"error":"Ошибка запроса или сервера"}';}
