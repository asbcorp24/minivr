<?php
require_once __DIR__.'/../src/group-lessons.php';
$u=authRequire(['teacher','admin','student']);header('Cache-Control: private, no-store');
$db=db();lessonSchema($db);$id=(int)($_GET['group']??0);$teacher=$u['role']!=='student';
if(!$id){
    $groups=$teacher?groupQuery($db,'SELECT * FROM teaching_groups WHERE owner_id=? OR ?=1 ORDER BY name',[$u['id'],(int)($u['role']==='admin')])->fetchAll():groupQuery($db,'SELECT g.* FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name',[$u['id']])->fetchAll();
}else{
    try{$g=lessonAccess($db,$u,$id);}catch(RuntimeException $e){http_response_code(403);exit('Группа недоступна.');}
    $tours=$teacher?$db->query('SELECT id,title FROM tours WHERE published=1 ORDER BY title')->fetchAll():[];
}
$csrf=authCsrf();session_write_close();
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Учебная экскурсия MiniVR</title><style>
*{box-sizing:border-box}body{margin:0;background:#071923;color:#ecfaff;font:15px system-ui}a{color:#8df3ff}button,select,input{background:#153847;color:white;border:1px solid #45859b;border-radius:7px;padding:9px;font:inherit}button{cursor:pointer}button:disabled{opacity:.5}header{display:flex;flex-wrap:wrap;gap:8px;align-items:center;padding:10px;background:#102b39}header h1{font-size:18px;margin:0;flex:1}main{padding:14px}#workspace{display:grid;grid-template-columns:minmax(270px,340px) 1fr;height:calc(100dvh - 58px);gap:8px;padding:8px}#panel{overflow:auto;padding:8px;background:#102b39;border-radius:8px}#screen{position:relative;min-height:0;background:#02090e;display:grid;place-items:center}iframe{border:0;width:100%;height:100%;position:absolute;inset:0}#status{color:#a9dce7}#scene-list{display:grid;gap:6px;margin:12px 0}#scene-list label{display:grid;grid-template-columns:1fr 90px;gap:5px;align-items:center}#scene-list button{text-align:left}#scene-list button.current{border-color:#8df3ff;background:#216073}.actions{display:flex;gap:6px;flex-wrap:wrap;margin:8px 0}.settings{display:grid;gap:8px}#student-page #workspace{display:block;padding:0;height:calc(100dvh - 48px)}#student-page #screen{height:100%}#student-page.hide-ui header{display:none}#student-page.hide-ui #workspace{height:100dvh}#notice{padding:12px;z-index:2;max-width:90%;background:#163948;border-radius:8px}#notice[hidden]{display:none}@media(max-width:760px){#workspace{display:flex;flex-direction:column;height:auto}#panel{max-height:48dvh}#screen{min-height:52dvh}#student-page #screen{min-height:0}}

/* Teacher-only compact workspace; student UI retains its existing layout. */
#teacher-page:has(#teacher-toolbar){height:100dvh;display:flex;flex-direction:column;overflow:hidden}
#teacher-page:has(#teacher-toolbar)>header{padding:5px 10px;gap:10px;min-height:32px;flex:0 0 auto;font-size:12px}
#teacher-page:has(#teacher-toolbar)>header h1{font-size:14px}
#teacher-page #status{max-width:65%;overflow-wrap:anywhere}
#teacher-page #workspace{position:relative;display:flex;flex-direction:column;flex:1;min-height:0;height:auto;padding:0;gap:0}
#teacher-toolbar{display:flex;flex-wrap:wrap;align-items:center;gap:4px;padding:4px 6px;background:#102b39;border-bottom:1px solid #285363;flex:0 0 auto;font-size:12px}
#teacher-toolbar .toolset{display:flex;align-items:center;gap:3px;padding-right:5px;border-right:1px solid #31505d;flex:0 0 auto}
#teacher-toolbar .toolset:last-child{border-right:0;padding-right:0}
#teacher-toolbar button,#teacher-toolbar .tool-check{min-height:30px;padding:4px 7px;font-size:12px;border-radius:5px;white-space:nowrap}
#teacher-toolbar .tool-check{display:inline-flex;align-items:center;gap:3px;background:#153847;border:1px solid #45859b;cursor:pointer}
#teacher-toolbar input[type=checkbox]{margin:0;accent-color:#76dce6}
#teacher-toolbar .tool-check:has(input:checked),#teacher-toolbar button[aria-pressed=true],#teacher-toolbar button[aria-expanded=true]{background:#246477;border-color:#91eff9;color:white}
#teacher-toolbar input[type=color]{width:29px;height:30px;padding:2px}
#teacher-toolbar input[type=range]{width:62px;padding:0;accent-color:#76dce6}
#teacher-toolbar #scene-position{max-width:170px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
#teacher-toolbar #clock{white-space:nowrap;font-variant-numeric:tabular-nums;color:#a6f2fc;min-width:36px}
#teacher-page #screen{flex:1;min-height:0;width:100%}
#teacher-page #panel{position:absolute;z-index:5;top:var(--toolbar-height,44px);bottom:0;left:0;width:min(300px,90vw);max-height:none;overflow:auto;padding:10px;background:#102b39f7;border-right:1px solid #45859b;border-radius:0;box-shadow:8px 0 24px #0006;font-size:13px}
#teacher-page #panel[hidden]{display:none}
#panel .panel-heading{display:flex;align-items:center;justify-content:space-between;gap:6px;margin:7px 0}
#panel .tour-picker{display:grid;gap:4px}
#panel select{width:100%;min-width:0}
#panel button,#panel select,#panel input{font-size:12px;padding:6px}
#panel #assign,#panel #durations{width:100%;margin:6px 0}
#panel #scene-list{gap:3px;margin:5px 0}
#panel #scene-list label{grid-template-columns:minmax(0,1fr) 58px;gap:4px}
#panel #scene-list button{min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
#panel #scene-list input{width:100%;min-width:0}
#preview[hidden]{display:none}
@media(max-width:760px){#teacher-toolbar{gap:3px;padding:3px}#teacher-toolbar .toolset{gap:2px;padding-right:3px}#teacher-toolbar button,#teacher-toolbar .tool-check{padding:4px;min-height:32px}#teacher-toolbar #scene-position{max-width:100px}#teacher-toolbar input[type=range]{width:48px}}
</style></head><body id="<?=$teacher?'teacher-page':'student-page'?>"><header><a href="/account.php">← Кабинет</a><h1><?=authEscape($id?$g['name']:'Учебные экскурсии')?></h1><span id="status"></span></header>
<?php if(!$id):?><main><h2>Выберите группу</h2><?php foreach($groups as $group):?><p><a href="/classroom.php?group=<?=(int)$group['id']?>"><?=authEscape($group['name'])?></a></p><?php endforeach;?><?php if(!$groups):?><p>Нет доступных групп.</p><?php endif;?></main>
<?php else:?><div id="workspace">
<?php if($teacher):?>
<div id="teacher-toolbar" role="toolbar" aria-label="Управление экскурсией">
<div class="toolset">
<button id="panel-toggle" aria-expanded="false" aria-controls="panel" title="Экскурсия и панорамы">☰ Маршрут</button>
<button data-command="start" title="Начать или продолжить">▶</button><button data-command="pause" title="Пауза">Ⅱ</button><button data-command="stop" title="Остановить">■</button>
</div><div class="toolset scene-nav"><button id="prev" title="Предыдущая панорама">‹</button><span id="scene-position" title="Текущая панорама">—</span><button id="next" title="Следующая панорама">›</button><span id="clock"></span></div>
<div class="toolset"><label class="tool-check" title="Включить аудиогид"><input type="checkbox" id="audio">♫ Аудио</label><button id="send-view" title="Направить взгляд группы">◎ Взгляд</button><label class="tool-check" title="Непрерывно синхронизировать взгляд"><input type="checkbox" id="follow">Связь</label><button id="release" title="Свободный взгляд">Свободно</button></div>
<div class="toolset"><button id="ink-mode" aria-pressed="false" title="Рисование на сфере">✎ Кисть</button><input id="ink-color" type="color" value="#ff4040" aria-label="Цвет кисти" title="Цвет кисти"><input id="ink-width" type="range" min="0.1" max="3" step="0.1" value="0.5" aria-label="Толщина кисти" title="Толщина кисти"><button id="ink-undo" title="Отменить последний штрих">↶</button><button id="ink-clear" title="Очистить рисунок">⌫</button></div>
<div class="toolset options"><label class="tool-check" title="Скрыть интерфейс учащихся"><input type="checkbox" id="hide">Без меню</label><label class="tool-check" title="Запросить Cardboard учащимся"><input type="checkbox" id="cardboard">Cardboard</label><button id="local-vr" title="VR преподавателя">VR</button></div>
</div>
<aside id="panel" hidden><div class="panel-heading"><strong>Маршрут экскурсии</strong><button id="panel-close" aria-label="Закрыть маршрут">×</button></div><label class="tour-picker">Экскурсия<select id="tour"><option value="">Выберите</option><?php foreach($tours as $t):?><option value="<?=(int)$t['id']?>"><?=authEscape($t['title'])?></option><?php endforeach;?></select></label><button id="assign">Назначить группе</button><div class="panel-heading"><strong>Панорамы</strong><small>сек. · 0 = вручную</small></div><div id="scene-list"></div><button id="durations">Сохранить длительности</button></aside>
<?php endif;?>
<section id="screen"><div id="notice">Ожидание экскурсии…</div><iframe id="preview" title="Панорама экскурсии" allow="fullscreen; xr-spatial-tracking; gyroscope; accelerometer; autoplay" hidden></iframe></section></div>
<script type="application/json" id="classroom-config"><?=json_encode(['group'=>$id,'teacher'=>$teacher,'csrf'=>$csrf],JSON_HEX_TAG|JSON_HEX_AMP|JSON_HEX_APOS|JSON_HEX_QUOT)?></script><script type="module" src="/assets/classroom.js?v=<?=filemtime(__DIR__.'/assets/classroom.js')?>"></script><?php endif;?></body></html>