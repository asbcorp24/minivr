<?php
declare(strict_types=1);
require_once __DIR__.'/group-lessons.php';
function eduSchema(PDO $db):void{
 $id=dbIsMysql($db)?'BIGINT AUTO_INCREMENT PRIMARY KEY':'INTEGER PRIMARY KEY AUTOINCREMENT';
 $db->exec("CREATE TABLE IF NOT EXISTS edu_items(id $id,tour_id BIGINT NOT NULL,scene_id BIGINT NOT NULL,kind VARCHAR(16) NOT NULL,body TEXT NOT NULL)");
 $db->exec("CREATE TABLE IF NOT EXISTS edu_attempts(id $id,item_id BIGINT NOT NULL,student_id BIGINT NOT NULL,group_id BIGINT NOT NULL,tour_id BIGINT NOT NULL,lesson VARCHAR(64) NOT NULL,correct INTEGER NOT NULL,points INTEGER NOT NULL,created_at BIGINT NOT NULL)");
 $db->exec("CREATE TABLE IF NOT EXISTS edu_gaze(group_id BIGINT NOT NULL,student_id BIGINT NOT NULL,lesson VARCHAR(64) NOT NULL,scene_id BIGINT NOT NULL,yaw DOUBLE NOT NULL,pitch DOUBLE NOT NULL,seen BIGINT NOT NULL,PRIMARY KEY(group_id,student_id))");
 $db->exec("CREATE TABLE IF NOT EXISTS edu_tour_settings(tour_id BIGINT PRIMARY KEY,launch_mode VARCHAR(16) NOT NULL DEFAULT 'auto')");
}
function eduTourLaunchMode(PDO $db,int $tour):string{
 $q=groupQuery($db,'SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?',[$tour]);
 $mode=(string)($q->fetchColumn()?:'auto');
 return in_array($mode,['auto','manual'],true)?$mode:'auto';
}
function eduSaveTourLaunchMode(PDO $db,int $tour,string $mode):void{
 if($tour<1||!in_array($mode,['auto','manual'],true))throw new InvalidArgumentException('Выберите автоматический или ручной запуск.');
 if(dbIsMysql($db))groupQuery($db,'INSERT INTO edu_tour_settings(tour_id,launch_mode) VALUES(?,?) ON DUPLICATE KEY UPDATE launch_mode=VALUES(launch_mode)',[$tour,$mode]);
 else groupQuery($db,'INSERT INTO edu_tour_settings(tour_id,launch_mode) VALUES(?,?) ON CONFLICT(tour_id) DO UPDATE SET launch_mode=excluded.launch_mode',[$tour,$mode]);
}
function eduQuizBodyFromForm(array $in):array{
 $options=$in['options']??[];$correct=$in['correct']??[];
 if(!is_array($options)||!is_array($correct))throw new InvalidArgumentException('Заполните варианты ответа.');
 $selected=[];
 foreach($correct as $value){$index=filter_var($value,FILTER_VALIDATE_INT);if($index===false)throw new InvalidArgumentException('Неверный правильный ответ.');$selected[]=(int)$index;}
 $selected=array_values(array_unique($selected));
 if(count($selected)!==1)throw new InvalidArgumentException('Отметьте галочкой ровно один правильный ответ.');
 return eduBody(['prompt'=>$in['prompt']??'','description'=>$in['description']??'','points'=>$in['points']??1,'options'=>array_values($options),'answer'=>$selected[0],'audio'=>$in['audio']??''],'quiz');
}
function eduNumber($v,float $min,float $max):float{if(!is_numeric($v)||!is_finite((float)$v)||(float)$v<$min||(float)$v>$max)throw new InvalidArgumentException('Неверные координаты или число.');return (float)$v;}
function eduBody(array $in,string $kind):array{
 $prompt=trim((string)($in['prompt']??''));if($prompt===''||strlen($prompt)>2000)throw new InvalidArgumentException('Введите текст задания (до 2000 байт).');
 $b=['prompt'=>$prompt,'description'=>substr((string)($in['description']??''),0,4000),'points'=>(int)eduNumber($in['points']??1,1,100)];
 $audio=trim((string)($in['audio']??''));
 if($audio!==''){
  if(!preg_match('~^/uploads/education-audio/[a-f0-9]{32}\\.(?:mp3|ogg|wav|m4a)$~D',$audio))throw new InvalidArgumentException('Загрузите аудио через поле задания.');
  $b['audio']=$audio;
 }
 if($kind==='quiz'){
  $options=$in['options']??[];if(!is_array($options)||count($options)<2||count($options)>8)throw new InvalidArgumentException('Введите 2–8 вариантов.');
  $b['options']=array_map(static function($x){$x=trim((string)$x);if($x===''||strlen($x)>500)throw new InvalidArgumentException('Неверный вариант.');return $x;},array_values($options));
  $b['answer']=(int)eduNumber($in['answer']??-1,0,count($options)-1);
 }else{$b['yaw']=eduNumber($in['yaw']??null,-180,180);$b['pitch']=eduNumber($in['pitch']??null,-90,90);$b['radius']=eduNumber($in['radius']??8,1,60);}
 if($kind==='find'&&!empty($in['polygon'])){
  $points=is_string($in['polygon'])?json_decode($in['polygon'],true,512,JSON_THROW_ON_ERROR):$in['polygon'];
  if(!is_array($points)||count($points)<3||count($points)>80)throw new InvalidArgumentException('Полигон: 3–80 точек.');
  $b['polygon']=array_map(static function($p){if(!is_array($p)||count($p)!==2)throw new InvalidArgumentException('Неверная точка.');return [eduNumber($p[0]??null,-180,180),eduNumber($p[1]??null,-90,90)];},array_values($points));
 }
 return $b;
}
function eduPublic(array $r):array{
 $b=json_decode($r['body'],true,512,JSON_THROW_ON_ERROR);
 if($r['kind']==='quiz')unset($b['answer']);
 if($r['kind']==='find')unset($b['yaw'],$b['pitch'],$b['radius'],$b['description'],$b['polygon']);
 return ['id'=>(int)$r['id'],'scene_id'=>(int)$r['scene_id'],'kind'=>$r['kind']]+$b;
}
function eduSceneAllowed(array $state,int $sceneId):bool{
 if(!in_array($state['status'],['running','paused'],true))return false;
 $current=(int)($state['index']??-1);
 foreach($state['scenes']??[] as $index=>$scene)if($index<=$current&&(int)($scene['id']??0)===$sceneId)return true;
 return false;
}
function eduScore(array $r,array $in):bool{
 $b=json_decode($r['body'],true,512,JSON_THROW_ON_ERROR);
 if($r['kind']==='quiz')return (int)eduNumber($in['answer']??-1,0,count($b['options'])-1)===$b['answer'];
 if($r['kind']!=='find')throw new InvalidArgumentException('Это информационная метка.');
 if(!empty($b['polygon']))return eduPolygonContains($b['polygon'],eduNumber($in['yaw']??null,-180,180),eduNumber($in['pitch']??null,-90,90));
 $yaw=deg2rad(eduNumber($in['yaw']??null,-180,180));$pitch=deg2rad(eduNumber($in['pitch']??null,-90,90));
 $y=deg2rad($b['yaw']);$p=deg2rad($b['pitch']);
 return rad2deg(acos(max(-1,min(1,sin($p)*sin($pitch)+cos($p)*cos($pitch)*cos($yaw-$y)))))<=$b['radius'];
}
function eduTourAccess(PDO $db,int $tour):void{
 if(!groupQuery($db,'SELECT 1 FROM tours WHERE id=? AND published=1',[$tour])->fetchColumn())throw new RuntimeException('Экскурсия недоступна.');
}

