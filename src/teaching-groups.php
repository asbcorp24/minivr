<?php
declare(strict_types=1);
require_once __DIR__.'/auth.php';

function groupsSchema(PDO $db): void {
    if(dbIsMysql($db))return;
    authSchema($db);
    $db->exec("CREATE TABLE IF NOT EXISTS teaching_groups (
        id INTEGER PRIMARY KEY AUTOINCREMENT, owner_id INTEGER NOT NULL,
        name TEXT NOT NULL COLLATE NOCASE, UNIQUE(owner_id,name));
        CREATE TABLE IF NOT EXISTS teaching_members (
        group_id INTEGER NOT NULL, student_id INTEGER NOT NULL,
        PRIMARY KEY(group_id,student_id));
        CREATE INDEX IF NOT EXISTS teaching_members_student ON teaching_members(student_id)");
}
function groupQuery(PDO $db,string $sql,array $args=[]): PDOStatement {
    $q=$db->prepare($sql);$q->execute($args);return $q;
}
function groupAccess(PDO $db,array $actor,int $id): array {
    if(!in_array($actor['role'],['teacher','admin'],true))throw new RuntimeException('Доступ запрещён.');
    $g=groupQuery($db,'SELECT * FROM teaching_groups WHERE id=? AND (owner_id=? OR ?=1)',[$id,$actor['id'],(int)($actor['role']==='admin')])->fetch();
    if(!$g)throw new RuntimeException('Группа недоступна.');
    return $g;
}
function groupName(string $name): string {
    $name=trim($name);
    if($name===''||strlen($name)>200)throw new InvalidArgumentException('Укажите название группы.');
    return $name;
}
function groupAction(PDO $db,array $actor,array $input): void {
    if(!in_array($actor['role'],['teacher','admin'],true))throw new RuntimeException('Доступ запрещён.');
    $read=static fn($k)=>is_string($input[$k]??null)?$input[$k]:'';
    $action=$read('action');$id=(int)$read('group_id');$student=(int)$read('student_id');
    $db->beginTransaction();
    try {
        if($action==='create'){
            groupQuery($db,'INSERT INTO teaching_groups(owner_id,name) VALUES(?,?)',[$actor['id'],groupName($read('name'))]);
        }else{
            groupAccess($db,$actor,$id);
            switch($action){
                case 'rename':
                    groupQuery($db,'UPDATE teaching_groups SET name=? WHERE id=?',[groupName($read('name')),$id]);break;
                case 'delete':
                    groupQuery($db,'DELETE FROM teaching_members WHERE group_id=?',[$id]);
                    groupQuery($db,'DELETE FROM teaching_groups WHERE id=?',[$id]);break;
                case 'register':
                    authCreateUser($db,trim($read('username')),$read('display_name'),$read('password'),'student');
                    $student=(int)$db->lastInsertId();
                    groupQuery($db,'INSERT INTO teaching_members(group_id,student_id) VALUES(?,?)',[$id,$student]);break;
                case 'remove':
                    groupQuery($db,'DELETE FROM teaching_members WHERE group_id=? AND student_id=?',[$id,$student]);break;
                case 'move':
                    $target=(int)$read('target_id');groupAccess($db,$actor,$target);
                    if($target===$id)break;
                    if(!groupQuery($db,"SELECT 1 FROM teaching_members m JOIN users u ON u.id=m.student_id WHERE m.group_id=? AND m.student_id=? AND u.role='student'",[$id,$student])->fetchColumn())throw new RuntimeException('Учащийся недоступен.');
                    groupQuery($db,'INSERT OR IGNORE INTO teaching_members(group_id,student_id) VALUES(?,?)',[$target,$student]);
                    groupQuery($db,'DELETE FROM teaching_members WHERE group_id=? AND student_id=?',[$id,$student]);break;
                default:throw new InvalidArgumentException('Неизвестная операция.');
            }
        }
        $db->commit();
    }catch(Throwable $e){$db->rollBack();throw $e;}
}
