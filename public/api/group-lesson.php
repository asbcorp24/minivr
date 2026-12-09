<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/group-lessons.php';
header('Content-Type: application/json; charset=utf-8');header('Cache-Control: private, no-store');
try{
    $u=authCurrent();if(!$u){http_response_code(401);echo '{"error":"Войдите в систему."}';exit;}
    $method=$_SERVER['REQUEST_METHOD'];$id=(int)($_GET['group']??0);
    if($method==='POST'){
        $token=$_SERVER['HTTP_X_CSRF_TOKEN']??'';
        if(!hash_equals(authCsrf(),$token)){http_response_code(403);echo '{"error":"Неверный токен."}';exit;}
    }
    session_write_close();$db=db();$db->exec('PRAGMA busy_timeout=3000');lessonSchema($db);
    try{lessonAccess($db,$u,$id,$method==='POST');}catch(RuntimeException $e){http_response_code(403);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);exit;}
    if($method==='POST'){
        $body=file_get_contents('php://input',false,null,0,262145);
        if(strlen($body)>262144)throw new InvalidArgumentException('Слишком большой запрос.');
        $in=json_decode($body,true,512,JSON_THROW_ON_ERROR);
        if(!is_array($in))throw new InvalidArgumentException('Неверный запрос.');
        $state=lessonCommand($db,$u,$id,$in,lessonNow());
    }elseif($method==='GET'){$state=lessonRead($db,$id,lessonNow());}
    else{http_response_code(405);exit;}
    echo json_encode(['state'=>$state,'now'=>lessonNow()],JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);
}catch(PDOException $e){error_log('MiniVR lesson database: '.$e->getCode());http_response_code(500);echo '{"error":"Ошибка базы данных."}';}
catch(InvalidArgumentException|RuntimeException|JsonException $e){http_response_code(400);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);}