/** Equirectangular polygon with longitude unwrapping across the panorama seam. */
function eduPolygonContains(array $points,float $yaw,float $pitch):bool{
 $wrap=static fn(float $x):float=>fmod(fmod($x+180,360)+360,360)-180;
 $p=[];$prev=(float)$points[0][0];
 foreach($points as $v){$x=$prev+$wrap((float)$v[0]-$prev);$p[]=[$x,(float)$v[1]];$prev=$x;}
 $center=array_sum(array_column($p,0))/count($p);$x=$center+$wrap($yaw-$center);$inside=false;
 for($i=0,$j=count($p)-1;$i<count($p);$j=$i++){
  [$a,$b]=$p[$j];[$c,$d]=$p[$i];
  $cross=($x-$a)*($d-$b)-($pitch-$b)*($c-$a);
  if(abs($cross)<1e-7&&$x>=min($a,$c)-1e-7&&$x<=max($a,$c)+1e-7&&$pitch>=min($b,$d)-1e-7&&$pitch<=max($b,$d)+1e-7)return true;
  if(($b>$pitch)!==($d>$pitch)&&$x<($c-$a)*($pitch-$b)/($d-$b)+$a)$inside=!$inside;
 }
 return $inside;
}
function eduReport(PDO $db,int $group=0,int $student=0):array{
 $where=['a.group_id > 0'];$args=[];if($group){$where[]='a.group_id=?';$args[]=$group;}if($student){$where[]='a.student_id=?';$args[]=$student;}
 return groupQuery($db,'SELECT u.display_name,t.title,a.student_id,a.tour_id,a.group_id,a.lesson,SUM(a.attempts) attempts,SUM(a.correct) correct,SUM(a.points) points,MIN(a.first_at) first_at,MAX(a.last_at) last_at FROM (SELECT student_id,tour_id,group_id,lesson,item_id,COUNT(*) attempts,MAX(correct) correct,MAX(points) points,MIN(created_at) first_at,MAX(created_at) last_at FROM edu_attempts GROUP BY student_id,tour_id,group_id,lesson,item_id) a JOIN users u ON u.id=a.student_id JOIN tours t ON t.id=a.tour_id'.($where?' WHERE '.implode(' AND ',$where):'').' GROUP BY u.display_name,t.title,a.student_id,a.tour_id,a.group_id,a.lesson ORDER BY last_at DESC',$args)->fetchAll(PDO::FETCH_ASSOC);
}
