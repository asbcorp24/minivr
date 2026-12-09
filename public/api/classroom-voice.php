<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/classroom-voice.php';
header('Cache-Control: private, no-store');
header('X-Content-Type-Options: nosniff');
try{
    $db=dbConnection();$u=authCurrent($db);
    if(!$u){http_response_code(401);exit;}
    $group=(int)($_GET['group']??0);$method=$_SERVER['REQUEST_METHOD'];
    if(!in_array($method,['GET','POST'],true)){http_response_code(405);exit;}
    if($method==='POST'&&!hash_equals(authCsrf(),$_SERVER['HTTP_X_CSRF_TOKEN']??'')){http_response_code(403);exit;}
    session_write_close();
    try{lessonAccess($db,$u,$group,$method==='POST');}catch(RuntimeException $e){http_response_code(403);exit;}
    $now=lessonNow();
    if($method==='POST'){
        header('Content-Type: application/json; charset=utf-8');
        $bytes=file_get_contents('php://input',false,null,0,VOICE_MAX_BYTES+1);
        if($bytes===false)throw new RuntimeException('Не удалось прочитать запись.');
        voiceSchema($db);voiceCleanup($db,$now);
        $id=voiceStore($db,$u,$group,(string)($_GET['lesson']??''),$bytes,$now);
        echo json_encode(['id'=>$id]);exit;
    }
    $state=lessonRead($db,$group,$now);
    if(!$state||!in_array($state['status'],['running','paused'],true)){http_response_code(404);exit;}
    $row=groupQuery($db,'SELECT token,mime FROM classroom_voice WHERE id=? AND group_id=? AND lesson=? AND created>=?',[(int)($_GET['id']??0),$group,$state['lesson'],$now-VOICE_TTL])->fetch();
    if(!$row){http_response_code(404);exit;}
    $path=voiceDir().'/'.$row['token'];
    if(!is_file($path)){http_response_code(404);exit;}
    header('Content-Type: '.$row['mime']);header('Content-Disposition: inline; filename="voice.'.(['audio/webm'=>'webm','audio/ogg'=>'ogg','audio/mp4'=>'m4a'][$row['mime']]??'bin').'"');header('Content-Length: '.filesize($path));readfile($path);
}catch(InvalidArgumentException|RuntimeException $e){
    http_response_code(400);header('Content-Type: application/json; charset=utf-8');echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);
}catch(Throwable $e){error_log('MiniVR voice: '.$e->getMessage());http_response_code(500);}
