import {createEducationStereo} from '/assets/education-stereo.js?v=2';
export function createEducationPlayer({THREE,scene,camera,renderer,root,getMode,onTasksDone=()=>{}}){
 const tour=Number(root.dataset.tour),group=Number(root.dataset.classroom);
 if(!tour||root.dataset.embedToken||root.dataset.startPicker==='1')return {refresh(){},update(){return false;},openVR(){},sceneEnded(){return false;},get blocksAutoAdvance(){return false;}};
 const endpoint='/api/education.php?tour='+tour+'&group='+group;
 const taskAudio=new Audio();taskAudio.preload='none';
 function stopTaskAudio(){taskAudio.pause();taskAudio.currentTime=0;}
 function playTaskAudio(item){stopTaskAudio();if(!item?.audio)return;taskAudio.src=item.audio;taskAudio.play().catch(()=>{});}
 const stereo=createEducationStereo({THREE,scene,camera,renderer});
 let finalMode=false,finalDone=false,finalIndex=0,finalScore=0,finalItems=[],vrMode=false,feedbackUntil=0,feedbackNext=null;
 let data=null,items=[],marks=[],active=null,loadedScene=-1,revision=0,busy=false,loading=false;
 let sceneEndedFlag=false,promptShown=false,sceneCompleted=false,queue=[],queueIndex=0;
 let findStart=0,findSince=0,findDirection=null;
 const button=document.createElement('button');button.textContent='Учебные задания';button.hidden=true;document.querySelector('#controls')?.append(button);
 const panel=document.createElement('dialog');panel.style.cssText='width:min(90vw,560px);max-height:80vh;overflow:auto;background:#102433;color:white;border:1px solid #4594a8;border-radius:12px;padding:16px;z-index:10002';document.body.append(panel);
 const banner=document.createElement('div');banner.hidden=true;banner.style.cssText='position:fixed;top:90px;left:50%;transform:translateX(-50%);z-index:10002;background:#102433ee;color:white;padding:12px;border-radius:8px;max-width:85vw;text-align:center';document.body.append(banner);
 const make=(tag,text)=>{const el=document.createElement(tag);el.textContent=text;return el;};
 const btn=(text,fn)=>{const el=make('button',text);el.type='button';el.onclick=fn;return el;};
 const direction=()=>{const v=new THREE.Vector3();(renderer.xr.isPresenting?renderer.xr.getCamera(camera):camera).getWorldDirection(v);return {yaw:Math.atan2(v.z,v.x)*180/Math.PI,pitch:Math.asin(Math.max(-1,Math.min(1,v.y)))*180/Math.PI};};
 function clear(){for(const m of marks){scene.remove(m);m.material.map.dispose();m.material.dispose();}marks=[];}
 function labels(){
  clear();if(active?.kind==='find')return;
  for(const item of items.filter(x=>x.kind==='label')){
   const cv=document.createElement('canvas');cv.width=1024;cv.height=160;const ctx=cv.getContext('2d');
   ctx.fillStyle='#102433e8';ctx.fillRect(4,4,1016,152);ctx.strokeStyle='#70e7ef';ctx.lineWidth=5;ctx.strokeRect(4,4,1016,152);
   ctx.fillStyle='#fff';ctx.font='bold 52px sans-serif';ctx.textAlign='center';ctx.textBaseline='middle';ctx.fillText(item.prompt,512,80,980);
   const m=new THREE.Sprite(new THREE.SpriteMaterial({map:new THREE.CanvasTexture(cv),transparent:true,depthTest:false,depthWrite:false}));const y=item.yaw*Math.PI/180,p=item.pitch*Math.PI/180;
   m.position.set(105*Math.cos(p)*Math.cos(y),105*Math.sin(p),105*Math.cos(p)*Math.sin(y));m.scale.set(32,5,1);m.layers.enableAll();m.renderOrder=125;scene.add(m);marks.push(m);
  }
 }
 function hasTasks(){return items.some(x=>x.kind!=='label');}
 function completeSceneTasks(){
  if(sceneCompleted)return;sceneCompleted=true;sceneEndedFlag=false;promptShown=false;active=null;findStart=0;feedbackNext=null;stopTaskAudio();stereo.hide();vrMode=false;button.hidden=true;if(panel.open)panel.close();banner.hidden=true;onTasksDone();
 }
 function showVRStartPrompt(){
  if(!sceneEndedFlag||promptShown||sceneCompleted||!hasTasks())return;
  promptShown=true;vrMode=true;active=null;labels();
  stereo.show('Учебные задания',[
   {text:'▶',action:startQueue,color:'#12566a'},
   {text:'⏭',action:skipAll,color:'#354451'}
  ],undefined,true,true);
 }
 function sceneEnded(){
  if(sceneCompleted)return false;
  sceneEndedFlag=true;
  if(loading)return true;
  if(!hasTasks())return false;
  button.hidden=false;
  if(getMode()!=='desktop')showVRStartPrompt();
  else if(!promptShown){promptShown=true;showList();}
  return true;
 }
 function showList(){
  if(getMode()!=='desktop'){showVRStartPrompt();return;}
  stopTaskAudio();panel.replaceChildren(make('h2','Учебные задания'),btn('Закрыть и продолжить',completeSceneTasks));
  for(const item of items){if(item.kind!=='label')panel.append(btn((item.kind==='find'?'◎ ':'? ')+item.prompt,()=>open(item)));}
  if(!panel.open)panel.showModal();
 }
 panel.addEventListener('cancel',e=>{if(sceneEndedFlag){e.preventDefault();completeSceneTasks();}});
 async function answer(item,body){
  if(busy)return;stopTaskAudio();busy=true;if(vrMode)stereo.show('Проверка ответа…',[],undefined,false);
  try{
   if(!data?.student&&group)throw Error('Для сохранения результатов занятия войдите как учащийся.');
   const r=await fetch(endpoint+'&action=answer',{method:'POST',headers:{'Content-Type':'application/json','X-CSRF-Token':data.csrf},body:JSON.stringify({item:item.id,lesson:data.lesson,...body})});
   const result=await r.json();if(!r.ok)throw Error(result.error||'Ошибка');
   active=null;banner.hidden=true;labels();
   if(vrMode){
    if(finalMode){finalScore+=result.points;finalIndex++;stereo.show((result.correct?'Верно!':'Неверно')+' · '+result.points+' балл.',[],result.correct?'#17613e':'#792b35',false);feedbackUntil=performance.now()+1300;feedbackNext=showFinal;return;}
    queueIndex++;
    stereo.show((result.correct?'Верно!':'Неверно')+' · '+result.points+' балл.',[],result.correct?'#17613e':'#792b35',false);
    feedbackUntil=performance.now()+1300;feedbackNext=showQueueTask;return;
   }
   panel.replaceChildren(make('h2',result.correct?'Верно!':'Неверно'),make('p','Баллы за попытку: '+result.points),btn('К заданиям',showList),btn('Закрыть и продолжить',completeSceneTasks));if(!panel.open)panel.showModal();
  }catch(e){
   banner.hidden=true;active=null;labels();
   if(vrMode){stereo.show(e.message,[{text:'↻',action:()=>finalMode?showFinal():openVR(item)},{text:'⏭',action:finalMode?showFinal:skipCurrent}],'#792b35',true,true);return;}
   panel.replaceChildren(make('p',e.message),btn('Повторить',()=>open(item)),btn('Закрыть и продолжить',completeSceneTasks));if(!panel.open)panel.showModal();
  }finally{busy=false;}
 }
 function open(item){
  if(getMode()!=='desktop'){openVR(item);return;}
  playTaskAudio(item);panel.replaceChildren(make('h2',item.prompt));if(item.description)panel.append(make('p',item.description));
  if(item.kind==='find'){active=item;labels();panel.close();banner.replaceChildren(make('p',item.prompt),make('p','Направьте центр экрана на объект.'),...(item.audio?[btn('🔊 Повторить озвучку',()=>playTaskAudio(item))]:[]),btn('Ответить',()=>answer(item,direction())),btn('Пропустить',skipCurrent));banner.hidden=false;return;}
  if(item.kind==='quiz'){item.options.forEach((option,i)=>panel.append(btn(option,()=>answer(item,{answer:i}))));if(item.audio)panel.append(btn('🔊 Повторить озвучку',()=>playTaskAudio(item)));}
  panel.append(btn('Пропустить',skipCurrent),btn('Назад',showList));if(!panel.open)panel.showModal();
 }
 function startQueue(){
  stopTaskAudio();queue=items.filter(i=>i.kind!=='label');queueIndex=0;finalMode=false;active=null;findStart=0;showQueueTask();
 }
 function showQueueTask(){
  if(queueIndex>=queue.length){
   active=null;findStart=0;stereo.show('Задания завершены',[], '#17613e',false);
   feedbackUntil=performance.now()+1100;feedbackNext=completeSceneTasks;return;
  }
  openVR(queue[queueIndex]);
 }
 function skipCurrent(){
  if(busy)return;stopTaskAudio();active=null;findStart=0;findDirection=null;banner.hidden=true;
  if(finalMode){finalIndex++;showFinal();return;}
  if(getMode()==='desktop'){showList();return;}
  queueIndex++;showQueueTask();
 }
 function skipAll(){if(busy)return;queueIndex=queue.length;completeSceneTasks();}
 function openVR(item){
  vrMode=true;playTaskAudio(item);
  if(item.kind==='find'){
   active=item;labels();
   const actions=[{text:'▶',action:()=>{findStart=performance.now()+800;findDirection=null;stereo.show(item.prompt,[{text:'⏭',action:skipCurrent,color:'#354451'}],undefined,true,true);},color:'#12566a'}];
   if(item.audio)actions.push({text:'↻',action:()=>playTaskAudio(item)});
   actions.push({text:'⏭',action:skipCurrent,color:'#354451'});
   stereo.show(item.prompt,actions);return;
  }
  const actions=item.options.map((text,i)=>({text,action:()=>answer(item,{answer:i})}));
  if(item.audio)actions.push({text:'↻ Аудио',action:()=>playTaskAudio(item)});
  actions.push({text:'⏭ Пропустить',action:skipCurrent,color:'#354451'});
  stereo.show(item.prompt,actions);
 }
 function showFinal(){
  vrMode=true;
  if(finalIndex>=finalItems.length){stereo.show('Тест завершён · '+finalScore+' балл.',[{text:'Готово',action:()=>{stereo.hide();vrMode=false;if(!group)finalMode=false;}}]);return;}
  const item=finalItems[finalIndex];playTaskAudio(item);const actions=item.options.map((text,i)=>({text,action:()=>answer(item,{answer:i})}));if(item.audio)actions.push({text:'↻ Аудио',action:()=>playTaskAudio(item)});stereo.show('Вопрос '+(finalIndex+1)+' / '+finalItems.length+' · '+item.prompt,actions);
 }
 let finalLesson='';
 async function startFinal(lesson){
  if(finalLesson===lesson)return;finalLesson=lesson;finalMode=true;finalIndex=0;finalScore=0;active=null;findStart=0;clear();
  try{const r=await fetch(endpoint,{cache:'no-store'});const next=await r.json();if(!r.ok)throw Error(next.error);if(finalLesson!==lesson)return;data=next;finalItems=data.items.filter(x=>x.scene_id===0&&x.kind==='quiz');if(finalItems.length)showFinal();else{finalDone=true;stereo.hide();}}
  catch(e){stereo.show(e.message,[{text:'Закрыть',action:()=>stereo.hide()}]);}
 }
 window.addEventListener('message',e=>{if(!group||e.origin!==location.origin||e.source!==parent||!e.data?.classroom)return;if(e.data.type==='education-finished'&&getMode()!=='desktop')startFinal(e.data.lesson);else if(e.data.type==='education-running'&&finalMode){finalMode=false;finalLesson='';finalDone=false;stereo.hide();vrMode=false;refresh();}});
 button.onclick=showList;
 async function refresh(){
  stopTaskAudio();const current=Number(root.dataset.scene),seq=++revision;
  active=null;findStart=0;findDirection=null;feedbackNext=null;stereo.hide();vrMode=false;banner.hidden=true;if(panel.open)panel.close();clear();
  button.hidden=true;items=[];loadedScene=current;loading=true;sceneEndedFlag=false;promptShown=false;sceneCompleted=false;queue=[];queueIndex=0;
  try{
   const r=await fetch(endpoint,{cache:'no-store'});if(!r.ok)throw new Error('Не удалось загрузить задания');const next=await r.json();if(seq!==revision)return;data=next;items=data.items.filter(x=>x.scene_id===current);labels();
  }catch{}finally{if(seq===revision)loading=false;}
  if(seq!==revision)return;
  if(sceneEndedFlag){
   if(hasTasks()){
    button.hidden=false;
    if(getMode()!=='desktop')showVRStartPrompt();
    else if(!promptShown){promptShown=true;showList();}
   }else onTasksDone();
  }
 }
 refresh();
 return {
  refresh,
  openVR:showList,
  sceneEnded,
  get blocksAutoAdvance(){return sceneEndedFlag&&(loading||hasTasks())&&!sceneCompleted;},
  update(){
   const now=performance.now(),mode=getMode();
   if(Number(root.dataset.scene)!==loadedScene&&!finalMode)refresh();
   if(mode==='desktop'){if(stereo.active)stereo.hide();vrMode=false;return false;}
   if(sceneEndedFlag&&hasTasks()&&!promptShown&&!sceneCompleted)showVRStartPrompt();
   if(feedbackNext&&now>=feedbackUntil){const f=feedbackNext;feedbackNext=null;f();}
   if(findStart&&active&&now>=findStart&&!stereo.focused){
    const d=direction();
    if(!findDirection||Math.abs(((d.yaw-findDirection.yaw+540)%360)-180)+Math.abs(d.pitch-findDirection.pitch)>3){findDirection=d;findSince=now;}
    else if(now-findSince>=2000){findStart=0;findDirection=null;answer(active,d);}
   }
   return stereo.update(now);
  }
 };
}
