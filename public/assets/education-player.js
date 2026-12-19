export function createEducationPlayer({THREE,scene,camera,renderer,root,getMode}){
 const tour=Number(root.dataset.tour),group=Number(root.dataset.classroom);
 if(!tour||root.dataset.embedToken||root.dataset.startPicker==='1')return {refresh(){},update(){}};
 const endpoint='/api/education.php?tour='+tour+'&group='+group;
 let data=null,items=[],marks=[],active=null,loadedScene=-1,revision=0,busy=false;
 const button=document.createElement('button');button.textContent='Учебные задания';button.hidden=true;document.querySelector('#controls')?.append(button);
 const panel=document.createElement('dialog');panel.style.cssText='width:min(90vw,560px);max-height:80vh;overflow:auto;background:#102433;color:white;border:1px solid #4594a8;border-radius:12px;padding:16px;z-index:10002';document.body.append(panel);
 const banner=document.createElement('div');banner.hidden=true;banner.style.cssText='position:fixed;top:90px;left:50%;transform:translateX(-50%);z-index:10002;background:#102433ee;color:white;padding:12px;border-radius:8px;max-width:85vw;text-align:center';document.body.append(banner);
 const make=(tag,text)=>{const el=document.createElement(tag);el.textContent=text;return el};
 const btn=(text,fn)=>{const el=make('button',text);el.type='button';el.onclick=fn;return el};
 const direction=()=>{const v=new THREE.Vector3();(renderer.xr.isPresenting?renderer.xr.getCamera(camera):camera).getWorldDirection(v);return {yaw:Math.atan2(v.z,v.x)*180/Math.PI,pitch:Math.asin(Math.max(-1,Math.min(1,v.y)))*180/Math.PI}};
 function clear(){for(const m of marks){scene.remove(m);m.material.map.dispose();m.material.dispose()}marks=[]}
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
 function showList(){panel.replaceChildren(make('h2','Учебные задания'),btn('Закрыть',()=>panel.close()));for(const item of items){panel.append(btn((item.kind==='label'?'ⓘ ':item.kind==='find'?'◎ ':'? ')+item.prompt,()=>open(item)))}if(!panel.open)panel.showModal()}
 async function answer(item,body){
  if(busy)return;busy=true;
  try{if(!data?.student)throw Error('Для сохранения результатов войдите как учащийся.');
   const r=await fetch(endpoint+'&action=answer',{method:'POST',headers:{'Content-Type':'application/json','X-CSRF-Token':data.csrf},body:JSON.stringify({item:item.id,lesson:data.lesson,...body})});const result=await r.json();if(!r.ok)throw Error(result.error||'Ошибка');
   active=null;banner.hidden=true;labels();panel.replaceChildren(make('h2',result.correct?'Верно!':'Неверно'),make('p','Баллы за попытку: '+result.points),btn('К заданиям',showList),btn('Закрыть',()=>panel.close()));if(!panel.open)panel.showModal();
  }catch(e){banner.hidden=true;active=null;labels();panel.replaceChildren(make('p',e.message),btn('Закрыть',()=>panel.close()));if(!panel.open)panel.showModal()}finally{busy=false}
 }
 function open(item){panel.replaceChildren(make('h2',item.prompt));if(item.description)panel.append(make('p',item.description));
  if(item.kind==='find'){active=item;labels();panel.close();banner.replaceChildren(make('p',item.prompt),make('p','Направьте центр экрана на объект.'),btn('Ответить',()=>answer(item,direction())),btn('Отмена',()=>{active=null;banner.hidden=true;labels()}));banner.hidden=false;return}
  if(item.kind==='quiz')item.options.forEach((option,i)=>panel.append(btn(option,()=>answer(item,{answer:i}))));
  panel.append(btn('Назад',showList));if(!panel.open)panel.showModal();
 }
 button.onclick=showList;
 async function refresh(){const current=Number(root.dataset.scene),seq=++revision;active=null;banner.hidden=true;if(panel.open)panel.close();clear();button.hidden=true;items=[];loadedScene=current;
  try{const r=await fetch(endpoint,{cache:'no-store'});if(!r.ok)return;const next=await r.json();if(seq!==revision)return;data=next;items=data.items.filter(x=>x.scene_id===current||x.scene_id===0&&(!group&&current===Number(JSON.parse(document.querySelector('#tour-data')?.textContent||'{}').scenes?.at(-1)?.id)));button.hidden=!items.length;labels()}catch{}
 }
 refresh();
 return {refresh,update(){if(Number(root.dataset.scene)!==loadedScene)refresh();}};
}
