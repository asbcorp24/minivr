<?php
declare(strict_types=1);
require_once __DIR__.'/classroom-voice.php';

function localClassroomConfig():?array {
    $file=dirname(DB_PATH).'/local-classroom.php';
    if(!is_file($file))return null;
    $config=require $file;
    if(!is_array($config)||empty($config['enabled']))return null;
    // Never trust X-Forwarded-For or Host as proof of LAN access.
    $ip=$_SERVER['REMOTE_ADDR']??'';
    if(!filter_var($ip,FILTER_VALIDATE_IP))return null;
    $packed=@inet_pton($ip);
    if($packed===false||strlen($packed)!==4)return null;
    $a=ord($packed[0]);$b=ord($packed[1]);
    if(!($a===10||($a===172&&$b>=16&&$b<=31)||($a===192&&$b===168)||$a===127))return null;
    return $config;
}
function localStudent(PDO $db,array $config,string $device):array {
    if(!preg_match('/^[a-f0-9]{64}$/D',$device))throw new InvalidArgumentException('Неверный идентификатор устройства.');
    $group=(int)($config['group_id']??0);
    if($group<=0)throw new RuntimeException('Локальная учебная группа не настроена.');
    authSchema($db);lessonSchema($db);voiceSchema($db);
    $username='lan-'.substr(hash('sha256',$device),0,60);
    dbBeginGroupWrite($db,$group);
    try{
        $q=$db->prepare('SELECT id,display_name,session_version,active,role FROM users WHERE username=?');$q->execute([$username]);$u=$q->fetch();$q->closeCursor();
        if(!$u){
            // Serialize enrollment in the configured group; the ID provides a unique fallback.
            $names=$db->query("SELECT display_name FROM users WHERE username LIKE 'lan-%'")->fetchAll(PDO::FETCH_COLUMN);
            $next=1;foreach($names as $name)if(preg_match('/^Ученик-([0-9]+)$/uD',$name,$m))$next=max($next,(int)$m[1]+1);
            $limit=max(1,min(1000,(int)($config['max_students']??100)));
            if(count($names)>=$limit)throw new RuntimeException('Достигнут лимит локальных учащихся.');
            $name='Ученик-'.$next;
            $db->prepare("INSERT INTO users(username,display_name,password_hash,role) VALUES(?,?,?,'student')")->execute([$username,$name,password_hash(bin2hex(random_bytes(32)),PASSWORD_DEFAULT)]);
            $u=['id'=>(int)$db->lastInsertId(),'display_name'=>$name,'session_version'=>1,'active'=>1,'role'=>'student'];
        }
        if(!$u['active']||$u['role']!=='student')throw new RuntimeException('Устройство заблокировано.');
        $db->prepare('INSERT OR IGNORE INTO teaching_members(group_id,student_id) VALUES(?,?)')->execute([$group,$u['id']]);
        $token=bin2hex(random_bytes(32));
        $db->prepare('DELETE FROM student_tokens WHERE user_id=?')->execute([$u['id']]);
        $db->prepare('INSERT INTO student_tokens(token_hash,user_id,session_version,created_at) VALUES(?,?,?,?)')->execute([hash('sha256',$token),$u['id'],$u['session_version'],time()]);
        $q=$db->prepare('SELECT id,name FROM teaching_groups WHERE id=?');$q->execute([$group]);$g=$q->fetch();$q->closeCursor();
        if(!$g)throw new RuntimeException('Локальная группа не найдена.');
        dbCommitGroupWrite($db);
        return ['token'=>$token,'name'=>$u['display_name'],'groups'=>[$g],'local'=>true];
    }catch(Throwable $e){dbRollbackGroupWrite($db);throw $e;}
}
