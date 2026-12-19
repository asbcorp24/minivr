<?php
require_once __DIR__.'/../src/education.php';
$u=authRequire(['student','teacher','admin']);$db=db();$group=(int)($_GET['group']??0);
if($u['role']==='student')$group=0;
else{if(!$group){http_response_code(400);exit('Выберите учебную группу.');}try{lessonAccess($db,$u,$group);}catch(RuntimeException $e){http_response_code(403);exit('Группа недоступна.');}}
eduSchema($db);header('Cache-Control: private, no-store');
$rows=eduReport($db,$group,$group?0:(int)$u['id']);
if(isset($_GET['csv'])){
 header('Content-Type: text/csv; charset=utf-8');header('Content-Disposition: attachment; filename="education-journal.csv"');
 $f=fopen('php://output','w');fwrite($f,"\xEF\xBB\xBF");fputcsv($f,['Учащийся','Экскурсия','Занятие','Попытки','Верных заданий','Баллы','Интервал ответов, с'],';','"','');
 foreach($rows as $r){$safe=static fn($v)=>preg_match('/^[\s]*[=+@-]/u',(string)$v)?"'".$v:$v;fputcsv($f,[$safe($r['display_name']),$safe($r['title']),$r['lesson'],$r['attempts'],$r['correct'],$r['points'],round(($r['last_at']-$r['first_at'])/1000)],';','"','');}exit;
}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Учебные результаты</title><link rel="stylesheet" href="/assets/admin.css"></head><body><main><p><a href="<?= $group?'/classroom.php?group='.$group:'/account.php'?>">← Назад</a></p><h1><?=$group?'Журнал преподавателя':'Мои результаты'?></h1><a href="?group=<?=$group?>&amp;csv=1">Скачать CSV для Excel</a><p>Баллы учитываются один раз за каждое задание в рамках занятия. Время — интервал между первым и последним ответом, не полная продолжительность экскурсии.</p><div style="overflow:auto"><table><thead><tr><th>Учащийся</th><th>Экскурсия</th><th>Занятие</th><th>Попытки</th><th>Верных заданий</th><th>Баллы</th><th>Интервал ответов</th></tr></thead><tbody><?php foreach($rows as $r):?><tr><td><?=authEscape($r['display_name'])?></td><td><?=authEscape($r['title'])?></td><td><?=date('d.m.Y H:i',(int)($r['first_at']/1000))?></td><td><?=(int)$r['attempts']?></td><td><?=(int)$r['correct']?></td><td><?=(int)$r['points']?></td><td><?=round(($r['last_at']-$r['first_at'])/1000)?> с</td></tr><?php endforeach;?></tbody></table></div><?php if(!$rows):?><p>Пока нет результатов.</p><?php endif;?></main></body></html>
