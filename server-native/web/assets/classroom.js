import {createClassroomVoice} from '/assets/classroom-voice.js?v=site-parity-1';
'use strict';
const $=id=>document.getElementById(id);let csrf='',group=0,state=null,ws=null,pollTimer=0,groups=[],tours=[],tourDetails={},generation=0,busy=false,frameReady=false,voiceController=null,voiceCfg={group:0,csrf:'',teacher:true},loadedLesson='',loadedTour=0,sceneKey='',lastView=null,lastViewAt=0,follow=false,pointerOn=false,gazeBusy=false,inkQueue=Promise.resolve(),recorder=null,recordingMode='',voiceAudio=new Audio(),voiceSeen=new Set(),voiceQueue=[],voicePlaying=false;
const viewer=$('viewer'),route=$('route'),students=$('students'),gaze=$('gaze');
function error(e){$('error').textContent=e?.message||String(e)}
function opt(v,t){const o=document.createElement('option');o.value=v;o.textContent=t;return o}
async function api(path,body){const o={credentials:'same-origin',cache:'no-store'};if(body!==undefined){o.method='POST';o.headers={'Content-Type':'application/json','X-CSRF-Token':csrf};o.body=JSON.stringify(body)}const r=await fetch(path,o);let j;try{j=await r.json()}catch{throw Error('HTTP '+r.status+' — сервер вернул не JSON')}if(!r.ok)throw Error(j.error||('HTTP '+r.status));return j}
function cmd(action,data={}){if((!state&&action!=='assign')||busy)return;busy=true;const g=generation;const payload={action,...data};if(state?.lesson)payload.lesson=state.lesson;api('/api/group-lesson.php?group='+group,payload).then(paint).catch(error).finally(()=>{busy=false;if(g!==generation)return})}
function postFrame(type,data={}){if(frameReady&&viewer.contentWindow)viewer.contentWindow.postMessage({classroom:true,type,...data},location.origin)}
function loadScene(){if(!state?.scenes?.length)return;const s=state.scenes[state.index],key=state.lesson+':'+s.id;if(key!==sceneKey){sceneKey=key;frameReady=false;viewer.src='/viewer.php?id='+s.panorama_id+'&tour='+state.tour+'&scene='+s.id+'&classroom='+group}}
function renderRoute(){if(!state){$('scene-list').replaceChildren();return}const sig=state.lesson+':'+state.scenes.map(s=>s.duration).join(',');if($('scene-list').dataset.sig!==sig){$('scene-list').dataset.sig=sig;$('scene-list').replaceChildren();state.scenes.forEach((s,i)=>{const row=document.createElement('div'),b=document.createElement('button'),d=document.createElement('input');row.className='scene';b.textContent=(i+1)+'. '+s.title;b.dataset.scene=i;b.onclick=()=>cmd('scene',{index:i});d.type='number';d.min=0;d.max=3600;d.value=s.duration;d.dataset.duration=i;d.title='Длительность, секунд';row.append(b,d);$('scene-list').append(row)})}$('scene-list').querySelectorAll('[data-scene]').forEach(b=>b.classList.toggle('current',Number(b.dataset.scene)===state.index));$('scene-position').textContent=(state.index+1)+' / '+state.scenes.length+' · '+state.scenes[state.index].title;$('prev').disabled=state.index===0;$('next').disabled=state.index===state.scenes.length-1}
function renderMembers(list=[]){const online=list.filter(x=>x.online).length;$('online-count').textContent=online+'/'+list.length;$('student-summary').textContent='Подключено '+online+' из '+list.length;$('members').replaceChildren(...list.map(m=>{const tr=document.createElement('tr');for(const [i,v] of [m.display_name,m.online?'● В сети':'○ Не в сети',m.last_seen?new Date(m.last_seen).toLocaleTimeString():'—'].entries()){const td=document.createElement('td');td.textContent=v;if(i===1)td.className=m.online?'online':'offline';tr.append(td)}return tr}))}
function paint(data){if(data.state!==undefined)state=data.state;if(!state){$('results-open').disabled=true;$('status').textContent='Экскурсия не назначена';$('notice').hidden=false;$('notice').textContent='Выберите экскурсию в меню «Маршрут»';viewer.hidden=true;renderMembers(data.members||[]);return}viewer.hidden=false;$('notice').hidden=true;$('status').textContent=({ready:'Ожидает запуска',running:'Экскурсия идёт',paused:'Пауза',finished:'Завершена'}[state.status]||state.status);for(const k of ['audio','hide','cardboard'])$(k).checked=!!state[k];renderRoute();renderMembers(data.members||[]);loadScene();$('quiz-start').disabled=!(['running','paused','finished'].includes(state.status)&&state.has_final_quiz&&state.test_mode==='manual'&&!state.quiz_started);
$('results-open').disabled=!(state.status==='finished'&&state.has_final_quiz);$('quiz-start').textContent=state.quiz_started?'Тест запущен':state.status==='finished'?'Запустить тест':'Завершить и запустить тест';if(frameReady)syncFrame();renderVoice(data);voiceController?.update()}
function syncFrame(){if(!state||!frameReady)return;const s=state.scenes[state.index];if(sceneKey!==state.lesson+':'+s.id){sceneKey=state.lesson+':'+s.id;postFrame('scene',{scene:s.id,panorama:s.panorama_id,tour:state.tour})}postFrame('ink-state',{scene:s.id,strokes:state.ink?.[s.id]||[]});postFrame('edu-pointer',{pointer:state.pointer?.scene===s.id&&state.pointer.expires>Date.now()?state.pointer:null});postFrame('settings',{audio:state.audio&&state.status==='running',hide:state.hide,cardboard:state.cardboard,view:state.view,teacher:true});postFrame('ink-config',{enabled:$('ink-mode').getAttribute('aria-pressed')==='true',color:$('ink-color').value,width:Number($('ink-width').value)})}
async function loadResults(){
 if(!state||!group)return;
 const dialog=$('results-dialog'),body=$('results-rows');
 body.replaceChildren();$('results-summary').textContent='Загрузка результатов…';
 try{
  const d=await api('/api/education.php?action=report&tour='+state.tour+'&group='+group);
  const rows=d.rows||[];let complete=0,totalPoints=0;
  body.replaceChildren(...rows.map(r=>{
   const tr=document.createElement('tr'),done=Number(r.total)>0&&Number(r.answered)>=Number(r.total);
   if(done)complete++;totalPoints+=Number(r.points||0);
   const values=[r.display_name,(Number(r.answered)||0)+' / '+(Number(r.total)||0), (Number(r.correct)||0), (Number(r.points)||0)];
   for(const value of values){const td=document.createElement('td');td.textContent=String(value);td.style.cssText='padding:8px 5px;border-bottom:1px solid #31505d';tr.append(td)}
   return tr;
  }));
  $('results-summary').textContent='Учеников: '+rows.length+' · Завершили: '+complete+' · Сумма баллов: '+totalPoints;
  if(!rows.length){const tr=document.createElement('tr'),td=document.createElement('td');td.colSpan=4;td.textContent='В группе пока нет учащихся';tr.append(td);body.append(tr);}
  if(!dialog.open)dialog.showModal();
 }catch(e){$('results-summary').textContent='Не удалось загрузить: '+e.message;if(!dialog.open)dialog.showModal();}
}
function renderVoice(data){for(const v of data.voice||[]){if(voiceSeen.has(v.id))continue;voiceSeen.add(v.id);voiceQueue.push(v.id)}playVoice()}
async function playVoice(){if(voicePlaying||!voiceQueue.length)return;voicePlaying=true;const id=voiceQueue.shift();voiceAudio.src='/api/classroom-voice.php?group='+group+'&id='+id;try{await voiceAudio.play()}catch(e){$('voice-status').textContent='Нажмите на страницу для разрешения звука'}voiceAudio.onended=()=>{voicePlaying=false;playVoice()};voiceAudio.onerror=()=>{voicePlaying=false;playVoice()}}
async function poll(g){if(g!==generation||!group)return;try{if(!busy)paint(await api('/api/group-lesson.php?group='+group));$('status').dataset.connection='HTTP'}catch(e){error(e)}finally{if(g===generation)pollTimer=setTimeout(()=>poll(g),1000)}}
function connect(g){clearTimeout(pollTimer);if(ws){ws.close();ws=null}api('/api/server-info').then(info=>{if(g!==generation)return;if(!info.ws_port&&!info.ws_path){poll(g);return}const u=new URL(location.href);u.protocol=location.protocol==='https:'?'wss:':'ws:';if(info.ws_path){u.port='';u.pathname=info.ws_path}else{u.port=info.ws_port;u.pathname='/ws'}u.search='?group='+group;const sock=new WebSocket(u);ws=sock;sock.onopen=()=>{$('status').textContent='WebSocket · подключено'};sock.onmessage=e=>{if(g===generation&&!busy)try{paint(JSON.parse(e.data))}catch(err){error(err)}};sock.onclose=()=>{if(g===generation&&ws===sock){ws=null;poll(g)}};sock.onerror=()=>sock.close()}).catch(()=>poll(g))}
async function enter(j){csrf=j.csrf;voiceCfg.csrf=csrf;groups=j.groups||[];$('group-name').textContent=j.name;$('login').hidden=true;$('app').hidden=false;$('logout').hidden=false;$('tour').replaceChildren(opt('','Выберите экскурсию'));const c=await api('/api/mobile.php?action=catalog');tours=c.tours||[];for(const t of tours)$('tour').append(opt(t.id,t.title));if(!groups.length)throw Error('Для преподавателя не найдены группы');$('group-select').replaceChildren(...groups.map(g=>opt(g.id,g.name)));group=Number(groups[0].id);voiceCfg.group=group;$('group-select').value=String(group);if(!voiceController)voiceController=createClassroomVoice({cfg:voiceCfg,getState:()=>state,sendFrame:postFrame,report:t=>{$('voice-status').textContent=t}});else voiceController.reset();generation++;connect(generation)}
$('group-select').onchange=()=>{const next=Number($('group-select').value);if(!next||next===group)return;group=next;voiceCfg.group=group;voiceController?.reset();generation++;clearTimeout(pollTimer);if(ws){ws.close();ws=null}state=null;sceneKey='';frameReady=false;viewer.removeAttribute('src');$('scene-list').replaceChildren();$('members').replaceChildren();$('results-open').disabled=true;if($('results-dialog').open)$('results-dialog').close();$('notice').hidden=false;$('notice').textContent='Загрузка занятия группы…';voiceSeen.clear();voiceQueue=[];connect(generation)};
$('login-form').onsubmit=async e=>{e.preventDefault();try{const j=await api('/api/desktop-session.php?action=login',{username:$('username').value,password:$('password').value,role:'teacher'});$('password').value='';await enter(j)}catch(e){error(e)}};
$('logout').onclick=async()=>{try{await api('/api/desktop-session.php?action=logout',{});location.reload()}catch(e){error(e)}};
$('route-toggle').onclick=()=>{route.hidden=!route.hidden;students.hidden=true};$('route-close').onclick=()=>route.hidden=true;$('students-toggle').onclick=()=>{students.hidden=!students.hidden;route.hidden=true};$('students-close').onclick=()=>students.hidden=true;
$('assign').onclick=()=>{const t=Number($('tour').value);if(t)cmd('assign',{tour:t})};
document.querySelectorAll('[data-command]').forEach(b=>b.onclick=()=>cmd(b.dataset.command));
for(const k of ['audio','hide','cardboard'])$(k).onchange=()=>cmd(k,{value:$(k).checked});
$('prev').onclick=()=>cmd('scene',{index:state.index-1});$('next').onclick=()=>cmd('scene',{index:state.index+1});
$('save-durations').onclick=()=>cmd('durations',{durations:[...document.querySelectorAll('[data-duration]')].map(x=>Number(x.value))});
$('release').onclick=()=>{follow=false;$('follow').setAttribute('aria-pressed','false');cmd('release')};
$('follow').onclick=()=>{follow=!follow;$('follow').setAttribute('aria-pressed',String(follow));if(follow) $('status').textContent='Синхронизация взгляда включена'};
$('send-view').onclick=()=>{if(state&&frameReady)postFrame('get-view',{force:true});else error('Панорама ещё загружается — повторите отправку через секунду')};
$('quiz-start').onclick=()=>cmd('quiz-start');
$('results-open').onclick=loadResults;$('results-close').onclick=()=>{$('results-dialog').close()};
$('pointer').onclick=()=>{pointerOn=!pointerOn;$('pointer').setAttribute('aria-pressed',String(pointerOn));if(!pointerOn&&state)cmd('pointer',{scene:state.scenes[state.index].id,enabled:false});};
$('gaze-toggle').onclick=()=>{gaze.hidden=!gaze.hidden;students.hidden=true;route.hidden=true;if(!gaze.hidden)updateGaze()};$('gaze-close').onclick=()=>gaze.hidden=true;
async function updateGaze(){if(gaze.hidden||gazeBusy||!state)return;gazeBusy=true;try{const d=await api('/api/education.php?action=gaze&group='+group+'&tour='+state.tour);const cv=$('gaze-map'),ctx=cv.getContext('2d');ctx.clearRect(0,0,cv.width,cv.height);ctx.strokeStyle='#345364';for(let i=0;i<=6;i++){ctx.beginPath();ctx.moveTo(i*100,0);ctx.lineTo(i*100,300);ctx.stroke()}for(let i=0;i<=3;i++){ctx.beginPath();ctx.moveTo(0,i*100);ctx.lineTo(600,i*100);ctx.stroke()}$('gaze-list').replaceChildren();d.members.forEach((m,i)=>{const x=(Number(m.yaw)+180)/360*600,y=(90-Number(m.pitch))/180*300;ctx.fillStyle='hsl('+((i*67)%360)+' 85% 65%)';ctx.beginPath();ctx.arc(x,y,7,0,Math.PI*2);ctx.fill();ctx.fillText(String(i+1),x+9,y);const p=document.createElement('p');p.textContent=(i+1)+'. '+m.display_name+' · '+Math.round(m.yaw)+'° / '+Math.round(m.pitch)+'°';$('gaze-list').append(p)});if(!d.members.length)$('gaze-list').textContent='Нет актуальных направлений камер'}catch(e){$('gaze-list').textContent=e.message}finally{gazeBusy=false}}
$('ink-mode').onclick=()=>{$('ink-mode').setAttribute('aria-pressed',String($('ink-mode').getAttribute('aria-pressed')!=='true'));syncFrame()};
$('ink-color').oninput=$('ink-width').oninput=syncFrame;
$('ink-undo').onclick=()=>state&&cmd('ink-undo',{scene:state.scenes[state.index].id});
$('ink-clear').onclick=()=>state&&confirm('Очистить рисунок на текущей панораме?')&&cmd('ink-clear',{scene:state.scenes[state.index].id});
viewer.addEventListener('load',()=>{frameReady=true;sceneKey='';syncFrame()});
setInterval(()=>{if(state&&(pointerOn||follow))postFrame('get-view')},450);setInterval(updateGaze,1500);
window.addEventListener('message',e=>{if(e.origin!==location.origin||e.source!==viewer.contentWindow||!e.data?.classroom)return;const d=e.data;if(d.type==='ready'){frameReady=true;syncFrame()}if(d.type==='ink'&&state&&Number(d.scene)===state.scenes[state.index].id){const lesson=state.lesson,scene=d.scene;inkQueue=inkQueue.catch(()=>{}).then(async()=>{if(!state||state.lesson!==lesson||Number(state.scenes[state.index].id)!==Number(scene))return;const result=await api('/api/group-lesson.php?group='+group,{action:'ink',lesson,scene,stroke:d.stroke});paint(result);}).catch(error);}if(d.type==='view'&&state&&Number(d.scene)===state.scenes[state.index].id){lastView={yaw:d.yaw,pitch:d.pitch,fov:d.fov};if(d.force){cmd('view',{scene:d.scene,...lastView});return}if(pointerOn&&Date.now()-lastViewAt>650){lastViewAt=Date.now();cmd('pointer',{scene:d.scene,yaw:d.yaw,pitch:d.pitch,enabled:true})}else if(follow&&Date.now()-lastViewAt>400){lastViewAt=Date.now();cmd('view',{scene:d.scene,...lastView})}}});
voiceAudio.addEventListener('ended',()=>{voicePlaying=false;playVoice()});

