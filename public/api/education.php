<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/education.php';
header('Content-Type: application/json; charset=utf-8');header('Cache-Control: private, no-store');
try{
 $db=dbConnection();$u=authCurrent($db);$method=$_SERVER['REQUEST_METHOD'];$action=$_GET['action']??'items';
 $tour=(int)($_GET['tour']??0);$group=(int)($_GET['group']??0);
 $bearer=str_starts_with(authBearerHeader(),'Bearer ');
 if($method==='POST'){
  if($group&&(!$u||$u['role']!=='student')){http_response_code(401);exit('{"error":"Для итогового теста занятия войдите как учащийся"}');}
  if($group>0&&$bearer&&(!$u||$u['role']!=='student')){http_response_code(403);exit('{"error":"Недоступно"}');}
  // Standalone public quizzes (group=0) do not mutate user state or write journal rows, so native guest clients need no browser CSRF session. Classroom answers remain protected by student bearer auth.\n  if($group>0&&!$bearer&&!hash_equals(authCsrf(),$_SERVER['HTTP_X_CSRF_TOKEN']??'')){http_response_code(403);exit('{"error":"Неверный токен"}');}
  $raw=file_get_contents('php://input',false,null,0,16385);if(strlen($raw)>16384)throw new InvalidArgumentException('Запрос слишком большой.');
  $in=json_decode($raw,true,512,JSON_THROW_ON_ERROR);if(!is_array($in))throw new InvalidArgumentException('Неверный запрос.');
 }
 $csrf=authCsrf();if(session_status()===PHP_SESSION_ACTIVE)session_write_close();
 if(!dbTableExists($db,'edu_items')||!dbTableExists($db,'edu_attempts')||!dbTableExists($db,'edu_gaze')||!dbTableExists($db,'edu_tour_settings'))eduSchema($db);
 $state=null;$now=lessonNow();
 if($group){
  if(!$u){http_response_code(401);exit('{"error":"Войдите в систему"}');}
  lessonAccess($db,$u,$group);$state=lessonRead($db,$group,$now);
 }
 if($action==='items'&&$method==='GET'){
  eduTourAccess($db,$tour);
  if($group&&(!$state||(int)$state['tour']!==$tour))throw new RuntimeException('Экскурсия изменилась.');
  if($group&&$state['status']==='finished'&&($state['test_mode']??'auto')==='manual'&&empty($state['quiz_started']))throw new RuntimeException('Ожидайте запуска итогового теста преподавателем.');
  $items=groupQuery($db,'SELECT e.* FROM edu_items e LEFT JOIN tour_scenes s ON s.id=e.scene_id LEFT JOIN panoramas p ON p.id=s.panorama_id WHERE e.tour_id=? AND (e.scene_id=0 OR (s.tour_id=e.tour_id AND p.published=1)) ORDER BY e.id',[$tour])->fetchAll(PDO::FETCH_ASSOC);
  $out=['items'=>array_map('eduPublic',$items),'csrf'=>$csrf,'student'=>($u['role']??'')==='student','lesson'=>$state['lesson']??''];
 }elseif($action==='answer'&&$method==='POST'){
  if($group&&(!$u||$u['role']!=='student'))throw new RuntimeException('Для итогового теста занятия войдите как учащийся.');
  eduTourAccess($db,$tour);
  $r=groupQuery($db,'SELECT e.* FROM edu_items e LEFT JOIN tour_scenes s ON s.id=e.scene_id LEFT JOIN panoramas p ON p.id=s.panorama_id WHERE e.id=? AND e.tour_id=? AND (e.scene_id=0 OR (s.tour_id=e.tour_id AND p.published=1))',[(int)($in['item']??0),$tour])->fetch(PDO::FETCH_ASSOC);
  if(!$r)throw new RuntimeException('Задание не найдено.');
  if($group&&(!$state||(int)$state['tour']!==$tour||($in['lesson']??'')!==$state['lesson']||((int)$r['scene_id']===0&&($state['status']!=='finished'||(($state['test_mode']??'auto')==='manual'&&empty($state['quiz_started']))))||((int)$r['scene_id']!==0&&(!in_array($state['status'],['running','paused'],true)||(int)$r['scene_id']!==(int)$state['scenes'][$state['index']]['id']))))throw new RuntimeException('Задание больше не активно.');
  $correct=eduScore($r,$in);$b=json_decode($r['body'],true);
  $points=$correct?(int)$b['points']:0;
  // Only teacher-led group lessons are recorded in the journal.
  if($group>0&&$u&&$u['role']==='student')groupQuery($db,'INSERT INTO edu_attempts(item_id,student_id,group_id,tour_id,lesson,correct,points,created_at) VALUES(?,?,?,?,?,?,?,?)',[$r['id'],$u['id'],$group,$tour,$state['lesson']??'',(int)$correct,$points,$now]);
  $out=['correct'=>$correct,'points'=>$points];
 }elseif($action==='report'&&$method==='GET'){
  if(!$u||(!$group&&$u['role']!=='student')||($group&&$u['role']==='student'))throw new RuntimeException('Отчёт недоступен.');
  $out=['rows'=>eduReport($db,$group,$group?0:(int)$u['id'])];
 }elseif($action==='gaze'&&$method==='POST'){
  if(!$group||$u['role']!=='student'||!$state||!in_array($state['status'],['running','paused'],true)||($in['lesson']??'')!==$state['lesson']||(int)($in['scene']??0)!==(int)$state['scenes'][$state['index']]['id'])throw new RuntimeException('Занятие не активно.');
  $yaw=eduNumber($in['yaw']??null,-180,180);$pitch=eduNumber($in['pitch']??null,-90,90);
  $sql=dbIsMysql($db)?'INSERT INTO edu_gaze(group_id,student_id,lesson,scene_id,yaw,pitch,seen) VALUES(?,?,?,?,?,?,?) ON DUPLICATE KEY UPDATE lesson=VALUES(lesson),scene_id=VALUES(scene_id),yaw=VALUES(yaw),pitch=VALUES(pitch),seen=VALUES(seen)':'INSERT INTO edu_gaze(group_id,student_id,lesson,scene_id,yaw,pitch,seen) VALUES(?,?,?,?,?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET lesson=excluded.lesson,scene_id=excluded.scene_id,yaw=excluded.yaw,pitch=excluded.pitch,seen=excluded.seen';
  groupQuery($db,$sql,[$group,$u['id'],$state['lesson'],(int)$in['scene'],$yaw,$pitch,$now]);$out=['ok'=>true];
 }elseif($action==='gaze'&&$method==='GET'){
  if(!$group||$u['role']==='student')throw new RuntimeException('Только преподаватель.');
  $out=['members'=>$state?groupQuery($db,'SELECT u.display_name,g.yaw,g.pitch FROM edu_gaze g JOIN teaching_members m ON m.group_id=g.group_id AND m.student_id=g.student_id JOIN users u ON u.id=g.student_id WHERE g.group_id=? AND g.lesson=? AND g.scene_id=? AND g.seen>=?',[$group,$state['lesson'],$state['scenes'][$state['index']]['id'],$now-5000])->fetchAll(PDO::FETCH_ASSOC):[]];
 }else{http_response_code(405);exit('{"error":"Неизвестная операция"}');}
 echo json_encode($out,JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);
}catch(InvalidArgumentException|RuntimeException|JsonException $e){http_response_code(400);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);}
catch(Throwable $e){error_log('MiniVR education: '.$e->getMessage());http_response_code(500);echo '{"error":"Ошибка образовательного модуля"}';}
