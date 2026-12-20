<?php
require_once __DIR__.'/../src/education.php';
function check($condition,$message){if(!$condition)throw new RuntimeException($message);}
$p=[[170,-10],[-170,-10],[-170,10],[170,10]];
check(eduPolygonContains($p,179,0),'east seam');
check(eduPolygonContains($p,-179,0),'west seam');
check(eduPolygonContains($p,180,0),'positive seam meridian');
check(eduPolygonContains($p,-180,0),'negative seam meridian');
check(eduPolygonContains($p,170,0),'polygon boundary');
check(!eduPolygonContains($p,0,0),'opposite direction');
check(!eduPolygonContains($p,179,30),'outside latitude');
$b=eduBody(['prompt'=>'Find','yaw'=>0,'pitch'=>0,'polygon'=>$p],'find');
$r=['id'=>1,'scene_id'=>2,'kind'=>'find','body'=>json_encode($b)];
check(eduScore($r,['yaw'=>-179,'pitch'=>0]),'polygon score');
check(!isset(eduPublic($r)['polygon']),'hidden answer');
$q=['id'=>2,'scene_id'=>0,'kind'=>'quiz','body'=>json_encode(eduBody(['prompt'=>'Question','options'=>['A','B'],'answer'=>1],'quiz'))];
check(eduScore($q,['answer'=>1]),'quiz answer');
check(!eduScore($q,['answer'=>0]),'wrong answer');
check(!isset(eduPublic($q)['answer']),'answer secrecy');
$lessonState=['status'=>'running','index'=>1,'scenes'=>[['id'=>10],['id'=>20],['id'=>30]]];
check(eduSceneAllowed($lessonState,10),'pinned previous scene remains answerable');
check(eduSceneAllowed($lessonState,20),'current scene remains answerable');
check(!eduSceneAllowed($lessonState,30),'future scene is not answerable early');
$lessonState['status']='finished';
check(!eduSceneAllowed($lessonState,10),'scene tasks close when lesson is finished');
$audio='/uploads/education-audio/0123456789abcdef0123456789abcdef.mp3';
$spoken=eduBody(['prompt'=>'Find the object','yaw'=>12,'pitch'=>4,'radius'=>8,'audio'=>$audio],'find');
$spokenRow=['id'=>3,'scene_id'=>2,'kind'=>'find','body'=>json_encode($spoken)];
check(($spokenRow['body']!=='')&&eduPublic($spokenRow)['audio']===$audio,'task audio is exposed to the player');
$badAudio=false;try{eduBody(['prompt'=>'Find','yaw'=>0,'pitch'=>0,'audio'=>'https://evil.example/sound.mp3'],'find');}catch(InvalidArgumentException $e){$badAudio=true;}
check($badAudio,'external audio URL is rejected');

$formQuiz=eduQuizBodyFromForm(['prompt'=>'Where is bile produced?','options'=>['Stomach','Liver','Pancreas'],'correct'=>['1'],'points'=>2]);
check($formQuiz['options']===['Stomach','Liver','Pancreas'],'form options order');
check($formQuiz['answer']===1,'checkbox maps to answer index');
$spokenQuiz=eduQuizBodyFromForm(['prompt'=>'Question','options'=>['One','Two'],'correct'=>['1'],'points'=>3,'audio'=>$audio]);
check($spokenQuiz['audio']===$audio,'in-scene quiz audio is retained by the form builder');
$missingCorrect=false;try{eduQuizBodyFromForm(['prompt'=>'Q','options'=>['A','B'],'correct'=>[]]);}catch(InvalidArgumentException $e){$missingCorrect=true;}
check($missingCorrect,'one correct checkbox is required');
$multipleCorrect=false;try{eduQuizBodyFromForm(['prompt'=>'Q','options'=>['A','B'],'correct'=>['0','1']]);}catch(InvalidArgumentException $e){$multipleCorrect=true;}
check($multipleCorrect,'multiple correct checkboxes are rejected');
$db=new PDO('sqlite::memory:',null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION]);
$db->exec("CREATE TABLE users(id INTEGER PRIMARY KEY,display_name TEXT); CREATE TABLE tours(id INTEGER PRIMARY KEY,title TEXT)");
$db->exec("INSERT INTO users VALUES(1,'Student'); INSERT INTO tours VALUES(1,'Tour')");
eduSchema($db);
$db->exec("INSERT INTO edu_attempts(item_id,student_id,group_id,tour_id,lesson,correct,points,created_at) VALUES(1,1,0,1,'',1,10,1000),(1,1,2,1,'lesson',0,0,2000),(1,1,2,1,'lesson',1,2,3000)");
$rows=eduReport($db,0,1);
check(count($rows)===1&&(int)$rows[0]['group_id']===2&&(int)$rows[0]['points']===2,'Personal journal excludes old standalone attempts');
$groupRows=eduReport($db,2,0);
check(count($groupRows)===1&&(int)$groupRows[0]['attempts']===2&&(int)$groupRows[0]['correct']===1&&(int)$groupRows[0]['points']===2,'Group journal aggregates retries without double-counting score');
echo "Education tests passed\n";
