const form=document.querySelector('#object360-form');
if(form){
 const cylindersRoot=document.querySelector('#cylinders'),template=document.querySelector('#cylinder-template');
 const button=document.querySelector('#object360-create'),status=document.querySelector('#object360-status'),bar=document.querySelector('#object360-progress');
 const angles=count=>count===8?[0,45,90,135,180,225,270,315]:[0,90,180,270];
 const labels={0:'0°',45:'45°',90:'90°',135:'135°',180:'180°',225:'225°',270:'270°',315:'315°'};

 const edits=new WeakMap();
 let segmenterPromise;
 const blobOf=canvas=>new Promise((resolve,reject)=>canvas.toBlob(b=>b?resolve(b):reject(new Error('Ошибка PNG')),'image/png'));
 async function removeBackground(file){
  const {pipeline,RawImage,env}=await (await import('./local-ai-runtime.js?v=1')).loadLocalAI();
  env.allowLocalModels=true;
  if(!segmenterPromise)segmenterPromise=pipeline('background-removal','background-removal/ben2',{device:'webgpu',dtype:'fp16'}).catch(()=>pipeline('background-removal','background-removal/ben2',{device:'wasm',dtype:'fp16'})).catch(e=>{segmenterPromise=null;throw e;});
  const url=URL.createObjectURL(file);
  try{const model=await segmenterPromise;const result=await model(await RawImage.fromURL(url));const image=Array.isArray(result)?result[0]:result;return await blobOf(image.toCanvas());}finally{URL.revokeObjectURL(url);}
 }
 async function editPhoto(input,automatic=false){
  const file=input.files[0];if(!file)throw new Error('Сначала выберите фото');
  const original=await createImageBitmap(file);
  const canvas=document.createElement('canvas'),source=document.createElement('canvas'),mask=document.createElement('canvas');
  const factor=Math.min(1,2048/Math.max(original.width,original.height));
  for(const el of [canvas,source,mask]){el.width=Math.round(original.width*factor);el.height=Math.round(original.height*factor);}
  const ctx=canvas.getContext('2d'),sc=source.getContext('2d'),mc=mask.getContext('2d',{willReadFrequently:true});
  sc.drawImage(original,0,0,canvas.width,canvas.height);original.close();
  mc.fillStyle='white';mc.fillRect(0,0,mask.width,mask.height);
  async function loadMask(blob){const bitmap=await createImageBitmap(blob);mc.clearRect(0,0,mask.width,mask.height);mc.drawImage(bitmap,0,0,mask.width,mask.height);bitmap.close();}
  if(edits.has(input))await loadMask(edits.get(input));
  function render(){ctx.clearRect(0,0,canvas.width,canvas.height);ctx.globalCompositeOperation='source-over';ctx.drawImage(source,0,0);ctx.globalCompositeOperation='destination-in';ctx.drawImage(mask,0,0);ctx.globalCompositeOperation='source-over';}
  if(automatic){await loadMask(await removeBackground(file));render();edits.set(input,await blobOf(canvas));return;}
  const dialog=document.createElement('dialog');dialog.style.cssText='width:min(1100px,95vw);max-height:94vh;background:#111d29;color:white;border:1px solid #456;padding:12px';
  dialog.innerHTML='<div style="display:flex;gap:8px;flex-wrap:wrap;align-items:center"><button type="button" data-act="ai">Удалить фон ИИ</button><button type="button" data-act="erase">Ластик</button><button type="button" data-act="restore">Восстановить</button><button type="button" data-act="wand">Волшебная палочка</button><label>Кисть <input type="range" data-size min="2" max="180" value="40"></label><label>Мягкость <input type="range" data-soft min="0" max="95" value="35"></label><label>Допуск <input type="range" data-tol min="0" max="150" value="35"></label><label>Масштаб <input type="range" data-zoom min="50" max="200" value="100"></label><button type="button" data-act="undo">Отмена</button><button type="button" data-act="redo">Повтор</button><button type="button" data-act="reset">Исходник</button><button type="button" data-act="save">Применить</button><button type="button" data-act="close">Закрыть</button></div><p data-status>Ластик: удаление фона</p><div data-area style="overflow:auto;max-height:68vh"></div>';
  document.body.append(dialog);dialog.querySelector('[data-area]').append(canvas);
  canvas.style.cssText='display:block;width:100%;height:auto;touch-action:none;background:conic-gradient(#aaa 25%,#eee 0 50%,#aaa 0 75%,#eee 0) 0 0/20px 20px';
  const msg=dialog.querySelector('[data-status]'),undo=[],redo=[];let mode='erase',last=null,busy=false;
  const snapshot=()=>mc.getImageData(0,0,mask.width,mask.height);
  function checkpoint(){undo.push(snapshot());if(undo.length>8)undo.shift();redo.length=0;}
  function point(e){const r=canvas.getBoundingClientRect();return [(e.clientX-r.left)*canvas.width/r.width,(e.clientY-r.top)*canvas.height/r.height];}
  function dab(x,y){const r=Number(dialog.querySelector('[data-size]').value)*canvas.width/Math.max(1,canvas.clientWidth)/2,soft=Number(dialog.querySelector('[data-soft]').value)/100;const g=mc.createRadialGradient(x,y,r*(1-soft),x,y,r);g.addColorStop(0,'rgba(255,255,255,1)');g.addColorStop(1,soft?'rgba(255,255,255,0)':'rgba(255,255,255,1)');mc.globalCompositeOperation=mode==='erase'?'destination-out':'source-over';mc.fillStyle=g;mc.fillRect(x-r,y-r,r*2,r*2);mc.globalCompositeOperation='source-over';}
  function wand(x,y){const w=canvas.width,h=canvas.height,i=Math.floor(y)*w+Math.floor(x);if(i<0||i>=w*h)return;const pixels=sc.getImageData(0,0,w,h).data,m=snapshot(),seen=new Uint8Array(w*h),queue=new Int32Array(w*h);let head=0,tail=1;queue[0]=i;seen[i]=1;const tolerance=Number(dialog.querySelector('[data-tol]').value);while(head<tail){const p=queue[head++],j=p*4,k=i*4;if(Math.max(Math.abs(pixels[j]-pixels[k]),Math.abs(pixels[j+1]-pixels[k+1]),Math.abs(pixels[j+2]-pixels[k+2]))>tolerance)continue;m.data[j+3]=0;for(const n of [p%w?p-1:-1,p%w<w-1?p+1:-1,p-w,p+w])if(n>=0&&n<w*h&&!seen[n]){seen[n]=1;queue[tail++]=n;}}mc.putImageData(m,0,0);}
  canvas.onpointerdown=e=>{if(busy||e.button!==0)return;checkpoint();const p=point(e);if(mode==='wand'){wand(...p);render();return;}last=p;canvas.setPointerCapture(e.pointerId);dab(...p);render();};
  canvas.onpointermove=e=>{if(!last||busy)return;const p=point(e),n=Math.max(1,Math.ceil(Math.hypot(p[0]-last[0],p[1]-last[1])/3));for(let i=1;i<=n;i++)dab(last[0]+(p[0]-last[0])*i/n,last[1]+(p[1]-last[1])*i/n);last=p;render();};
  canvas.onpointerup=canvas.onpointercancel=()=>{last=null;};
  dialog.querySelector('[data-zoom]').oninput=e=>canvas.style.width=e.target.value+'%';
  dialog.addEventListener('cancel',e=>{if(busy)e.preventDefault();});
  dialog.addEventListener('close',()=>dialog.remove(),{once:true});
  dialog.onclick=async e=>{const act=e.target.dataset.act;if(!act||busy)return;try{
   if(['erase','restore','wand'].includes(act)){mode=act;msg.textContent=e.target.textContent;}
   if(act==='undo'&&undo.length){redo.push(snapshot());mc.putImageData(undo.pop(),0,0);}
   if(act==='redo'&&redo.length){undo.push(snapshot());mc.putImageData(redo.pop(),0,0);}
   if(act==='reset'){checkpoint();mc.fillStyle='white';mc.fillRect(0,0,mask.width,mask.height);}
   if(act==='ai'){busy=true;msg.textContent='Нейросеть обрабатывает фото…';const result=await removeBackground(file);checkpoint();await loadMask(result);msg.textContent='Готово. Можно уточнить маску кистью.';}
   if(act==='save'){busy=true;edits.set(input,await blobOf(canvas));dialog.close();}
   if(act==='close')dialog.close();
   render();
  }catch(err){msg.textContent='Ошибка: '+err.message;}finally{busy=false;}};
  render();dialog.showModal();
 }

 let nextId=0;
 const setStatus=(text,percent)=>{status.textContent=text;bar.style.width=Math.max(0,Math.min(100,percent))+'%';};
 function addCylinder(){
  if(cylindersRoot.children.length>=20){setStatus('Максимум 20 цилиндров в одной панораме.',0);return;}
  const id=nextId++,node=template.content.firstElementChild.cloneNode(true);
  node.dataset.cylinderId=id;node.querySelector('.cylinder-title').textContent='Цилиндр '+(cylindersRoot.children.length+1);
  node.querySelector('.remove-cylinder').addEventListener('click',()=>{node.remove();renumber();});
  for(const [selector,suffix] of [['.cyl-title','title'],['.cyl-yaw','yaw'],['.cyl-pitch','pitch'],['.cyl-distance','distance'],['.cyl-scale','scale']])node.querySelector(selector).name='cylinder_'+id+'_'+suffix;
  const views=node.querySelector('.views');
  const count=Number(node.querySelector('.cyl-view-count').value)||4;for(const d of angles(count)){const key=String(d);const box=document.createElement('div');box.className='view';const heading=document.createElement('h4');heading.textContent=labels[d];const input=document.createElement('input');input.type='file';input.accept='image/jpeg,image/png,image/webp';input.required=true;input.name='c'+id+'_image_'+d;input.dataset.imageDirection=d;const small=document.createElement('small');small.className='hint';small.textContent='Фото на этой высоте, одинаковые масштаб и расстояние.';const preview=document.createElement('img');preview.hidden=true;preview.alt='Карта глубины '+labels[d];preview.style.cssText='width:100%;margin-top:7px;border-radius:6px';const edit=document.createElement('button');edit.type='button';edit.className='btn secondary';edit.textContent='Редактор фона';edit.onclick=()=>editPhoto(input).catch(e=>setStatus(e.message,0));input.addEventListener('change',()=>edits.delete(input));box.append(heading,input,edit,small,preview);views.append(box);}
  const batch=document.createElement('button');batch.type='button';batch.className='btn secondary';batch.textContent='ИИ: удалить фон всех 6 фото';batch.onclick=async()=>{batch.disabled=true;button.disabled=true;try{for(const d of angles(Number(node.querySelector('.cyl-view-count').value)||4)){setStatus('Удаление фона '+labels[d],0);await editPhoto(node.querySelector('[data-image-direction="'+d+'"]'),true);}setStatus('Фон удалён. Можно уточнить маски вручную.',100);}catch(e){setStatus(e.message,0);}finally{batch.disabled=false;button.disabled=false;}};node.append(batch);cylindersRoot.append(node);renumber();
 }
 function renumber(){[...cylindersRoot.children].forEach((node,i)=>node.querySelector('.cylinder-title').textContent='Цилиндр '+(i+1));}
 document.querySelector('#add-cylinder').addEventListener('click',addCylinder);addCylinder();
 form.addEventListener('submit',async event=>{
  event.preventDefault();if(button.disabled)return;
  const nodes=[...cylindersRoot.children];if(!nodes.length){setStatus('Добавьте хотя бы один цилиндр.',0);return;}
  const environment=form.elements.environment.files[0];if(!environment){setStatus('Загрузите панораму окружения.',0);return;}
  const work=[];
  for(const node of nodes){const views={};for(const d of angles(Number(node.querySelector('.cyl-view-count').value)||4)){const key=String(d),input=node.querySelector('[data-image-direction="'+key+'"]'),file=input.files[0];if(!file){setStatus('Заполните все выбранные ракурсы цилиндра '+(nodes.indexOf(node)+1)+'.',0);input.focus();return;}views[key]=edits.has(input)?new File([edits.get(input)],key+'.png',{type:'image/png'}):file;}work.push({node,views});}
  button.disabled=true;let token=null,sceneId=null;
  try{
   setStatus('Загружаю Depth Anything V2…',1);
   const {pipeline,RawImage,env}=await (await import('./local-ai-runtime.js?v=1')).loadLocalAI();env.allowLocalModels=true;
   let estimator;try{estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'webgpu',dtype:'fp32'});}catch{setStatus('WebGPU недоступен — запускаю CPU/WASM…',3);estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'wasm',dtype:'fp32'});}
   const init=new FormData();init.set('csrf',form.elements.csrf.value);init.set('action','init');init.set('title',form.elements.title.value);init.set('description',form.elements.description.value);init.set('environment',environment,environment.name);
   setStatus('Создаю сферическое окружение…',5);
   let response=await fetch('/admin/object360.php',{method:'POST',body:init,credentials:'same-origin'});let result=await response.json();if(!response.ok||!result.ok)throw new Error(result.error||'Не удалось создать сферу');
   token=result.token;sceneId=result.scene_id;
   const total=work.reduce((n,item)=>n+angles(Number(item.node.querySelector('.cyl-view-count').value)||4).length,0);let done=0;
   for(let ci=0;ci<work.length;ci++){
    const item=work[ci],id=item.node.dataset.cylinderId,depths={},viewAngles=angles(Number(item.node.querySelector('.cyl-view-count').value)||4);
    for(const d of viewAngles){
     const key=String(d),file=item.views[key];setStatus('Цилиндр '+(ci+1)+'/'+work.length+': ракурс '+labels[d]+' — расчёт глубины…',8+done/total*78);
     const bitmap=await createImageBitmap(file),canvas=document.createElement('canvas');canvas.width=1024;canvas.height=1024;const ctx=canvas.getContext('2d',{willReadFrequently:true});ctx.fillStyle='#000';ctx.fillRect(0,0,1024,1024);
     ctx.drawImage(bitmap,0,0,1024,1024);bitmap.close();
     const source=await RawImage.fromURL(canvas.toDataURL('image/png')),depthResult=await estimator(source);if(!depthResult.depth)throw new Error('Не получена карта глубины '+labels[d]);
     const out=document.createElement('canvas');out.width=1024;out.height=1024;out.getContext('2d').drawImage(depthResult.depth.toCanvas(),0,0,1024,1024);
     const alphaBitmap=await createImageBitmap(file);const alphaCanvas=document.createElement('canvas');alphaCanvas.width=alphaCanvas.height=1024;const ac=alphaCanvas.getContext('2d');ac.drawImage(alphaBitmap,0,0,1024,1024);alphaBitmap.close();const alpha=ac.getImageData(0,0,1024,1024).data,dc=out.getContext('2d'),di=dc.getImageData(0,0,1024,1024);for(let k=0;k<alpha.length;k+=4){const a=alpha[k+3]/255;for(let j=0;j<3;j++)di.data[k+j]=Math.round(di.data[k+j]*a+128*(1-a));}dc.putImageData(di,0,0);
     depths[d]=await new Promise(resolve=>out.toBlob(resolve,'image/png'));if(!depths[d])throw new Error('Не удалось сформировать PNG глубины');
     const preview=item.node.querySelector('[data-image-direction="'+d+'"]').parentElement.querySelector('img');preview.src=URL.createObjectURL(depths[d]);preview.hidden=false;done++;
    }
    const upload=new FormData();upload.set('csrf',form.elements.csrf.value);upload.set('action','add_cylinder');upload.set('token',token);upload.set('scene_id',String(sceneId));
    upload.set('view_count',String(viewAngles.length));upload.set('title',item.node.querySelector('.cyl-title').value||('Цилиндр '+(ci+1)));upload.set('yaw',item.node.querySelector('.cyl-yaw').value);upload.set('pitch',item.node.querySelector('.cyl-pitch').value);upload.set('distance',item.node.querySelector('.cyl-distance').value);upload.set('scale',item.node.querySelector('.cyl-scale').value);
    for(const d of viewAngles){const key=String(d);upload.set('image_'+key,item.views[key],item.views[key].name);upload.set('depth_'+key,depths[key],key+'-depth.png');}
    setStatus('Загружаю цилиндр '+(ci+1)+'/'+work.length+' на сервер…',88+((ci+1)/work.length)*9);
    response=await fetch('/admin/object360.php',{method:'POST',body:upload,credentials:'same-origin'});result=await response.json();if(!response.ok||!result.ok)throw new Error(result.error||'Ошибка загрузки цилиндра '+(ci+1));
   }
   const finish=new FormData();finish.set('csrf',form.elements.csrf.value);finish.set('action','finish');finish.set('token',token);finish.set('scene_id',String(sceneId));
   response=await fetch('/admin/object360.php',{method:'POST',body:finish,credentials:'same-origin'});result=await response.json();if(!response.ok||!result.ok)throw new Error(result.error||'Не удалось опубликовать панораму');
   setStatus('Готово. Открываю сфероцилиндрическую панораму…',100);location.href=result.url;
  }catch(error){console.error('MiniVR spherical cylinder panorama',error);setStatus('Ошибка: '+(error?.message||String(error))+(token?' Черновик не опубликован; повторите попытку или обратитесь к администратору.':''),0);}
  finally{button.disabled=false;}
 });
}