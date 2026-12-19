<?php
require_once __DIR__.'/../src/education.php';
$group=(int)($_GET['group']??0);$u=$group?authRequire(['student']):authCurrent();$db=db();$tour=(int)($_GET['tour']??0);
try{eduTourAccess($db,$tour);if($group){lessonAccess($db,$u,$group);$s=lessonRead($db,$group,lessonNow());if(!$s||(int)$s['tour']!==$tour||$s['status']!=='finished')throw new RuntimeException('Итоговый тест доступен после завершения занятия.');}}catch(RuntimeException $e){http_response_code(403);exit(authEscape($e->getMessage()));}
header('Cache-Control: private, no-store');
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><link rel="stylesheet" href="/assets/admin.css"><title>Итоговый тест</title></head><body><main><h1>Итоговый тест</h1><p><a href="<?=$group?'/classroom.php?group='.$group:'/tour.php?id='.$tour?>">← Назад</a><?php if($group&&$u&&$u['role']==='student'):?> · <a href="/education-results.php">Мои результаты</a><?php elseif(!$group):?> · <span>Можно пройти без входа. Результат показывается на экране и не записывается в журнал.</span><?php endif;?></p><section id="quiz" aria-live="polite">Загрузка…</section></main>
<script type="module">
const endpoint='/api/education.php?tour=<?=$tour?>&group=<?=$group?>',box=document.getElementById('quiz');
let data,items,index=0,score=0,busy=false;
function el(tag,text){const e=document.createElement(tag);e.textContent=text;return e}
function show(){box.replaceChildren();if(index>=items.length){box.append(el('h2',items.length?'Тест завершён':'Нет итоговых вопросов'),el('p','Баллы за этот проход: '+score));return}const q=items[index];box.append(el('p','Вопрос '+(index+1)+' из '+items.length),el('h2',q.prompt));if(q.description)box.append(el('p',q.description));q.options.forEach((option,i)=>{const b=el('button',option);b.style.cssText='display:block;margin:10px 0';b.onclick=()=>answer(q,i);box.append(b)})}
async function answer(q,i){if(busy)return;busy=true;try{const r=await fetch(endpoint+'&action=answer',{method:'POST',headers:{'Content-Type':'application/json','X-CSRF-Token':data.csrf},body:JSON.stringify({item:q.id,answer:i,lesson:data.lesson})});const d=await r.json();if(!r.ok)throw Error(d.error);score+=d.points;index++;box.replaceChildren(el('h2',d.correct?'Верно':'Неверно'));const next=el('button','Продолжить');next.onclick=show;box.append(next)}catch(e){box.append(el('p',e.message))}finally{busy=false}}
try{const r=await fetch(endpoint,{cache:'no-store'});data=await r.json();if(!r.ok)throw Error(data.error);items=data.items.filter(x=>x.scene_id===0&&x.kind==='quiz');show()}catch(e){box.textContent=e.message}
</script></body></html>