let siteSyncPoll=0,siteSyncWasRunning=false,siteSyncDone=false;
async function refreshSiteSync(){
 clearTimeout(siteSyncPoll);
 try{
  const d=await api('/api/site-sync.php?action=status');
  $('site-sync-start').disabled=!!d.running;
  if(d.site)$('site-sync-url').value=d.site;
  $('site-sync-progress').hidden=!d.running;
  $('site-sync-log').textContent=d.log||'Ожидание запуска.';
  if(d.configured)$('site-sync-token').placeholder='Токен уже сохранён. Оставьте пустым, чтобы использовать его.';
  else $('site-sync-token').placeholder='Вставьте токен с сайта (при первом подключении)';
  if(d.running){
   siteSyncWasRunning=true;siteSyncDone=false;
   $('site-sync-state').textContent='Синхронизация выполняется. Не закрывайте локальный сервер.';
   siteSyncPoll=setTimeout(refreshSiteSync,1200);
  }else if(d.exit_code!==null&&d.exit_code!==undefined){
   $('site-sync-state').textContent=Number(d.exit_code)===0?'Синхронизация успешно завершена.':'Синхронизация завершилась с ошибкой. Подробности указаны в журнале.';
   if(Number(d.exit_code)===0&&!siteSyncDone&&siteSyncWasRunning){
    siteSyncDone=true;
    try{
     const old=String($('tour').value),c=await api('/api/mobile.php?action=catalog');tours=c.tours||[];
     $('tour').replaceChildren(opt('','Выберите экскурсию'),...tours.map(t=>opt(t.id,t.title)));
     if(tours.some(t=>String(t.id)===old))$('tour').value=old;
     $('site-sync-state').textContent='Синхронизация завершена. Список экскурсий обновлён.';
    }catch(e){$('site-sync-state').textContent='Данные обновлены, но список экскурсий не удалось перечитать: '+e.message;}
   }
   siteSyncWasRunning=false;
  }else{
   $('site-sync-state').textContent=d.configured?'Подключение настроено. Можно загружать обновления.':'Введите токен синхронизации для первого подключения.';
  }
 }catch(e){
  $('site-sync-state').textContent='Не удалось получить состояние синхронизации: '+e.message;
  $('site-sync-progress').hidden=true;
 }
}
$('site-sync-open').onclick=()=>{if(!$('site-sync-dialog').open)$('site-sync-dialog').showModal();refreshSiteSync()};
$('site-sync-close').onclick=()=>$('site-sync-dialog').close();
$('site-sync-start').onclick=async()=>{
 $('site-sync-start').disabled=true;$('site-sync-state').textContent='Подготовка синхронизации…';
 try{
  await api('/api/site-sync.php?action=start',{site:$('site-sync-url').value.trim(),token:$('site-sync-token').value.trim()});
  $('site-sync-token').value='';siteSyncWasRunning=true;siteSyncDone=false;refreshSiteSync();
 }catch(e){$('site-sync-state').textContent='Не удалось начать синхронизацию: '+e.message;$('site-sync-start').disabled=false;}
};

api('/api/desktop-session.php?action=session').then(j=>{if(j.role==='teacher')return enter(j)}).catch(()=>{});
