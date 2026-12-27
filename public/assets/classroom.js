import {createClassroomVoice} from '/assets/classroom-voice.js?v=1';
const cfg=JSON.parse(document.querySelector('#classroom-config').textContent);
const $=id=>document.getElementById(id);
const frame=$('preview'),notice=$('notice'),status=$('status');
let lastCommandError='',state=null,offset=0,loadedTour=null,loadedLesson=null,frameReady=false,sceneKey='',lastView=null,viewAt=0,queue=Promise.resolve(),polling=false,commandPending=0,signature='',commandGeneration=0;
const endpoint='/api/group-lesson.php?group='+cfg.group;
function message(type,data={}){if(frameReady)frame.contentWindow.postMessage({classroom:true,type,...data},location.origin);}
const voice=createClassroomVoice({cfg,getState:()=>state,sendFrame:message,report:text=>{lastCommandError=text;status.textContent=text;}});
function showNotice(text){notice.textContent=text;notice.hidden=false;}
async function request(body){
 const opts={cache:'no-store',credentials:'same-origin'};
 if(body){opts.method='POST';opts.headers={'Content-Type':'application/json','X-CSRF-Token':cfg.csrf};opts.body=JSON.stringify(body);}
 const response=await fetch(endpoint,opts);
 let data;try{data=await response.json();}catch{throw new Error('Сервер вернул HTTP '+response.status+' без JSON');}
 if(!response.ok)throw new Error((data.error||'Ошибка связи')+' (HTTP '+response.status+(data.ref?', код '+data.ref:'')+')');
 return data;
}
function command(action,data={}){
 if(!cfg.teacher)return;
 const body={action,lesson:state?.lesson,...data};
 commandPending++;commandGeneration++;
 queue=queue.catch(()=>{}).then(async()=>{try{lastCommandError='';apply(await request(body));if(action==='start'&&$('panel')){$('panel').hidden=true;$('panel-toggle').setAttribute('aria-expanded','false');}}catch(e){lastCommandError=e.message;status.textContent=e.message;}finally{commandPending--;}});
}
function apply(data){
 state=data.state;offset=data.now-Date.now();
 const labels={ready:'Ожидание запуска',running:'Экскурсия идёт',paused:'Пауза',finished:'Экскурсия завершена'};
 status.textContent=lastCommandError||(state?labels[state.status]:'Экскурсия не назначена');
 const finished=!!state&&!cfg.teacher&&state.status==='finished'&&frameReady&&loadedLesson===state.lesson;
 const quizReady=!!state&&state.status==='finished'&&state.has_final_quiz===true&&(state.test_mode!=='manual'||state.quiz_started===true);
 const visible=!!state&&(cfg.teacher||['running','paused'].includes(state.status)||finished);
 document.body.classList.toggle('hide-ui',!cfg.teacher&&visible&&state.hide);
 if(!visible){frame.hidden=true;frameReady=false;loadedTour=null;loadedLesson=null;sceneKey='';if(frame.hasAttribute('src'))frame.removeAttribute('src');showNotice(state?labels[state.status]:'Ожидание назначения экскурсии…');if(!cfg.teacher&&state?.status==='finished'){const a=document.createElement('a');a.href='/education-quiz.php?tour='+state.tour+'&group='+cfg.group;a.textContent='Пройти итоговый тест';a.style.display='block';notice.append(a);}}
 else {
  notice.hidden=true;frame.hidden=false;
  const scene=state.scenes[state.index];
  if(loadedTour!==state.tour||loadedLesson!==state.lesson){
   frameReady=false;loadedTour=state.tour;loadedLesson=state.lesson;sceneKey='';
   frame.src='/viewer.php?id='+scene.panorama_id+'&tour='+state.tour+'&scene='+scene.id+'&classroom='+cfg.group;
  }else if(finished&&quizReady){message('education-finished',{lesson:state.lesson,manual:state.test_mode==='manual'});notice.hidden=false;notice.style.pointerEvents='none';notice.textContent='Экскурсия завершена · итоговый тест';}else if(finished&&state.test_mode==='manual'&&state.has_final_quiz){notice.hidden=false;notice.style.pointerEvents='none';notice.textContent='Экскурсия завершена · ожидайте запуска теста преподавателем';}else if(finished){notice.hidden=false;notice.style.pointerEvents='none';notice.textContent=state.has_final_quiz===false?'Экскурсия завершена · тест не настроен':'Экскурсия завершена';}else{notice.style.pointerEvents='';message('education-running');syncFrame();}
 }
 if(cfg.teacher)renderControls();
 voice.update(data);
}
function inkConfig(){if(cfg.teacher)message('ink-config',{enabled:$('ink-mode').getAttribute('aria-pressed')==='true',color:$('ink-color').value,width:Number($('ink-width').value)});}
function syncFrame(){
 if(!state||!frameReady||frame.hidden)return;
 const scene=state.scenes[state.index];
 const key=state.lesson+':'+scene.id;
 if(sceneKey!==key){sceneKey=key;lastView=null;message('scene',{scene:scene.id,panorama:scene.panorama_id,tour:state.tour});}
 message('ink-state',{scene:scene.id,strokes:state.ink?.[scene.id]||[]});
 message('edu-pointer',{pointer:state.pointer?.expires>Date.now()+offset&&state.pointer.scene===scene.id?state.pointer:null});
 message('settings',{audio:state.audio&&state.status==='running',hide:!cfg.teacher&&state.hide,cardboard:!cfg.teacher&&state.cardboard,view:cfg.teacher?null:state.view,teacher:cfg.teacher});
 inkConfig();
}
function renderControls(){
 for(const id of ['audio','hide','cardboard'])$(id).checked=!!state?.[id];
 document.querySelectorAll('[data-command],#quiz-start,#prev,#next,#send-view,#release,#local-vr,#durations,#apply-all-duration,#all-duration,#follow,#ink-mode,#ink-color,#ink-width,#ink-undo,#ink-clear').forEach(el=>el.disabled=!state);
 if(!state){$('scene-position').textContent='—';$('scene-position').title='Панорама не выбрана';$('scene-list').replaceChildren();signature='';return;}
 $('scene-position').textContent=(state.index+1)+' / '+state.scenes.length+' · '+state.scenes[state.index].title;
 $('scene-position').title=state.scenes[state.index].title;
 document.querySelectorAll('[data-command]').forEach(b=>{b.setAttribute('aria-pressed',String((b.dataset.command==='start'&&state.status==='running')||(b.dataset.command==='pause'&&state.status==='paused')));});
 const quizButton=$('quiz-start');quizButton.disabled=!(['running','paused','finished'].includes(state.status)&&state.test_mode==='manual'&&state.has_final_quiz&&!state.quiz_started);quizButton.textContent=state.quiz_started?'Тест запущен':state.status==='finished'?'Запустить тест':'Завершить и запустить тест';
 $('prev').disabled=state.index===0;$('next').disabled=state.index>=state.scenes.length-1;
 const sig=JSON.stringify([state.lesson,state.scenes.map(s=>s.duration)]);
 if(signature!==sig){
  signature=sig;$('tour').value=String(state.tour);$('scene-list').replaceChildren();
  state.scenes.forEach((s,i)=>{
   const row=document.createElement('label'),button=document.createElement('button'),duration=document.createElement('input');
   button.textContent=(i+1)+'. '+s.title;button.title=s.title;button.dataset.index=i;button.onclick=()=>command('scene',{index:i});
   duration.type='number';duration.min='0';duration.max='3600';duration.step='1';duration.value=s.duration;duration.setAttribute('aria-label','Длительность '+s.title);
   row.append(button,duration);$('scene-list').append(row);
  });
 }
 $('scene-list').querySelectorAll('button').forEach(b=>b.classList.toggle('current',Number(b.dataset.index)===state.index));
}
window.addEventListener('message',e=>{
 if(e.origin!==location.origin||e.source!==frame.contentWindow||!e.data?.classroom)return;
 const d=e.data;
 if(d.type==='ready'){frameReady=true;sceneKey='';syncFrame();voice.frameReady();}
 if(d.type==='ink'&&cfg.teacher&&state&&Number(d.scene)===state.scenes[state.index].id){command('ink',{scene:d.scene,stroke:d.stroke});return;}
 if(d.type==='view'&&!cfg.teacher&&state&&['running','paused'].includes(state.status)&&Number(d.scene)===state.scenes[state.index].id){
  if(!gazeBusy){gazeBusy=true;fetch('/api/education.php?action=gaze&group='+cfg.group,{method:'POST',headers:{'Content-Type':'application/json','X-CSRF-Token':cfg.csrf},body:JSON.stringify({lesson:state.lesson,scene:d.scene,yaw:d.yaw,pitch:d.pitch})}).catch(()=>{}).finally(()=>gazeBusy=false);}return;
 }
 if(d.type==='view'&&cfg.teacher&&state&&Number(d.scene)===state.scenes[state.index].id){
  const view={scene:d.scene,yaw:d.yaw,pitch:d.pitch,fov:d.fov};
  if(d.force){command('view',view);return;}
  if($('edu-pointer').getAttribute('aria-pressed')==='true'&&!commandPending&&Date.now()-pointerAt>650){pointerAt=Date.now();command('pointer',{scene:view.scene,yaw:view.yaw,pitch:view.pitch,enabled:true});return;}
  if(!$('follow').checked||commandPending)return;
  const delta=lastView?Math.abs(((view.yaw-lastView.yaw+540)%360)-180)+Math.abs(view.pitch-lastView.pitch)+Math.abs(view.fov-lastView.fov):Infinity;
  if(delta>0.8&&Date.now()-viewAt>400){viewAt=Date.now();lastView=view;command('view',view);}
 }
});
frame.addEventListener('load',()=>{frameReady=true;sceneKey='';syncFrame();voice.frameReady();message('hello');});
let gazeBusy=false,pointerAt=0;
if(!cfg.teacher)setInterval(()=>{if(state&&['running','paused'].includes(state.status))message('get-view');},1500);
if(cfg.teacher){
 const pointer=$('edu-pointer'),monitor=$('edu-gaze-dialog');
 pointer.onclick=()=>{const on=pointer.getAttribute('aria-pressed')!=='true';pointer.setAttribute('aria-pressed',String(on));if(!on&&state)command('pointer',{scene:state.scenes[state.index].id,enabled:false});};
 $('edu-monitor').onclick=()=>{monitor.showModal();updateGaze();};
 $('edu-gaze-close').onclick=()=>monitor.close();
 let monitoring=false;
 async function updateGaze(){
  if(!monitor.open||monitoring)return;monitoring=true;
  try{const r=await fetch('/api/education.php?action=gaze&group='+cfg.group,{cache:'no-store'});if(!r.ok)throw Error('Нет данных');const d=await r.json();const cv=$('edu-gaze-map'),ctx=cv.getContext('2d');ctx.clearRect(0,0,cv.width,cv.height);ctx.strokeStyle='#345364';for(let i=0;i<=6;i++){ctx.beginPath();ctx.moveTo(i*100,0);ctx.lineTo(i*100,300);ctx.stroke()}for(let i=0;i<=3;i++){ctx.beginPath();ctx.moveTo(0,i*100);ctx.lineTo(600,i*100);ctx.stroke()}const list=$('edu-gaze-list');list.replaceChildren();d.members.forEach((m,i)=>{const x=(Number(m.yaw)+180)/360*600,y=(90-Number(m.pitch))/180*300;ctx.fillStyle='hsl('+((i*67)%360)+' 85% 65%)';ctx.beginPath();ctx.arc(x,y,8,0,Math.PI*2);ctx.fill();ctx.font='12px sans-serif';ctx.fillText(String(i+1),x+10,y);const p=document.createElement('div');p.textContent=(i+1)+'. '+m.display_name+' · '+Math.round(m.yaw)+'° / '+Math.round(m.pitch)+'°';list.append(p)});if(!d.members.length)list.textContent='Нет актуальных направлений камер';}catch(e){$('edu-gaze-list').textContent=e.message;}finally{monitoring=false;}
 }
 setInterval(updateGaze,1500);
 const panel=$('panel'),toggle=$('panel-toggle'),toolbar=$('teacher-toolbar');
 function setPanel(open){panel.hidden=!open;toggle.setAttribute('aria-expanded',String(open));}
 toggle.onclick=()=>setPanel(panel.hidden);
 $('panel-close').onclick=()=>{setPanel(false);toggle.focus();};
 document.addEventListener('keydown',e=>{if(e.key==='Escape'&&!panel.hidden){setPanel(false);toggle.focus();}});
 const measure=()=>$('workspace').style.setProperty('--toolbar-height',toolbar.offsetHeight+'px');
 if(typeof ResizeObserver==='function')new ResizeObserver(measure).observe(toolbar);
 else window.addEventListener('resize',measure);
 measure();setPanel(true);
 $('ink-mode').onclick=()=>{const b=$('ink-mode'),on=b.getAttribute('aria-pressed')!=='true';b.setAttribute('aria-pressed',String(on));b.textContent='✎ Кисть';b.title=on?'Кисть включена — нажмите для поворота':'Рисование на сфере';inkConfig();};
 $('ink-color').oninput=inkConfig;$('ink-width').oninput=inkConfig;
 $('ink-undo').onclick=()=>state&&command('ink-undo',{scene:state.scenes[state.index].id});
 $('ink-clear').onclick=()=>state&&command('ink-clear',{scene:state.scenes[state.index].id});
 $('assign').onclick=()=>{if($('tour').value)command('assign',{tour:Number($('tour').value)});};
 document.querySelectorAll('[data-command]').forEach(b=>b.onclick=()=>command(b.dataset.command));
 $('quiz-start').onclick=()=>command('quiz-start');
 $('prev').onclick=()=>command('scene',{index:state.index-1});$('next').onclick=()=>command('scene',{index:state.index+1});
 for(const id of ['audio','hide','cardboard'])$(id).onchange=()=>command(id,{value:$(id).checked});
 $('durations').onclick=()=>command('durations',{durations:[...$('scene-list').querySelectorAll('input')].map(i=>Number(i.value))});
 $('apply-all-duration').onclick=()=>{
  if(!state)return;
  const raw=$('all-duration').value.trim();
  if(raw===''){status.textContent='Укажите общее время в секундах.';return;}
  const seconds=Number(raw);
  if(!Number.isInteger(seconds)||seconds<0||seconds>3600){
   status.textContent='Время должно быть целым числом от 0 до 3600 секунд.';
   return;
  }
  // One group-lesson command updates every scene duration atomically.
  // The server shares the updated state with all students on their next poll.
  command('durations',{durations:state.scenes.map(()=>seconds)});
 };
 $('send-view').onclick=()=>message('get-view',{force:true});
 $('follow').onchange=()=>{lastView=null;if(!$('follow').checked)command('release');else message('get-view',{force:true});};
 $('release').onclick=()=>{$('follow').checked=false;command('release');};
 $('local-vr').onclick=()=>message('request-vr');
 setInterval(()=>{if(state&&($('follow').checked||$('edu-pointer').getAttribute('aria-pressed')==='true'))message('get-view');},450);
 setInterval(()=>{const remaining=state?.status==='paused'?state.remaining:state?.deadline?Math.max(0,state.deadline-Date.now()-offset):0;$('clock').textContent=state?(state.status==='running'&&!state.deadline?'Вручную':remaining?Math.ceil(remaining/1000)+' с':''):'';
 },250);
}
async function poll(){
 if(polling||commandPending)return;polling=true;const generation=commandGeneration;
 try{const data=await request();if(!commandPending&&generation===commandGeneration)apply(data);}
 catch(e){status.textContent='Связь: '+e.message;if(!cfg.teacher){voice.reset();message('settings',{audio:false,hide:false,cardboard:false,view:null});frame.hidden=true;frameReady=false;loadedTour=null;loadedLesson=null;frame.removeAttribute('src');document.body.classList.remove('hide-ui');showNotice('Связь с преподавателем потеряна. Повторное подключение…');}}
 finally{polling=false;}
}
poll();setInterval(poll,750);
