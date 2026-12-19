<?php
declare(strict_types=1);
require_once __DIR__.'/group-lessons.php';
function eduSchema(PDO $db):void{
 $id=dbIsMysql($db)?'BIGINT AUTO_INCREMENT PRIMARY KEY':'INTEGER PRIMARY KEY AUTOINCREMENT';
 $db->exec("CREATE TABLE IF NOT EXISTS edu_items(id $id,tour_id BIGINT NOT NULL,scene_id BIGINT NOT NULL,kind VARCHAR(16) NOT NULL,body TEXT NOT NULL)");
 $db->exec("CREATE TABLE IF NOT EXISTS edu_attempts(id $id,item_id BIGINT NOT NULL,student_id BIGINT NOT NULL,group_id BIGINT NOT NULL,tour_id BIGINT NOT NULL,lesson VARCHAR(64) NOT NULL,correct INTEGER NOT NULL,points INTEGER NOT NULL,created_at BIGINT NOT NULL)");
 $db->exec("CREATE TABLE IF NOT EXISTS edu_gaze(group_id BIGINT NOT NULL,student_id BIGINT NOT NULL,lesson VARCHAR(64) NOT NULL,scene_id BIGINT NOT NULL,yaw DOUBLE NOT NULL,pitch DOUBLE NOT NULL,seen BIGINT NOT NULL,PRIMARY KEY(group_id,student_id))");
}
function eduNumber($v,float $min,float $max):float{if(!is_numeric($v)||!is_finite((float)$v)||(float)$v<$min||(float)$v>$max)throw new InvalidArgumentException('Неверные координаты или число.');return (float)$v;}
function eduBody(array $in,string $kind):array{
 $prompt=trim((string)($in['prompt']??''));if($prompt===''||strlen($prompt)>2000)throw new InvalidArgumentException('Введите текст задания (до 2000 байт).');
 $b=['prompt'=>$prompt,'description'=>substr((string)($in['description']??''),0,4000),'points'=>(int)eduNumber($in['points']??1,1,100)];
 if($kind==='quiz'){
  $options=$in['options']??[];if(!is_array($options)||count($options)<2||count($options)>8)throw new InvalidArgumentException('Введите 2–8 вариантов.');
  $b['options']=array_map(static function($x){$x=trim((string)$x);if($x===''||strlen($x)>500)throw new InvalidArgumentException('Неверный вариант.');return $x;},array_values($options));
  $b['answer']=(int)eduNumber($in['answer']??-1,0,count($options)-1);
 }else{$b['yaw']=eduNumber($in['yaw']??null,-180,180);$b['pitch']=eduNumber($in['pitch']??null,-90,90);$b['radius']=eduNumber($in['radius']??8,1,60);}
 return $b;
}
function eduPublic(array $r):array{
 $b=json_decode($r['body'],true,512,JSON_THROW_ON_ERROR);
 if($r['kind']==='quiz')unset($b['answer']);
 if($r['kind']==='find')unset($b['yaw'],$b['pitch'],$b['radius'],$b['description']);
 return ['id'=>(int)$r['id'],'scene_id'=>(int)$r['scene_id'],'kind'=>$r['kind']]+$b;
}
function eduScore(array $r,array $in):bool{
 $b=json_decode($r['body'],true,512,JSON_THROW_ON_ERROR);
 if($r['kind']==='quiz')return (int)eduNumber($in['answer']??-1,0,count($b['options'])-1)===$b['answer'];
 if($r['kind']!=='find')throw new InvalidArgumentException('Это информационная метка.');
 $yaw=deg2rad(eduNumber($in['yaw']??null,-180,180));$pitch=deg2rad(eduNumber($in['pitch']??null,-90,90));
 $y=deg2rad($b['yaw']);$p=deg2rad($b['pitch']);
 return rad2deg(acos(max(-1,min(1,sin($p)*sin($pitch)+cos($p)*cos($pitch)*cos($yaw-$y)))))<=$b['radius'];
}
function eduTourAccess(PDO $db,int $tour):void{
 if(!groupQuery($db,'SELECT 1 FROM tours WHERE id=? AND published=1',[$tour])->fetchColumn())throw new RuntimeException('Экскурсия недоступна.');
}
