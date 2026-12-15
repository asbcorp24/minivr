<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/local-classroom.php';
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: private, no-store');
try {
    $action=$_GET['action']??'groups';
    $method=$_SERVER['REQUEST_METHOD'];
    if($action==='local'){
        if($method!=='POST'){http_response_code(405);exit;}
        $config=localClassroomConfig();
        if(!$config){http_response_code(403);echo '{"error":"Локальный режим отключён"}';exit;}
        $raw=file_get_contents('php://input',false,null,0,1025);
        if($raw===false||strlen($raw)>1024)throw new InvalidArgumentException('Неверный запрос.');
        $in=json_decode($raw,true,512,JSON_THROW_ON_ERROR);
        if(!is_string($in['device']??null))throw new InvalidArgumentException('Нет идентификатора устройства.');
        echo json_encode(localStudent(db(),$config,$in['device']),JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);exit;
    }elseif($action==='login'){
        if($method!=='POST'){http_response_code(405);exit;}
        $raw=file_get_contents('php://input',false,null,0,8193);
        if($raw===false||strlen($raw)>8192)throw new InvalidArgumentException('Неверный запрос.');
        $in=json_decode($raw,true,512,JSON_THROW_ON_ERROR);
        if(!is_array($in)||!is_string($in['username']??null)||!is_string($in['password']??null))throw new InvalidArgumentException('Введите логин и пароль.');
        authClearBearer();
        if(!authLogin(trim($in['username']),$in['password'])){http_response_code(401);echo json_encode(['error'=>'Неверный логин или пароль либо превышено число попыток.'],JSON_UNESCAPED_UNICODE);exit;}
    }elseif($action==='logout'){
        if($method!=='POST'){http_response_code(405);exit;}
        $db=dbConnection();$token=authBearerHeader();
        if(preg_match('/^Bearer ([a-f0-9]{64})$/D',$token,$m)){
            groupQuery($db,'DELETE FROM student_tokens WHERE token_hash=?',[hash('sha256',$m[1])]);
        }else{http_response_code(401);exit;}
        echo '{"ok":true}';exit;
    }elseif($action!=='groups'||$method!=='GET'){http_response_code(405);exit;}
    $db=$action==='login'?db():dbConnection();
    $u=authCurrent($db);
    if(!$u){http_response_code(401);echo json_encode(['error'=>'Сессия учащегося недоступна.','code'=>authBearerHeader()===''?'authorization_missing':'session_invalid'],JSON_UNESCAPED_UNICODE);exit;}
    if($u['role']!=='student'){
        if($action==='login')authLogout();
        http_response_code(403);echo json_encode(['error'=>'В приложении разрешён вход только учащимся.'],JSON_UNESCAPED_UNICODE);exit;
    }
    if($action==='login'){lessonSchema($db);voiceSchema($db);}
    $result=[];
    if($action==='login'){
        $token=bin2hex(random_bytes(32));
        groupQuery($db,'INSERT INTO student_tokens(token_hash,user_id,session_version,created_at) VALUES(?,?,?,?)',[hash('sha256',$token),$u['id'],$u['session_version'],time()]);
        $result['token']=$token;
        authLogout();
    }
    if(session_status()===PHP_SESSION_ACTIVE)session_write_close();
    $groups=groupQuery($db,'SELECT g.id,g.name FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name',[$u['id']])->fetchAll();
    echo json_encode($result+['name'=>$u['display_name'],'groups'=>$groups],JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);
}catch(InvalidArgumentException|JsonException $e){http_response_code(400);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);}
catch(Throwable $e){error_log('MiniVR student API: '.$e->getMessage());http_response_code(500);echo '{"error":"Ошибка сервера"}';}
