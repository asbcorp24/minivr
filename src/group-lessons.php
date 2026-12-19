<?php
declare(strict_types=1);
require_once __DIR__.'/teaching-groups.php';
function lessonSchema(PDO $db):void{
    if(dbIsMysql($db))return;
    groupsSchema($db);
    $db->exec("CREATE TABLE IF NOT EXISTS group_lessons(group_id INTEGER PRIMARY KEY, state TEXT NOT NULL)");
}
function lessonAccess(PDO $db,array $u,int $id,bool $write=false):array{
    if($u['role']!=='student')return groupAccess($db,$u,$id);
    if($write)throw new RuntimeException('Только преподаватель управляет экскурсией.');
    $g=groupQuery($db,'SELECT g.* FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE g.id=? AND m.student_id=?',[$id,$u['id']])->fetch();
    if(!$g)throw new RuntimeException('Группа недоступна.');
    return $g;
}
function lessonScenes(PDO $db,int $tour):array{
    return groupQuery($db,'SELECT s.id,s.panorama_id,COALESCE(s.title,p.title) title,COALESCE(s.duration_seconds,30) duration FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id JOIN tours t ON t.id=s.tour_id WHERE t.id=? AND t.published=1 AND p.published=1 ORDER BY s.sort_order,s.id',[$tour])->fetchAll();
}
function lessonNow():int{return (int)floor(microtime(true)*1000);}
function lessonEffective(array $s,int $now):array{
    if($s['status']!=='running')return $s;
    while($s['deadline']>0&&$now >= $s['deadline']){
        if($s['index']+1>=count($s['scenes'])){
            $s['status']='finished';$s['deadline']=0;$s['view']=null;break;
        }
        $s['index']++;$s['view']=null;
        $s['deadline']+=$s['scenes'][$s['index']]['duration']*1000;
        if(!$s['scenes'][$s['index']]['duration'])$s['deadline']=0;
    }
    return $s;
}
function lessonRead(PDO $db,int $id,int $now):?array{
    $raw=groupQuery($db,'SELECT state FROM group_lessons WHERE group_id=?',[$id])->fetchColumn();
    return $raw?lessonEffective(json_decode($raw,true,512,JSON_THROW_ON_ERROR),$now):null;
}
function lessonDuration($value):int{
    if(!is_numeric($value)||!is_finite((float)$value)||(float)$value!=(int)$value||$value<0||$value>3600)throw new InvalidArgumentException('Длительность: 0–3600 секунд.');
    return (int)$value;
}
function lessonCommand(PDO $db,array $u,int $id,array $in,int $now):array{
    dbBeginGroupWrite($db,$id);
    try{
        lessonAccess($db,$u,$id,true);
        $s=lessonRead($db,$id,$now);$cmd=$in['action']??'';
        if($cmd==='assign'){
            $tour=(int)($in['tour']??0);$scenes=lessonScenes($db,$tour);
            if(!$scenes)throw new InvalidArgumentException('Экскурсия недоступна.');
            foreach($scenes as &$scene){$scene['id']=(int)$scene['id'];$scene['panorama_id']=(int)$scene['panorama_id'];$scene['duration']=lessonDuration($scene['duration']);}unset($scene);
            $testMode='auto';$hasFinalQuiz=false;
            if(dbTableExists($db,'edu_tour_settings'))$testMode=(string)(groupQuery($db,'SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?',[$tour])->fetchColumn()?:'auto');if(!in_array($testMode,['auto','manual'],true))$testMode='auto';
            if(dbTableExists($db,'edu_items'))$hasFinalQuiz=(int)groupQuery($db,"SELECT COUNT(*) FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",[$tour])->fetchColumn()>0;
            $s=['tour'=>$tour,'scenes'=>$scenes,'index'=>0,'status'=>'ready','deadline'=>0,'remaining'=>0,'audio'=>true,'hide'=>false,'cardboard'=>false,'view'=>null,'revision'=>0,'lesson'=>bin2hex(random_bytes(12)),'test_mode'=>$testMode,'has_final_quiz'=>$hasFinalQuiz,'quiz_started'=>false];
        }else{
            if(!$s)throw new RuntimeException('Сначала выберите экскурсию.');
            if(($in['lesson']??'')!==$s['lesson'])throw new RuntimeException('Экскурсия изменилась. Повторите команду.');
            switch($cmd){
                case 'start':
                    if($s['status']==='finished'){$s['index']=0;$s['quiz_started']=false;}
                    if($s['status']!=='running'){
                        $duration=$s['status']==='paused'?$s['remaining']:$s['scenes'][$s['index']]['duration']*1000;
                        $s['deadline']=$duration>0?$now+$duration:0;$s['status']='running';
                    }break;
                case 'pause':
                    if($s['status']==='running'){$s['remaining']=max(0,$s['deadline']-$now);$s['deadline']=0;$s['status']='paused';}break;
                case 'stop':
                    $s['status']='ready';$s['index']=0;$s['deadline']=0;$s['remaining']=0;$s['view']=null;$s['quiz_started']=false;break;
                case 'quiz-start':
                    if(!in_array($s['status'],['running','paused','finished'],true))throw new RuntimeException('Сначала начните экскурсию.');
                    if(($s['test_mode']??'auto')!=='manual')throw new RuntimeException('Для этой экскурсии выбран автоматический запуск теста.');
                    if(empty($s['has_final_quiz']))throw new RuntimeException('В итоговом тесте пока нет вопросов.');
                    $s['status']='finished';$s['deadline']=0;$s['remaining']=0;$s['view']=null;$s['quiz_started']=true;break;
                case 'scene':
                    $index=filter_var($in['index']??null,FILTER_VALIDATE_INT);
                    if($index===false||!isset($s['scenes'][$index]))throw new InvalidArgumentException('Неверная панорама.');
                    $s['index']=$index;$s['view']=null;$duration=$s['scenes'][$index]['duration']*1000;
                    if($s['status']==='finished')$s['status']='ready';
                    $s['remaining']=$duration;$s['deadline']=$s['status']==='running'&&$duration?$now+$duration:0;break;
                case 'durations':
                    if(!is_array($in['durations']??null)||count($in['durations'])!==count($s['scenes']))throw new InvalidArgumentException('Неверный список длительностей.');
                    $old=$s['scenes'][$s['index']]['duration'];
                    foreach($s['scenes'] as $i=>&$scene)$scene['duration']=lessonDuration($in['durations'][$i]??null);unset($scene);
                    $new=$s['scenes'][$s['index']]['duration'];
                    if($old!==$new){$s['remaining']=$new*1000;$s['deadline']=$s['status']==='running'&&$new?$now+$new*1000:0;}break;
                case 'audio':case 'hide':case 'cardboard':
                    if(!is_bool($in['value']??null))throw new InvalidArgumentException('Неверное значение.');
                    $s[$cmd]=$in['value'];break;
                case 'view':
                    if((int)($in['scene']??0)!==$s['scenes'][$s['index']]['id'])throw new RuntimeException('Панорама уже переключилась.');
                    foreach(['yaw','pitch','fov'] as $key)if(!is_numeric($in[$key]??null)||!is_finite((float)$in[$key]))throw new InvalidArgumentException('Неверное направление.');
                    $s['view']=['yaw'=>fmod((float)$in['yaw'],360),'pitch'=>max(-85,min(85,(float)$in['pitch'])),'fov'=>max(30,min(95,(float)$in['fov'])),'stamp'=>bin2hex(random_bytes(8))];break;
                case 'ink':case 'ink-undo':case 'ink-clear':
                    $scene=(int)($in['scene']??0);
                    if($scene!==$s['scenes'][$s['index']]['id'])throw new RuntimeException('Панорама уже переключилась.');
                    $s['ink']??=[];$strokes=$s['ink'][$scene]??[];
                    if($cmd==='ink-clear')$strokes=[];
                    elseif($cmd==='ink-undo')array_pop($strokes);
                    else{
                        $stroke=lessonInkStroke($in['stroke']??null);
                        if(count($strokes)>=150)throw new RuntimeException('Лимит рисунков на панораме. Очистите рисунок.');
                        $total=0;foreach($s['ink'] as $existing)foreach($existing as $item)$total+=count($item['points']);
                        if($total+count($stroke['points'])>12000)throw new RuntimeException('Лимит рисунков экскурсии. Очистите ненужные рисунки.');
                        $strokes[]=$stroke;
                    }
                    if($strokes)$s['ink'][$scene]=$strokes;else unset($s['ink'][$scene]);
                    break;
                case 'pointer':
                    if((int)($in['scene']??0)!==$s['scenes'][$s['index']]['id'])throw new RuntimeException('Панорама уже переключилась.');
                    if(empty($in['enabled'])){$s['pointer']=null;break;}
                    foreach(['yaw','pitch'] as $k)if(!is_numeric($in[$k]??null)||!is_finite((float)$in[$k]))throw new InvalidArgumentException('Неверное направление.');
                    $s['pointer']=['scene'=>(int)$in['scene'],'yaw'=>fmod((float)$in['yaw'],360),'pitch'=>max(-90,min(90,(float)$in['pitch'])),'expires'=>$now+1800];break;
                case 'release':$s['view']=null;break;
                default:throw new InvalidArgumentException('Неизвестная команда.');
            }
        }
        $s['revision']++;
        groupQuery($db,'INSERT OR REPLACE INTO group_lessons(group_id,state) VALUES(?,?)',[$id,json_encode($s,JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE)]);
        dbCommitGroupWrite($db);return $s;
    }catch(Throwable $e){dbRollbackGroupWrite($db);throw $e;}
}

function lessonInkStroke($input):array{
    if(!is_array($input)||!is_string($input['color']??null)||!preg_match('/^#[0-9a-fA-F]{6}$/D',$input['color']))throw new InvalidArgumentException('Неверный цвет.');
    $width=$input['width']??null;
    if(!is_numeric($width)||!is_finite((float)$width)||$width<0.1||$width>3)throw new InvalidArgumentException('Неверная толщина.');
    $points=$input['points']??null;
    if(!is_array($points)||count($points)<1||count($points)>400)throw new InvalidArgumentException('Неверное число точек.');
    $clean=[];
    foreach($points as $p){
        if(!is_array($p)||count($p)!==2||!isset($p[0],$p[1])||!is_numeric($p[0])||!is_numeric($p[1])||!is_finite((float)$p[0])||!is_finite((float)$p[1])||abs((float)$p[0])>360||abs((float)$p[1])>90)throw new InvalidArgumentException('Неверные координаты.');
        $clean[]=[round((float)$p[0],3),round((float)$p[1],3)];
    }
    return ['color'=>strtolower($input['color']),'width'=>(float)$width,'points'=>$clean];
}
