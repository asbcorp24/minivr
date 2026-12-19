<?php
declare(strict_types=1);
require_once __DIR__.'/db.php';

function authSchema(PDO $db):void {
    if(dbIsMysql($db))return;
    $db->exec("CREATE TABLE IF NOT EXISTS student_tokens (token_hash TEXT PRIMARY KEY,user_id INTEGER NOT NULL,session_version INTEGER NOT NULL,created_at INTEGER NOT NULL); CREATE INDEX IF NOT EXISTS student_tokens_user ON student_tokens(user_id);
    CREATE TABLE IF NOT EXISTS users (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        username TEXT NOT NULL COLLATE NOCASE UNIQUE,
        display_name TEXT NOT NULL,
        password_hash TEXT NOT NULL,
        role TEXT NOT NULL CHECK(role IN ('student','teacher','admin')),
        active INTEGER NOT NULL DEFAULT 1,
        session_version INTEGER NOT NULL DEFAULT 1,
        created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
    );
    CREATE TABLE IF NOT EXISTS auth_attempts (
        bucket TEXT PRIMARY KEY, attempts INTEGER NOT NULL, expires INTEGER NOT NULL
    )");
}
function authStart():void {
    if(session_status()===PHP_SESSION_ACTIVE)return;
    ini_set('session.use_strict_mode','1');
    session_set_cookie_params(['lifetime'=>0,'path'=>'/','secure'=>!empty($_SERVER['HTTPS'])&&$_SERVER['HTTPS']!=='off','httponly'=>true,'samesite'=>'Lax']);
    session_start();
}
function authRoles():array {return ['student'=>'Учащийся','teacher'=>'Преподаватель','admin'=>'Администратор'];}
function authEscape($v):string{return htmlspecialchars((string)$v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
function authCsrf():string {authStart();return $_SESSION['auth_csrf']??=bin2hex(random_bytes(32));}
function authCheckCsrf():void {
    if(!is_string($_POST['csrf']??null)||!hash_equals(authCsrf(),$_POST['csrf'])){http_response_code(403);exit('Неверный защитный токен.');}
}
function authBearerHeader():string {
    foreach(['HTTP_AUTHORIZATION','REDIRECT_HTTP_AUTHORIZATION','HTTP_X_MINIVR_AUTHORIZATION','REDIRECT_HTTP_X_MINIVR_AUTHORIZATION'] as $key){
        if(isset($_SERVER[$key])&&is_string($_SERVER[$key])&&$_SERVER[$key]!=='')return $_SERVER[$key];
    }
    return '';
}
function authClearBearer():void {
    foreach(['HTTP_AUTHORIZATION','REDIRECT_HTTP_AUTHORIZATION','HTTP_X_MINIVR_AUTHORIZATION','REDIRECT_HTTP_X_MINIVR_AUTHORIZATION'] as $key)unset($_SERVER[$key]);
}
function authCurrent(?PDO $connection=null):?array {
    // Native student tokens are read-only credentials, never web admin sessions.
    $bearer=authBearerHeader();
    if(in_array(basename($_SERVER['SCRIPT_NAME']??''),['student.php','group-lesson.php','classroom-voice.php','education.php'],true)&&str_starts_with($bearer,'Bearer ')){
        $token=substr($bearer,7);
        if(!preg_match('/^[a-f0-9]{64}$/D',$token))return null;
        $db=$connection??db();
        $q=$db->prepare("SELECT u.id,u.username,u.display_name,u.role,u.active,u.session_version FROM student_tokens t JOIN users u ON u.id=t.user_id WHERE t.token_hash=? AND u.active=1 AND u.role='student' AND u.session_version=t.session_version");
        $q->execute([hash('sha256',$token)]);
        return $q->fetch()?:null;
    }
    authStart();
    if(isset($_SESSION['user_id'])){
        $db=$connection??db();if($connection===null)authSchema($db);
        $q=$db->prepare('SELECT id,username,display_name,role,active,session_version FROM users WHERE id=?');$q->execute([(int)$_SESSION['user_id']]);$u=$q->fetch();
        if(!$u||!(int)$u['active']||(int)$u['session_version']!==(int)($_SESSION['user_version']??0)){
            $_SESSION=[];return null;
        }
        $_SESSION['admin']=$u['role']==='admin';return $u;
    }
    // Existing config administrator remains available for recovery and legacy tools.
    if(!empty($_SESSION['admin']))return ['id'=>0,'username'=>ADMIN_USER,'display_name'=>'Администратор','role'=>'admin','active'=>1];
    return null;
}
function authLogin(string $username,string $password):bool {
    authStart();$db=db();authSchema($db);
    if(strlen($username)>100||strlen($password)>1024)return false;
    $bucket=hash('sha256',(string)($_SERVER['REMOTE_ADDR']??'unknown'));
    $now=time();
    $db->prepare('DELETE FROM auth_attempts WHERE expires<=?')->execute([$now]);
    $db->beginTransaction();
    try {
        $db->prepare('INSERT OR IGNORE INTO auth_attempts(bucket,attempts,expires) VALUES(?,0,?)')->execute([$bucket,$now+900]);
        $db->prepare('UPDATE auth_attempts SET attempts=attempts+1 WHERE bucket=?')->execute([$bucket]);
        $q=$db->prepare('SELECT attempts FROM auth_attempts WHERE bucket=?');$q->execute([$bucket]);$attempts=(int)$q->fetchColumn();
        $db->commit();
    }catch(Throwable $e){$db->rollBack();throw $e;}
    if($attempts>15)return false;
    $q=$db->prepare('SELECT * FROM users WHERE username=?');$q->execute([$username]);$u=$q->fetch();
    $legacy=hash_equals((string)ADMIN_USER,$username)&&hash_equals((string)ADMIN_PASSWORD,$password);
    if(!$legacy){
        $verified=password_verify($password,$u['password_hash']??'$2y$10$92IXUNpkjO0rOQ5byMi.Ye4oKoEa3Ro9llC/.og/at2uheWG/igi.');
        if(!$u||!$verified||!(int)$u['active'])return false;
    }
    session_regenerate_id(true);$_SESSION=[];
    if($legacy){$_SESSION['admin']=true;}
    else{$_SESSION['user_id']=(int)$u['id'];$_SESSION['user_version']=(int)$u['session_version'];$_SESSION['admin']=$u['role']==='admin';}
    $db->prepare('DELETE FROM auth_attempts WHERE bucket=?')->execute([$bucket]);
    return true;
}
function authLogout():void {
    authStart();$_SESSION=[];
    $p=session_get_cookie_params();setcookie(session_name(),'',time()-3600,$p['path'],$p['domain'],$p['secure'],$p['httponly']);session_destroy();
}
function authRequire(array $roles):array {
    $u=authCurrent();
    if(!$u){header('Location:/login.php');exit;}
    if(!in_array($u['role'],$roles,true)){http_response_code(403);exit('Доступ запрещён.');}
    return $u;
}
function authCreateUser(PDO $db,string $username,string $name,string $password,string $role):void {
    if(!preg_match('/^[a-zA-Z0-9_.-]{3,64}$/D',$username)||strcasecmp($username,(string)ADMIN_USER)===0)throw new InvalidArgumentException('Логин: 3–64 латинских символа, цифры, точка, дефис или подчёркивание. Логин системного администратора зарезервирован.');
    if(trim($name)===''||strlen($name)>400)throw new InvalidArgumentException('Укажите имя пользователя.');
    if(strlen($password)<10||strlen($password)>72)throw new InvalidArgumentException('Пароль должен содержать от 10 до 72 байт.');
    if(!isset(authRoles()[$role]))throw new InvalidArgumentException('Неверная роль.');
    $q=$db->prepare('INSERT INTO users(username,display_name,password_hash,role) VALUES(?,?,?,?)');
    $q->execute([$username,trim($name),password_hash($password,PASSWORD_DEFAULT),$role]);
}

/** Public registration can never create an administrator account. */
function authRegister(string $username,string $name,string $password,string $role):void {
    authStart();
    if(authCurrent())throw new RuntimeException('Вы уже вошли в систему.');
    if(!in_array($role,['student','teacher'],true))throw new InvalidArgumentException('Выберите роль учащегося или преподавателя.');
    $db=db();authSchema($db);
    $now=time();
    $bucket=hash('sha256','registration:'.(string)($_SERVER['REMOTE_ADDR']??'unknown'));
    $db->beginTransaction();
    try {
        $db->prepare('DELETE FROM auth_attempts WHERE expires<=?')->execute([$now]);
        $db->prepare('INSERT OR IGNORE INTO auth_attempts(bucket,attempts,expires) VALUES(?,0,?)')->execute([$bucket,$now+600]);
        $db->prepare('UPDATE auth_attempts SET attempts=attempts+1 WHERE bucket=?')->execute([$bucket]);
        $q=$db->prepare('SELECT attempts FROM auth_attempts WHERE bucket=?');$q->execute([$bucket]);$attempts=(int)$q->fetchColumn();
        $db->commit();
    }catch(Throwable $e){$db->rollBack();throw $e;}
    if($attempts>30)throw new RuntimeException('Слишком много попыток регистрации. Повторите позже.');
    try{authCreateUser($db,$username,$name,$password,$role);}
    catch(PDOException $e){
        $q=$db->prepare('SELECT 1 FROM users WHERE username=?');$q->execute([$username]);
        if($q->fetchColumn())throw new RuntimeException('Этот логин уже занят.');
        throw $e;
    }
    $id=(int)$db->lastInsertId();
    session_regenerate_id(true);
    $_SESSION=['user_id'=>$id,'user_version'=>1,'admin'=>false];
}
