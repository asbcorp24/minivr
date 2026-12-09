export function createClassroomVoice({cfg,getState,sendFrame,report}){
 const $=id=>document.getElementById(id);
 const endpoint='/api/classroom-voice.php?group='+encodeURIComponent(cfg.group);
 const active=s=>s&&['running','paused'].includes(s.status);
 let recorder=null,stream=null,starting=false,uploading=false,stopRequested=false,timer=null,started=0,lesson=null,parts=[];
 let generation=0,recordMode=null;
 function paint(){
  if(!cfg.teacher)return;
  const enabled=active(getState())&&!uploading;
  $('voice-record').disabled=!enabled||recordMode==='hold';
  $('voice-hold').disabled=!enabled||recordMode==='click';
  for(const id of ['voice-record','voice-hold'])$(id).setAttribute('aria-pressed',String(!!recorder||starting));
  $('voice-record').textContent=recorder&&recordMode==='click'?'■ Отправить':'🎙 Голос';
  if(recorder)$('voice-status').textContent='● '+Math.min(60,Math.floor((Date.now()-started)/1000))+' с';
 }
 function release(){clearInterval(timer);timer=null;stream?.getTracks().forEach(t=>t.stop());stream=null;recorder=null;starting=false;recordMode=null;}
 async function start(mode){
  if(!active(getState())||starting||recorder||uploading)return;
  if(!navigator.mediaDevices?.getUserMedia||!window.MediaRecorder){report('Запись микрофона недоступна в этом браузере.');return;}
  const current=++generation;starting=true;recordMode=mode;stopRequested=false;lesson=getState().lesson;parts=[];paint();
  try{
   const captured=await navigator.mediaDevices.getUserMedia({audio:{channelCount:1,echoCancellation:true,noiseSuppression:true,autoGainControl:true},video:false});
   if(current!==generation||!active(getState())||lesson!==getState().lesson){captured.getTracks().forEach(t=>t.stop());release();paint();return;}
   stream=captured;
   const mime=['audio/webm;codecs=opus','audio/ogg;codecs=opus','audio/mp4'].find(t=>MediaRecorder.isTypeSupported(t));
   recorder=new MediaRecorder(stream,{...(mime?{mimeType:mime}:{}),audioBitsPerSecond:32000});
   const rec=recorder,recordLesson=lesson;let failed=false;
   rec.ondataavailable=e=>{if(e.data.size)parts.push(e.data);};
   rec.onerror=()=>{failed=true;report('Ошибка записи микрофона.');stop();};
   rec.onstop=async()=>{
    const blob=new Blob(parts,{type:rec.mimeType});release();
    if(failed||current!==generation||!active(getState())||recordLesson!==getState().lesson||blob.size<12){paint();return;}
    uploading=true;paint();$('voice-status').textContent='Отправка…';
    try{
     if(blob.size>1048576)throw Error('Запись превышает 1 МБ.');
     const response=await fetch(endpoint+'&lesson='+encodeURIComponent(recordLesson),{method:'POST',credentials:'same-origin',headers:{'Content-Type':blob.type||'application/octet-stream','X-CSRF-Token':cfg.csrf},body:blob});
     const data=await response.json().catch(()=>({}));if(!response.ok)throw Error(data.error||'HTTP '+response.status);
     $('voice-status').textContent='Отправлено';
    }catch(e){report('Голос: '+e.message);$('voice-status').textContent='Ошибка отправки';}
    finally{uploading=false;paint();}
   };
   rec.start(250);starting=false;started=Date.now();timer=setInterval(()=>{paint();if(Date.now()-started>=60000)stop();},200);paint();if(stopRequested)stop();
  }catch(e){release();paint();report('Микрофон: '+e.message);}
 }
 function stop(){if(starting){stopRequested=true;return;}if(recorder&&recorder.state!=='inactive')recorder.stop();}
 function cancel(){generation++;stopRequested=true;if(recorder&&recorder.state!=='inactive')recorder.stop();else if(!starting)release();}
 if(cfg.teacher){
  $('voice-record').onclick=()=>{if(recorder||starting)stop();else start('click');};
  const hold=$('voice-hold');hold.addEventListener('pointerdown',e=>{if(e.button!==0||hold.disabled)return;e.preventDefault();hold.setPointerCapture(e.pointerId);start('hold');});
  for(const type of ['pointerup','pointercancel','lostpointercapture'])hold.addEventListener(type,()=>{if(recordMode==='hold')stop();});
  hold.addEventListener('keydown',e=>{if((e.code==='Space'||e.code==='Enter')&&!e.repeat){e.preventDefault();start('hold');}});
  hold.addEventListener('keyup',e=>{if(e.code==='Space'||e.code==='Enter'){e.preventDefault();if(recordMode==='hold')stop();}});
  window.addEventListener('blur',()=>{if(recordMode==='hold')stop();});
  window.addEventListener('pagehide',cancel);paint();
  return {update(){if((starting||recorder)&&(!active(getState())||lesson!==getState().lesson))cancel();paint();},reset:cancel,frameReady(){}};
 }
 const audio=new Audio();audio.preload='auto';let key=null,seen=new Set(),pending=[],playing=null,blocked=false,playGeneration=0,voiceActive=false;
 const unlock=$('voice-unlock');
 function duck(on){voiceActive=on;sendFrame('voice-active',{active:on});}
 function reset(preserveSeen=false){playGeneration++;audio.pause();audio.removeAttribute('src');audio.load();pending=[];playing=null;if(!preserveSeen)seen.clear();blocked=false;unlock.hidden=true;duck(false);if(!preserveSeen)key=null;}
 function finish(){playing=null;blocked=false;unlock.hidden=true;duck(false);pump();}
 audio.addEventListener('ended',finish);audio.addEventListener('error',()=>{if(playing)finish();});
 async function play(){
  const g=playGeneration;
  try{await audio.play();if(g!==playGeneration)return;blocked=false;unlock.hidden=true;duck(true);}
  catch(e){if(g!==playGeneration)return;if(e.name==='NotAllowedError'){blocked=true;unlock.hidden=false;duck(false);}else finish();}
 }
 function pump(){if(playing||!pending.length)return;playing=pending.shift();audio.src=endpoint+'&id='+encodeURIComponent(playing.id);play();}
 unlock.onclick=()=>{if(blocked&&playing)play();};
 window.addEventListener('pagehide',reset);
 return {update(data){
  const s=data.state;
  if(!active(s)){if(key!==null)reset();return;}
  if(key!==s.lesson){reset();key=s.lesson;}
  // Retain only the recent queue; no replay of old announcements on entry.
  const now=Number(data.now)||Date.now();
  for(const item of data.voice||[]){if(seen.has(item.id))continue;seen.add(item.id);if(now-Number(item.created)<=120000)pending.push(item);}
  if(seen.size>500){const retained=new Set((data.voice||[]).map(v=>v.id));seen=new Set([...seen].filter(id=>retained.has(id)));}
  pump();
 },reset(){reset(true);},frameReady(){sendFrame('voice-active',{active:voiceActive});}};
}
