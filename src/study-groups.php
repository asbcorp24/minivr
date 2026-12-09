<?php
declare(strict_types=1);
require_once __DIR__.'/auth.php';

function studySchema(PDO $db):void {
    authSchema($db);
    $db->exec("CREATE TABLE IF NOT EXISTS study_groups (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        teacher_id INTEGER NOT NULL REFERENCES users(id),
        name TEXT NOT NULL COLLATE NOCASE,
        created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
        UNIQUE(teacher_id,name)
    );
    CREATE TABLE IF NOT EXISTS study_group_members (
        group_id INTEGER NOT NULL REFERENCES study_groups(id) ON DELETE CASCADE,
        student_id INTEGER NOT NULL REFERENCES users(id),
        created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
        PRIMARY KEY(group_id,student_id)
    );
    CREATE INDEX IF NOT EXISTS idx_study_members_student ON study_group_members(student_id)");
}
function studyOwnedGroup(PDO $db,int $teacher,int $group):array {
    $q=$db->prepare("SELECT g.* FROM study_groups g JOIN users u ON u.id=g.teacher_id WHERE g.id=? AND g.teacher_id=? AND u.role='teacher' AND u.active=1");
    $q->execute([$group,$teacher]);$row=$q->fetch();
    if(!$row)throw new RuntimeException('Группа не найдена или недоступна.');
    return $row;
}
function studyGroupName(string $name):string {
    $name=trim($name);
    if($name===''||strlen($name)>300)throw new InvalidArgumentException('Введите название группы (до 300 байт).');
    return $name;
}
function studyCreateGroup(PDO $db,int $teacher,string $name):int {
    $q=$db->prepare("INSERT INTO study_groups(teacher_id,name) SELECT id,? FROM users WHERE id=? AND role='teacher' AND active=1");
    $q->execute([studyGroupName($name),$teacher]);
    if($q->rowCount()!==1)throw new RuntimeException('Доступ запрещён.');
    return (int)$db->lastInsertId();
}
function studyAddStudent(PDO $db,int $teacher,int $group,int $student):void {
    studyOwnedGroup($db,$teacher,$group);
    $q=$db->prepare("SELECT id FROM users WHERE id=? AND role='student' AND active=1");$q->execute([$student]);
    if(!$q->fetchColumn())throw new RuntimeException('Учащийся не найден или заблокирован.');
    $db->prepare('INSERT OR IGNORE INTO study_group_members(group_id,student_id) VALUES(?,?)')->execute([$group,$student]);
}
function studyRegisterStudent(PDO $db,int $teacher,int $group,string $login,string $name,string $password):int {
    $db->beginTransaction();
    try{
        studyOwnedGroup($db,$teacher,$group);
        authCreateUser($db,$login,$name,$password,'student');
        $id=(int)$db->lastInsertId();
        studyAddStudent($db,$teacher,$group,$id);
        $db->commit();return $id;
    }catch(Throwable $e){$db->rollBack();throw $e;}
}
function studyRemoveStudent(PDO $db,int $teacher,int $group,int $student):void {
    studyOwnedGroup($db,$teacher,$group);
    $db->prepare('DELETE FROM study_group_members WHERE group_id=? AND student_id=?')->execute([$group,$student]);
}
function studyGroupsForStudent(PDO $db,int $student):array {
    $q=$db->prepare("SELECT g.id,g.name,u.display_name AS teacher FROM study_group_members m JOIN study_groups g ON g.id=m.group_id JOIN users u ON u.id=g.teacher_id WHERE m.student_id=? AND u.role='teacher' AND u.active=1 ORDER BY g.name,g.id");
    $q->execute([$student]);return $q->fetchAll();
}
