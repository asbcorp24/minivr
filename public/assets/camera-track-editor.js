(()=>{let popup=null,active=null;
document.querySelectorAll('[data-camera-editor]').forEach(root=>{
 const input=root.querySelector('[name=camera_keyframes]'), count=root.querySelector('[data-camera-count]');
 const update=()=>{try{count.textContent=' · '+JSON.parse(input.value).length+' кадров'}catch{count.textContent=''}};
 update();
 root.querySelector('[data-camera-open]').onclick=()=>{
  const form=root.closest('form'),audio=form.querySelector('[name=scene_audio]')?.value;
  if(!audio){alert('Сначала загрузите основной аудиогид.');return}
  const url=new URL('/viewer.php',location.origin);url.searchParams.set('id',root.dataset.panorama);url.searchParams.set('start_picker','1');url.searchParams.set('camera_editor','1');
  popup=window.open(url,'minivr-camera-track','width=1200,height=820');
  if(!popup){alert('Разрешите всплывающие окна.');return}
  active={input,update,audio,start:['yaw','pitch','fov'].map(k=>form.querySelector('[name=start_'+k+']')?.value)};
 };
});
window.addEventListener('message',e=>{
 if(e.origin!==location.origin||e.source!==popup||!active)return;
 if(e.data?.type==='minivr:camera-ready'){
  let frames=[];try{frames=JSON.parse(active.input.value)}catch{}
  popup.postMessage({type:'minivr:camera-init',audio:active.audio,frames,start:active.start},location.origin);
 }else if(e.data?.type==='minivr:camera-save'&&Array.isArray(e.data.frames)&&e.data.frames.length<=500){
  active.input.value=JSON.stringify(e.data.frames);active.update();active=null;popup=null;
 }
});
})();
