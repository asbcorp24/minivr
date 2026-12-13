<?php
declare(strict_types=1);
require_once __DIR__.'/group-lessons.php';

function presenceSchema(PDO $db):void {
    if(dbIsMysql($db)){
        $db->exec("CREATE TABLE IF NOT EXISTS classroom_presence (group_id BIGINT NOT NULL, student_id BIGINT NOT NULL, last_seen BIGINT NOT NULL, PRIMARY KEY(group_id,student_id)) ENGINE=InnoDB");
    }else{
        $db->exec("CREATE TABLE IF NOT EXISTS classroom_presence (group_id INTEGER NOT NULL, student_id INTEGER NOT NULL, last_seen INTEGER NOT NULL, PRIMARY KEY(group_id,student_id))");
    }
}
function presenceTouch(PDO $db,int $group,int $student,int $now):void {
    $last=groupQuery($db,'SELECT last_seen FROM classroom_presence WHERE group_id=? AND student_id=?',[$group,$student])->fetchColumn();
    if($last!==false && (int)$last >= $now-5000)return;
    $sql=dbIsMysql($db)
        ? 'INSERT INTO classroom_presence(group_id,student_id,last_seen) VALUES(?,?,?) ON DUPLICATE KEY UPDATE last_seen=GREATEST(last_seen,VALUES(last_seen))'
        : 'INSERT INTO classroom_presence(group_id,student_id,last_seen) VALUES(?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET last_seen=MAX(last_seen,excluded.last_seen)';
    groupQuery($db,$sql,[$group,$student,$now]);
}
function presenceMembers(PDO $db,int $group,int $now):array {
    $rows=groupQuery($db,"SELECT u.id,u.display_name,p.last_seen FROM teaching_members m JOIN users u ON u.id=m.student_id LEFT JOIN classroom_presence p ON p.group_id=m.group_id AND p.student_id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name,u.id",[$group])->fetchAll(PDO::FETCH_ASSOC);
    foreach($rows as &$r){
        $r['id']=(int)$r['id'];
        $r['last_seen']=$r['last_seen']===null?null:(int)$r['last_seen'];
        $r['online']=$r['last_seen']!==null && $now-$r['last_seen']<=20000;
    }unset($r);
    return $rows;
}
