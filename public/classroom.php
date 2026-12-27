<?php
require_once __DIR__.'/../src/classroom-voice.php';require_once __DIR__.'/../src/tour-categories.php';
$u=authRequire(['teacher','admin','student']);header('Cache-Control: private, no-store');
$db=db();tourCategoryEnsureSchema($db);lessonSchema($db);voiceSchema($db);$id=(int)($_GET['group']??0);$teacher=$u['role']!=='student';
if(!$id){
    $groups=$teacher?groupQuery($db,'SELECT * FROM teaching_groups WHERE owner_id=? OR ?=1 ORDER BY name',[$u['id'],(int)($u['role']==='admin')])->fetchAll():groupQuery($db,'SELECT g.* FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name',[$u['id']])->fetchAll();
}else{
    try{$g=lessonAccess($db,$u,$id);}catch(RuntimeException $e){http_response_code(403);exit('Группа недоступна.');}
    $tours=$teacher?$db->query('SELECT t.id,t.title,c.title AS category_title,c.sort_order AS category_order FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) ORDER BY COALESCE(c.sort_order,999999),c.title,t.title')->fetchAll():[];
}
$pickerCounts=[];$pickerStates=[];
if(!$id){foreach($groups as $group){$gid=(int)$group['id'];$pickerCounts[$gid]=(int)groupQuery($db,'SELECT COUNT(*) FROM teaching_members m JOIN users u ON u.id=m.student_id WHERE m.group_id=? AND u.role=\'student\'',[$gid])->fetchColumn();$pickerStates[$gid]=lessonRead($db,$gid,lessonNow());}}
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
#panel .duration-bulk{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:5px;align-items:center;margin:6px 0;padding:7px;background:#153847;border:1px solid #315b6b;border-radius:7px}
#panel .duration-bulk label{font-size:11px;color:#c5e6ed;min-width:0}
#panel .duration-bulk input{display:block;width:100%;min-width:0;margin-top:3px}
#panel .duration-bulk button{white-space:nowrap}
#panel #scene-list{gap:3px;margin:5px 0}
#panel #scene-list label{grid-template-columns:minmax(0,1fr) 58px;gap:4px}
#panel #scene-list button{min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
#panel #scene-list input{width:100%;min-width:0}
#preview[hidden]{display:none}#voice-record[aria-pressed=true],#voice-hold[aria-pressed=true]{background:#8c303b!important;border-color:#ff9b9b!important}#voice-status{font-size:11px;color:#a9dce7;max-width:180px;overflow-wrap:anywhere}#voice-hold{touch-action:none}
@media(max-width:760px){#teacher-toolbar{gap:3px;padding:3px}#teacher-toolbar .toolset{gap:2px;padding-right:3px}#teacher-toolbar button,#teacher-toolbar .tool-check{padding:4px;min-height:32px}#teacher-toolbar #scene-position{max-width:100px}#teacher-toolbar input[type=range]{width:48px}}
/* Standalone group picker uses the same compact visual language as groups.php. */
body.picker-page{background:#091923;color:#e7f5fa;color-scheme:dark;min-height:100dvh}
.picker-page>header{display:none}
.picker{max-width:1200px;margin:auto;padding:22px 24px 48px}
.picker-nav{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:22px}
.picker a{text-decoration:none}.picker-nav a:hover{text-decoration:underline}
.picker-brand{letter-spacing:.16em;font-weight:850;font-size:14px;color:#8deaf4}
.picker-heading{display:flex;align-items:center;justify-content:space-between;gap:14px;flex-wrap:wrap;margin-bottom:20px}
.picker-heading h1{font-size:26px;line-height:1.25;margin:0}
.picker-heading p{font-size:14px;color:#9bb6c3;margin:6px 0 0}
.picker-actions{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
.picker-actions a,.picker-search{border:1px solid #284653;background:#102733;border-radius:7px;padding:8px 12px;color:#e7f5fa;font:14px system-ui}
.picker-search{width:220px;max-width:100%}
.picker-actions a:hover{border-color:#8deaf4}
.picker-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,280px),1fr));gap:12px}
.picker-card{min-width:0;display:flex;flex-direction:column;gap:12px;border:1px solid #284653;border-radius:10px;background:#102733;padding:15px;color:#e7f5fa;transition:border-color .15s,background .15s}
.picker-card:hover,.picker-card:focus-visible{border-color:#78c9d5;background:#163744;outline:none}
.picker-card[hidden],.picker-empty[hidden]{display:none}
.picker-card-top{display:flex;align-items:center;gap:11px}
.picker-icon{display:grid;place-items:center;flex-shrink:0;width:40px;height:40px;border-radius:8px;background:#1b4251;color:#8deaf4}
.picker-card h2{font-size:17px;margin:0;overflow-wrap:anywhere}
.picker-card small{font-size:12px;color:#9bb6c3}
.picker-card-bottom{display:flex;align-items:center;justify-content:space-between;gap:8px;border-top:1px solid #284653;padding-top:11px;font-size:12px}
.picker-status{color:#9bb6c3;display:flex;gap:6px;align-items:center}
.picker-status:before{content:'';width:7px;height:7px;border-radius:50%;background:#7894a0;flex-shrink:0}
.picker-status.running{color:#8de6bb}.picker-status.running:before{background:#64d49b}
.picker-status.paused{color:#e9cb91}.picker-status.paused:before{background:#e9cb91}
.picker-open{font-weight:600;color:#8deaf4}
.picker-empty{padding:20px;border:1px solid #284653;border-radius:10px;background:#102733;color:#9bb6c3}
@media(max-width:640px){.picker{padding:15px 12px 32px}.picker-heading h1{font-size:23px}.picker-actions{width:100%}.picker-search{flex:1;min-width:120px;width:auto}.picker-grid{grid-template-columns:1fr}}
</style></head><body class="<?=$id?'':'picker-page'?>" id="<?=$teacher?'teacher-page':'student-page'?>"><header><a href="/account.php">← Кабинет</a><h1><?=authEscape($id?$g['name']:'Учебные экскурсии')?></h1><span id="status"></span></header>
<?php if(!$id):?>
<main class="picker"><nav class="picker-nav"><a href="/account.php">← Личный кабинет</a><a class="picker-brand" href="/">MINIVR</a></nav>
<div class="picker-heading"><div><h1>Учебные экскурсии</h1><p><?=$teacher?'Выберите группу для управления занятием':'Выберите свою группу, чтобы присоединиться к занятию'?> · Групп: <?=count($groups)?></p></div>
<div class="picker-actions"><?php if($groups):?><input id="picker-search" class="picker-search" type="search" placeholder="Найти группу…" aria-label="Поиск группы"><?php endif;?><?php if($teacher):?><a href="/groups.php">Учебные группы</a><?php endif;?></div></div>
<?php if(!$groups):?><div class="picker-empty"><?=$teacher?'Нет учебных групп. Создайте группу на странице «Учебные группы».':'Вы пока не добавлены в учебную группу. Обратитесь к преподавателю.'?></div><?php else:?>
<div class="picker-grid"><?php foreach($groups as $group):$gid=(int)$group['id'];$lesson=$pickerStates[$gid];$status=$lesson['status']??'none';$labels=['none'=>'Не назначена','ready'=>'Ожидает запуска','running'=>'Экскурсия идёт','paused'=>'На паузе','finished'=>'Завершена'];?>
<a class="picker-card" href="/classroom.php?group=<?=$gid?>" data-name="<?=authEscape($group['name'])?>">
<div class="picker-card-top"><span class="picker-icon" aria-hidden="true"><svg width="23" height="23" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"><circle cx="9" cy="7" r="3"/><path d="M3 20v-3a6 6 0 0 1 12 0v3M16 4a3 3 0 0 1 0 6m2 3a5 5 0 0 1 3 5v2"/></svg></span><div><h2><?=authEscape($group['name'])?></h2><small>Учащихся: <?=$pickerCounts[$gid]?></small></div></div>
<div class="picker-card-bottom"><span class="picker-status <?=authEscape($status)?>"><?=authEscape($labels[$status]??'Не назначена')?></span><span class="picker-open"><?=$teacher?'Управлять':'Войти'?> →</span></div></a>
<?php endforeach;?></div><div id="picker-empty" class="picker-empty" hidden>Группы не найдены.</div>
<script>(()=>{const search=document.getElementById('picker-search'),cards=[...document.querySelectorAll('.picker-card')],empty=document.getElementById('picker-empty');search.addEventListener('input',()=>{const q=search.value.trim().toLocaleLowerCase('ru');let count=0;for(const card of cards){card.hidden=!card.dataset.name.toLocaleLowerCase('ru').includes(q);if(!card.hidden)count++;}empty.hidden=count!==0;});})();</script><?php endif;?></main>
<?php else:?><div id="workspace">
<?php if($teacher):?>
<div id="teacher-toolbar" role="toolbar" aria-label="Управление экскурсией">
<div class="toolset">
<button id="panel-toggle" aria-expanded="false" aria-controls="panel" title="Экскурсия и панорамы">☰ Маршрут</button>
<button data-command="start" title="Начать или продолжить">▶</button><button data-command="pause" title="Пауза">Ⅱ</button><button data-command="stop" title="Остановить">■</button><button id="quiz-start" title="Запустить итоговый тест" disabled>Запустить тест</button>
</div><div class="toolset scene-nav"><button id="prev" title="Предыдущая панорама">‹</button><span id="scene-position" title="Текущая панорама">—</span><button id="next" title="Следующая панорама">›</button><span id="clock"></span></div>
<div class="toolset"><label class="tool-check" title="Включить аудиогид"><input type="checkbox" id="audio">♫ Аудио</label><button id="edu-pointer" aria-pressed="false" title="Указка по центру взгляда">✦ Указка</button><a href="/education-results.php?group=<?=$id?>" target="_blank" rel="noopener">Журнал</a><button id="edu-monitor" title="Направления камер учащихся">◎ Ученики</button><button id="send-view" title="Направить взгляд группы">◎ Взгляд</button><label class="tool-check" title="Непрерывно синхронизировать взгляд"><input type="checkbox" id="follow">Связь</label><button id="release" title="Свободный взгляд">Свободно</button></div>
<div class="toolset"><button id="ink-mode" aria-pressed="false" title="Рисование на сфере">✎ Кисть</button><input id="ink-color" type="color" value="#ff4040" aria-label="Цвет кисти" title="Цвет кисти"><input id="ink-width" type="range" min="0.1" max="3" step="0.1" value="0.5" aria-label="Толщина кисти" title="Толщина кисти"><button id="ink-undo" title="Отменить последний штрих">↶</button><button id="ink-clear" title="Очистить рисунок">⌫</button></div>
<div class="toolset"><button id="voice-record" title="Нажмите для записи, затем для отправки">🎙 Голос</button><button id="voice-hold" title="Удерживайте для записи, отпустите для отправки">Говорить</button><span id="voice-status" aria-live="polite"></span></div><div class="toolset options"><label class="tool-check" title="Скрыть интерфейс учащихся"><input type="checkbox" id="hide">Без меню</label><label class="tool-check" title="Запросить Cardboard учащимся"><input type="checkbox" id="cardboard">Cardboard</label><button id="local-vr" title="VR преподавателя">VR</button></div>
</div>
<aside id="panel" hidden><div class="panel-heading"><strong>Маршрут экскурсии</strong><button id="panel-close" aria-label="Закрыть маршрут">×</button></div><label class="tour-picker">Экскурсия<select id="tour"><option value="">Выберите направление и экскурсию</option><?php $currentCategory=null;foreach($tours as $t):$categoryName=$t['category_title']?:'Без направления';if($categoryName!==$currentCategory):if($currentCategory!==null):?></optgroup><?php endif;?><optgroup label="<?=authEscape($categoryName)?>"><?php $currentCategory=$categoryName;endif;?><option value="<?=(int)$t['id']?>"><?=authEscape($t['title'])?></option><?php endforeach;if($currentCategory!==null):?></optgroup><?php endif;?></select></label><button id="assign">Назначить группе</button><div class="panel-heading"><strong>Панорамы</strong><small>сек. · 0 = вручную</small></div><div class="duration-bulk"><label for="all-duration">Одинаковое время для всех, сек.<input id="all-duration" type="number" min="0" max="3600" step="1" placeholder="0–3600"></label><button id="apply-all-duration" type="button" title="Сразу установить одинаковую длительность всем панорамам экскурсии">Установить всем</button></div><div id="scene-list"></div><button id="durations">Сохранить индивидуальные длительности</button></aside>
<?php endif;?>
<section id="screen"><?php if($teacher):?><dialog id="edu-gaze-dialog" style="background:#102433;color:white;border:1px solid #45859b;width:min(90vw,700px)"><button id="edu-gaze-close">Закрыть</button><h3>Направления камер учеников</h3><canvas id="edu-gaze-map" width="600" height="300" style="width:100%;background:#071923"></canvas><div id="edu-gaze-list"></div></dialog><?php else:?><div style="position:absolute;top:3px;left:5px;z-index:5;font-size:11px;background:#102433;color:white">Во время занятия преподавателю передаётся направление камеры.</div><?php endif;?><?php if(!$teacher):?><button id="voice-unlock" hidden style="position:absolute;z-index:4;bottom:12px;left:12px">Включить голос преподавателя</button><?php endif;?><div id="notice">Ожидание экскурсии…</div><iframe id="preview" title="Панорама экскурсии" allow="fullscreen; xr-spatial-tracking; gyroscope; accelerometer; autoplay" hidden></iframe></section></div>
<script type="application/json" id="classroom-config"><?=json_encode(['group'=>$id,'teacher'=>$teacher,'csrf'=>$csrf],JSON_HEX_TAG|JSON_HEX_AMP|JSON_HEX_APOS|JSON_HEX_QUOT)?></script><script type="module" src="/assets/classroom.js?v=<?=filemtime(__DIR__.'/assets/classroom.js')?>"></script><?php endif;?></body></html>