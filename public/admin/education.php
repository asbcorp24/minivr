<?php
require_once __DIR__.'/../../src/education.php';
authRequire(['admin']);$db=db();eduSchema($db);$tour=(int)($_GET['tour']??0);$error='';
if($_SERVER['REQUEST_METHOD']==='POST'){
 authCheckCsrf();
 try{
  $tour=(int)($_POST['tour']??0);$scene=(int)($_POST['scene']??0);$kind=(string)($_POST['kind']??'');
  if(!groupQuery($db,'SELECT 1 FROM tours WHERE id=?',[$tour])->fetchColumn())throw new InvalidArgumentException('Выберите экскурсию.');
  if(isset($_POST['delete']))groupQuery($db,'DELETE FROM edu_items WHERE id=? AND tour_id=?',[(int)$_POST['delete'],$tour]);
  else{
   if(!in_array($kind,['label','find','quiz'],true))throw new InvalidArgumentException('Неверный тип.');
   if($scene&&!groupQuery($db,'SELECT 1 FROM tour_scenes WHERE id=? AND tour_id=?',[$scene,$tour])->fetchColumn())throw new InvalidArgumentException('Неверная сцена.');
   if(!$scene&&$kind!=='quiz')throw new InvalidArgumentException('Выберите сцену.');
   $in=$_POST;$in['options']=array_values(array_filter(array_map('trim',explode("\n",(string)($_POST['options']??''))),static fn($x)=>$x!==''));
   $in['answer']=(int)($_POST['answer']??1)-1;$body=json_encode(eduBody($in,$kind),JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE);
   groupQuery($db,'INSERT INTO edu_items(tour_id,scene_id,kind,body) VALUES(?,?,?,?)',[$tour,$scene,$kind,$body]);
  }
  header('Location: /admin/education.php?tour='.$tour);exit;
 }catch(Throwable $e){$error=$e->getMessage();}
}
$tours=$db->query('SELECT id,title FROM tours ORDER BY title')->fetchAll();
$scenes=groupQuery($db,'SELECT s.id,s.panorama_id,p.image,COALESCE(s.title,p.title) title FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? ORDER BY s.sort_order,s.id',[$tour])->fetchAll();
$items=groupQuery($db,'SELECT * FROM edu_items WHERE tour_id=? ORDER BY id',[$tour])->fetchAll();
$report=groupQuery($db,'SELECT u.display_name,a.student_id,a.group_id,a.lesson,COUNT(*) attempts,SUM(a.correct) correct FROM edu_attempts a JOIN users u ON u.id=a.student_id WHERE a.tour_id=? GROUP BY u.display_name,a.student_id,a.group_id,a.lesson ORDER BY u.display_name',[$tour])->fetchAll();
if(isset($_GET['csv'])){
 header('Content-Type: text/csv; charset=utf-8');header('Content-Disposition: attachment; filename="education-results.csv"');
 $f=fopen('php://output','w');fwrite($f,"\xEF\xBB\xBF");fputcsv($f,['Ученик','Группа','Занятие','Попыток','Верных'], ';','"','\\');
 foreach($report as $r){$name=(string)$r['display_name'];if(preg_match('/^[=+@\-\t\r]/u',$name))$name="'".$name;fputcsv($f,[$name,$r['group_id'],$r['lesson'],$r['attempts'],$r['correct']],';','"','\\');}exit;
}
function eh($v){return htmlspecialchars((string)$v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><link rel="stylesheet" href="/assets/admin.css"><title>Обучение MiniVR</title></head><body><aside><a href="/admin/">← Админка</a></aside><main><h1>Образовательный модуль</h1>
<form method="get"><label>Экскурсия<select name="tour" onchange="this.form.submit()"><option value="0">Выберите</option><?php foreach($tours as $t):?><option value="<?=$t['id']?>" <?=$tour==(int)$t['id']?'selected':''?>><?=eh($t['title'])?></option><?php endforeach;?></select></label></form>
<?php if($error):?><p role="alert"><?=eh($error)?></p><?php endif;?>
<?php if($tour):?><form class="editor" id="edu-form" method="post"><input type="hidden" name="audio" id="edu-audio-url" value=""><input type="hidden" name="csrf" value="<?=eh(authCsrf())?>"><input type="hidden" name="tour" value="<?=$tour?>">
<h2>Новое задание</h2><label>Тип<select name="kind" id="edu-kind"><option value="label">Информационная метка</option><option value="find">Найти объект</option><option value="quiz">Тест</option></select></label>
<label>Сцена<select name="scene" id="edu-scene"><option value="0">Итоговый тест экскурсии</option><?php foreach($scenes as $s):?><option value="<?=$s['id']?>" data-panorama="<?=$s['panorama_id']?>" data-image="<?=eh($s['image'])?>"><?=eh($s['title'])?></option><?php endforeach;?></select></label>
<label>Название или вопрос<input name="prompt" required maxlength="500"></label><label>Описание<textarea name="description"></textarea></label><label>Баллы<input type="number" name="points" value="1" min="1" max="100"></label>
<label>Озвучка задания · MP3, OGG, WAV или M4A (до 20 МБ)<input type="file" id="edu-audio-file" accept="audio/mpeg,audio/ogg,audio/wav,audio/mp4,.mp3,.ogg,.wav,.m4a"></label><p id="edu-audio-status" aria-live="polite">Аудио необязательно. Запись будет проигрываться при открытии задания.</p>
<div id="edu-position"><button type="button" id="edu-pick">Выбрать направление в панораме</button><label>Yaw<input type="number" name="yaw" id="edu-yaw" value="0" min="-180" max="180" step=".01"></label><label>Pitch<input type="number" name="pitch" id="edu-pitch" value="0" min="-90" max="90" step=".01"></label><label>Радиус попадания, градусы<input type="number" name="radius" min="1" max="60" value="8"></label></div>
<div id="edu-polygon" hidden><p>Выделите правильную область точками на развёртке. Пустой контур — круговой радиус.</p><canvas id="edu-map" width="960" height="480" style="width:100%;height:auto;touch-action:none;cursor:crosshair;background:#071923"></canvas><input type="hidden" name="polygon" id="edu-points"><button type="button" id="edu-undo">Отменить точку</button> <button type="button" id="edu-clear">Очистить контур</button> <output id="edu-count"></output></div>
<div id="edu-quiz" hidden><label>Варианты, каждый с новой строки<textarea name="options" rows="5"></textarea></label><label>Номер верного ответа (с 1)<input type="number" name="answer" min="1" max="8" value="1"></label></div>
<button>Добавить</button></form>
<h2>Задания</h2><?php foreach($items as $item):$b=json_decode($item['body'],true);?><form method="post" style="margin:8px 0"><input type="hidden" name="csrf" value="<?=eh(authCsrf())?>"><input type="hidden" name="tour" value="<?=$tour?>"><?=eh($item['kind'])?> · <?=eh($b['prompt'])?> · сцена <?=$item['scene_id']?> <?php if(!empty($b['audio'])):?><audio controls preload="none" src="<?=eh($b['audio'])?>"></audio><?php endif;?> <button name="delete" value="<?=$item['id']?>" onclick="return confirm('Удалить задание?')">Удалить</button></form><?php endforeach;?>
<h2>Результаты</h2><a href="?tour=<?=$tour?>&amp;csv=1">Экспорт CSV для Excel</a><table><thead><tr><th>Ученик</th><th>Группа</th><th>Попытки</th><th>Верные</th></tr></thead><tbody><?php foreach($report as $r):?><tr><td><?=eh($r['display_name'])?></td><td><?=$r['group_id']?></td><td><?=$r['attempts']?></td><td><?=$r['correct']?></td></tr><?php endforeach;?></tbody></table>
<script>
const kind=document.getElementById('edu-kind'),scene=document.getElementById('edu-scene');let picker=null;
const eduForm=document.getElementById('edu-form'),audioFile=document.getElementById('edu-audio-file'),audioUrl=document.getElementById('edu-audio-url'),audioStatus=document.getElementById('edu-audio-status');
let audioUploading=false;
eduForm.addEventListener('submit',async e=>{
 if(!audioFile.files.length||eduForm.dataset.audioUploaded==='1')return;
 e.preventDefault();if(audioUploading)return;audioUploading=true;
 const submit=eduForm.querySelector('button[type="submit"],button:not([type])');if(submit)submit.disabled=true;
 audioStatus.textContent='Загружаю аудиозапись…';
 try{
  const data=new FormData();data.append('csrf',eduForm.querySelector('[name="csrf"]').value);data.append('audio',audioFile.files[0]);
  const response=await fetch('/admin/education-audio-upload.php',{method:'POST',body:data,credentials:'same-origin'});
  const result=await response.json();if(!response.ok||!result.ok)throw new Error(result.error||'Не удалось загрузить аудио.');
  audioUrl.value=result.url;eduForm.dataset.audioUploaded='1';audioStatus.textContent='Аудио загружено. Сохраняю задание…';eduForm.requestSubmit();
 }catch(error){audioStatus.textContent=error.message;audioUploading=false;if(submit)submit.disabled=false;}
});
audioFile.addEventListener('change',()=>{audioStatus.textContent=audioFile.files.length?'Выбрано: '+audioFile.files[0].name+' · загрузится вместе с заданием.':'Аудио не выбрано.';});

const map=document.getElementById('edu-map'),ctx=map.getContext('2d'),image=new Image();let points=[];
function redraw(){ctx.clearRect(0,0,map.width,map.height);if(image.complete&&image.naturalWidth)ctx.drawImage(image,0,0,map.width,map.height);
 const xy=p=>[(180-p[0])/360*map.width,(90-p[1])/180*map.height];
 const unwrap=[];for(const p of points){let x=xy(p)[0];if(unwrap.length)x=unwrap.at(-1)[0]+((x-unwrap.at(-1)[0]+map.width*1.5)%map.width)-map.width/2;unwrap.push([x,xy(p)[1]])}
 ctx.strokeStyle='#55ffff';ctx.fillStyle='#55ffff44';ctx.lineWidth=2;
 for(const shift of [-map.width,0,map.width]){if(!unwrap.length)continue;ctx.beginPath();unwrap.forEach((p,i)=>i?ctx.lineTo(p[0]+shift,p[1]):ctx.moveTo(p[0]+shift,p[1]));if(points.length>=3){ctx.closePath();ctx.fill()}ctx.stroke();}
 ctx.fillStyle='#fff';for(const p of points){const [x,y]=xy(p);ctx.beginPath();ctx.arc(x,y,4,0,Math.PI*2);ctx.fill()}
 document.getElementById('edu-points').value=points.length?JSON.stringify(points):'';document.getElementById('edu-count').textContent=points.length+' точек';
}
image.onload=redraw;
function update(){document.getElementById('edu-position').hidden=kind.value==='quiz';document.getElementById('edu-quiz').hidden=kind.value!=='quiz';document.getElementById('edu-polygon').hidden=kind.value!=='find'||!Number(scene.value)}
kind.onchange=update;scene.onchange=()=>{points=[];image.src=scene.selectedOptions[0].dataset.image||'';redraw();update()};
map.onclick=e=>{if(points.length>=80)return;const r=map.getBoundingClientRect();points.push([180-(e.clientX-r.left)/r.width*360,90-(e.clientY-r.top)/r.height*180]);redraw()};
document.getElementById('edu-undo').onclick=()=>{points.pop();redraw()};document.getElementById('edu-clear').onclick=()=>{points=[];redraw()};update();
document.getElementById('edu-pick').onclick=()=>{const id=scene.selectedOptions[0].dataset.panorama;if(!id)return alert('Выберите сцену');picker=window.open('/viewer.php?id='+encodeURIComponent(id)+'&start_picker=1','edu-picker','width=1000,height=700')};
window.addEventListener('message',e=>{if(e.origin!==location.origin||e.source!==picker||e.data?.type!=='minivr:start-view')return;document.getElementById('edu-yaw').value=Number(e.data.yaw).toFixed(2);document.getElementById('edu-pitch').value=Number(e.data.pitch).toFixed(2)});
</script><?php endif;?></main></body></html>
