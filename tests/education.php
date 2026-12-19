<?php
require_once __DIR__.'/../src/education.php';
function check($condition,$message){if(!$condition)throw new RuntimeException($message);}
$p=[[170,-10],[-170,-10],[-170,10],[170,10]];
check(eduPolygonContains($p,179,0),'east seam');
check(eduPolygonContains($p,-179,0),'west seam');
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
$formQuiz=eduQuizBodyFromForm(['prompt'=>'Where is bile produced?','options'=>['Stomach','Liver','Pancreas'],'correct'=>['1'],'points'=>2]);
check($formQuiz['options']===['Stomach','Liver','Pancreas'],'form options order');
check($formQuiz['answer']===1,'checkbox maps to answer index');
$missingCorrect=false;try{eduQuizBodyFromForm(['prompt'=>'Q','options'=>['A','B'],'correct'=>[]]);}catch(InvalidArgumentException $e){$missingCorrect=true;}
check($missingCorrect,'one correct checkbox is required');
$multipleCorrect=false;try{eduQuizBodyFromForm(['prompt'=>'Q','options'=>['A','B'],'correct'=>['0','1']]);}catch(InvalidArgumentException $e){$multipleCorrect=true;}
check($multipleCorrect,'multiple correct checkboxes are rejected');
echo "Education tests passed\n";
