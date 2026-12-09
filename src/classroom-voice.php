<?php
declare(strict_types=1);
require_once __DIR__.'/group-lessons.php';
const VOICE_MAX_BYTES=1048576;
const VOICE_TTL=600000;
function voiceDir():string{return defined('CLASSROOM_VOICE_DIR')?CLASSROOM_VOICE_DIR:dirname(DB_PATH).'/classroom-voice';}
function voiceSchema(PDO $db):void{
    $db->exec("CREATE TABLE IF NOT EXISTS classroom_voice(id INTEGER PRIMARY KEY AUTOINCREMENT,group_id INTEGER NOT NULL,lesson TEXT NOT NULL,token TEXT NOT NULL UNIQUE,mime TEXT NOT NULL,created INTEGER NOT NULL)");
    $db->exec("CREATE INDEX IF NOT EXISTS classroom_voice_group ON classroom_voice(group_id,lesson,id)");
}
function voiceMime(string $prefix):string{
    if(substr($prefix,0,4)==="\x1a\x45\xdf\xa3")return 'audio/webm';
    if(substr($prefix,0,4)==='OggS')return 'audio/ogg';
    if(substr($prefix,4,4)==='ftyp')return 'audio/mp4';
    throw new InvalidArgumentException('Неподдерживаемый формат записи.');
}
function voiceCleanup(PDO $db,int $now):void{
    $old=groupQuery($db,'SELECT id,token FROM classroom_voice WHERE created<? LIMIT 100',[$now-VOICE_TTL])->fetchAll();
    foreach($old as $row){
        $path=voiceDir().'/'.$row['token'];
        if(is_file($path)&&!@unlink($path))continue;
        groupQuery($db,'DELETE FROM classroom_voice WHERE id=?',[$row['id']]);
    }
}
function voiceList(PDO $db,int $group,?array $state,int $now):array{
    if(!$state||!in_array($state['status'],['running','paused'],true))return [];
    if(!$db->query("SELECT 1 FROM sqlite_master WHERE type='table' AND name='classroom_voice'")->fetchColumn())return [];
    return groupQuery($db,'SELECT id,created FROM classroom_voice WHERE group_id=? AND lesson=? AND created>=? ORDER BY id',[$group,$state['lesson'],$now-VOICE_TTL])->fetchAll();
}
function voiceStore(PDO $db,array $u,int $group,string $lesson,string $bytes,int $now):int{
    if(strlen($bytes)<12||strlen($bytes)>VOICE_MAX_BYTES)throw new InvalidArgumentException('Размер записи должен быть не более 1 МБ.');
    $mime=voiceMime(substr($bytes,0,16));$token=bin2hex(random_bytes(24));
    $dir=voiceDir();if(!is_dir($dir)&&!@mkdir($dir,0700,true)&&!is_dir($dir))throw new RuntimeException('Хранилище голосовых сообщений недоступно.');
    $path=$dir.'/'.$token;
    if(file_put_contents($path,$bytes,LOCK_EX)!==strlen($bytes)){@unlink($path);throw new RuntimeException('Не удалось сохранить голосовое сообщение.');}
    @chmod($path,0600);
    try{
        $db->exec('BEGIN IMMEDIATE');
        try{
            lessonAccess($db,$u,$group,true);
            $s=lessonRead($db,$group,$now);
            if(!$s||$s['lesson']!==$lesson||!in_array($s['status'],['running','paused'],true))throw new RuntimeException('Сначала запустите экскурсию.');
            $last=(int)groupQuery($db,'SELECT COALESCE(MAX(created),0) FROM classroom_voice WHERE group_id=?',[$group])->fetchColumn();
            if($last&&$now-$last<1500)throw new RuntimeException('Слишком частая отправка.');
            $count=(int)groupQuery($db,'SELECT COUNT(*) FROM classroom_voice WHERE group_id=? AND created>=?',[$group,$now-VOICE_TTL])->fetchColumn();
            if($count>=60)throw new RuntimeException('Лимит голосовых сообщений за 10 минут.');
            groupQuery($db,'INSERT INTO classroom_voice(group_id,lesson,token,mime,created) VALUES(?,?,?,?,?)',[$group,$lesson,$token,$mime,$now]);
            $id=(int)$db->lastInsertId();$db->exec('COMMIT');return $id;
        }catch(Throwable $e){$db->exec('ROLLBACK');throw $e;}
    }catch(Throwable $e){@unlink($path);throw $e;}
}
