<?php
declare(strict_types=1);
header('Content-Type: application/json; charset=utf-8');header('Cache-Control: private, no-store');
try{
    require_once __DIR__.'/../../src/classroom-voice.php';
    require_once __DIR__.'/../../src/classroom-presence.php';
    $db=dbConnection();
    // The classroom page initializes the schema before polling begins.
    // Do not run catalog migrations or schema DDL on every 750 ms poll.
    $u=authCurrent($db);if(!$u){http_response_code(401);echo json_encode(['error'=>'Войдите в систему.','code'=>authBearerHeader()===''?'authorization_missing':'session_invalid'],JSON_UNESCAPED_UNICODE);exit;}
    $method=$_SERVER['REQUEST_METHOD'];$id=(int)($_GET['group']??0);
    if($method==='POST'){
        $token=$_SERVER['HTTP_X_CSRF_TOKEN']??'';
        if(!hash_equals(authCsrf(),$token)){http_response_code(403);echo '{"error":"Неверный токен."}';exit;}
    }
    session_write_close();
    try{lessonAccess($db,$u,$id,$method==='POST');}catch(RuntimeException $e){http_response_code(403);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);exit;}
    if($method==='POST'){
        $body=file_get_contents('php://input',false,null,0,262145);
        if(strlen($body)>262144)throw new InvalidArgumentException('Слишком большой запрос.');
        $in=json_decode($body,true,512,JSON_THROW_ON_ERROR);
        if(!is_array($in))throw new InvalidArgumentException('Неверный запрос.');
        $state=lessonCommand($db,$u,$id,$in,lessonNow());
    }elseif($method==='GET'){$state=lessonRead($db,$id,lessonNow());}
    else{http_response_code(405);exit;}
    $now=lessonNow();
    $response=['state'=>$state,'now'=>$now,'voice'=>voiceList($db,$id,$state,$now)];
    // Presence is optional telemetry; a failure must not interrupt a lesson.
    try{
        if(!dbTableExists($db,'classroom_presence'))presenceSchema($db);
        if($u['role']==='student'&&$method==='GET')presenceTouch($db,$id,(int)$u['id'],$now);
        elseif($u['role']!=='student')$response['members']=presenceMembers($db,$id,$now);
    }catch(Throwable $e){error_log('MiniVR presence: '.$e->getMessage());if($u['role']!=='student')$response['presence_unavailable']=true;}
    echo json_encode($response,JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);
}catch(PDOException $e){
    $native=(int)($e->errorInfo[1]??0);$busy=in_array($native&255,[5,6],true);
    $ref=bin2hex(random_bytes(5));
    error_log('MiniVR lesson ['.$ref.'] database '.$native.': '.$e->getMessage());
    http_response_code($busy?503:500);
    if($busy)header('Retry-After: 1');
    echo json_encode(['error'=>$busy?'База временно занята. Повторите команду.':'Ошибка базы данных.','ref'=>$ref],JSON_UNESCAPED_UNICODE);
}
catch(InvalidArgumentException|RuntimeException|JsonException $e){http_response_code(400);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);}
catch(Throwable $e){$ref=bin2hex(random_bytes(5));error_log('MiniVR lesson ['.$ref.'] '.get_class($e).': '.$e->getMessage().' at '.$e->getFile().':'.$e->getLine());http_response_code(500);echo json_encode(['error'=>'Ошибка сервера экскурсии.','ref'=>$ref],JSON_UNESCAPED_UNICODE);}
