// Browser-only depth estimation: global context plus overlapping local estimates.
import {generateTiledDepth} from './depth-tiled-estimation.js?v=4';
import {buildThresholds} from './depth-layer-logic.js?v=adaptive1';
async function separateSky(out,img,pipeline,RawImage,status){
 // Semantic segmentation, not a color heuristic: ADE20K sky class.
 const segment=await pipeline('image-segmentation','Xenova/segformer-b0-finetuned-ade-512-512',{device:'wasm',dtype:'q8'});
 try {
  const c=document.createElement('canvas');c.width=1024;c.height=512;
  c.getContext('2d').drawImage(img,0,0,c.width,c.height);
  const result=await segment(await RawImage.fromURL(c.toDataURL('image/png')));
  const sky=result.find(x=>String(x.label).trim().toLowerCase()==='sky');
  if(!sky?.mask)return false;
  const m=document.createElement('canvas');m.width=out.width;m.height=out.height;
  const mc=m.getContext('2d');mc.imageSmoothingEnabled=false;mc.drawImage(sky.mask.toCanvas(),0,0,m.width,m.height);
  const mask=mc.getImageData(0,0,m.width,m.height).data;
  const ctx=out.getContext('2d'),frame=ctx.getImageData(0,0,out.width,out.height);
  let n=0;for(let i=0;i<mask.length;i+=4)if(mask[i]>=128)n++;
  if(!n)return false;
  for(let i=0;i<mask.length;i+=4){const v=mask[i]>=128?0:Math.max(1,frame.data[i]);frame.data[i]=frame.data[i+1]=frame.data[i+2]=v;}
  ctx.putImageData(frame,0,0);return true;
 }finally{await segment.dispose?.();}
}
const panel=document.querySelector('[data-depth-panel]');
if(panel){
 const button=panel.querySelector('[data-depth-generate]');
 const status=panel.querySelector('[data-depth-status]');
 const preview=panel.querySelector('[data-depth-preview]');
 const strength=panel.closest('form').querySelector('[name="parallaxStrength"]');
 // Keep this small progress panel local to the generator, including gallery use.
 const ui=document.createElement('div');
 ui.hidden=true;ui.style.cssText='margin:6px 0;display:none;gap:4px;font-size:12px';
 ui.innerHTML='<progress max="11" style="width:100%;height:12px"></progress><div data-depth-count></div><div data-depth-eta></div><canvas width="400" height="200" aria-label="Обрабатываемые участки панорамы" style="width:100%;max-height:120px;object-fit:contain;border-radius:5px"></canvas><small>Жёлтый — текущий, зелёный — готовый, серый — общая карта вместо участка</small>';
 status.insertAdjacentElement('afterend',ui);
 const bar=ui.querySelector('progress'),count=ui.querySelector('[data-depth-count]'),eta=ui.querySelector('[data-depth-eta]'),map=ui.querySelector('canvas'),ctx=map.getContext('2d');
 let image=null,started=0,phaseStarted=0,state=null,tileTimes=[],timer=null;
 const duration=seconds=>{const n=Math.max(0,Math.ceil(seconds));return Math.floor(n/60)+' мин '+String(n%60).padStart(2,'0')+' с';};
 function refreshTime(){
  const now=performance.now(),elapsed=(now-started)/1000;
  let remaining='расчёт…';
  if(state?.phase==='done')remaining='0 с';
  else if(state?.phase==='upload'||state?.phase==='merge'||state?.phase==='merged'||state?.phase==='quality')remaining='завершающий этап';
  else if(tileTimes.length&&state?.phase==='tile'){
   const avg=tileTimes.reduce((a,b)=>a+b,0)/tileTimes.length;
   remaining='≈ '+duration(Math.max(0,avg-(now-phaseStarted)/1000)+avg*Math.max(0,8-state.done));
  }else if(tileTimes.length&&state?.phase==='tileDone'){
   const avg=tileTimes.reduce((a,b)=>a+b,0)/tileTimes.length;
   remaining='≈ '+duration(avg*Math.max(0,9-state.done));
  }
  eta.textContent='Прошло: '+duration(elapsed)+' · Осталось: '+remaining;
 }
 function drawRect(r,fill,stroke){
  if(!r)return;
  const sx=map.width/2048,sy=map.height/1024;
  for(const shift of [-2048,0,2048]){
   const x=(r.x+shift)*sx,y=r.y*sy,w=r.w*sx,h=r.h*sy;
   if(x+w<=0||x>=map.width)continue;
   ctx.fillStyle=fill;ctx.fillRect(x,y,w,h);ctx.strokeStyle=stroke;ctx.lineWidth=2;ctx.strokeRect(x,y,w,h);
  }
 }
 function report(next){
  const now=performance.now();
  if(state?.phase==='tile'&&next.phase==='tileDone')tileTimes.push((now-phaseStarted)/1000);
  if(state?.phase!==next.phase||state?.done!==next.done)phaseStarted=now;
  state=next;status.textContent=next.label;
  if(next.phase==='loading')bar.removeAttribute('value');else bar.value=next.done;
  const completed=next.finished?.length||0;
  count.textContent=next.phase==='loading'?'Загрузка модели · прогресс неизвестен':Math.round(next.done/11*100)+'% · участков: '+completed+' из 8 · осталось: '+(8-completed);
  ctx.clearRect(0,0,map.width,map.height);
  if(image)ctx.drawImage(image,0,0,map.width,map.height);
  for(const rect of next.finished||[])drawRect(rect,rect.fallback?'rgba(160,160,160,.30)':'rgba(30,210,110,.24)',rect.fallback?'#aaa':'#30df83');
  drawRect(next.rect,'rgba(255,205,0,.26)','#ffce00');
  refreshTime();
 }
 let busy=false,modelPromise=null;
 async function loadModel(){
  if(!modelPromise)modelPromise=(async()=>{
   const {pipeline,RawImage,env}=await (await import('./local-ai-runtime.js?v=1')).loadLocalAI();
   env.allowLocalModels=true;
   const estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'webgpu',dtype:'fp32'}).catch(()=>pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'wasm',dtype:'fp32'}));
   return {pipeline,RawImage,estimator};
  })().catch(e=>{modelPromise=null;throw e;});
  return modelPromise;
 }
 async function generate(options={}){
  if(busy)throw Error('Генератор уже работает');
  busy=true;
  const id=Number(panel.dataset.id),sourceImage=panel.dataset.image,amount=strength.value;

  button.disabled=true;
  image=null;state=null;tileTimes=[];started=phaseStarted=performance.now();
  ui.hidden=false;ui.style.display='grid';
  report({phase:'loading',label:'Загрузка модели ИИ…',done:0,finished:[]});
  timer=setInterval(refreshTime,1000);
  try{
   status.textContent='Загрузка модели ИИ (первый запуск может занять несколько минут)…';
   const {pipeline,RawImage,estimator}=await loadModel();
   const img=new Image();img.crossOrigin='anonymous';img.src=sourceImage;
   await img.decode();image=img;
   const out=await generateTiledDepth(img,async canvas=>{
    const source=await RawImage.fromURL(canvas.toDataURL('image/png'));
    const result=await estimator(source);
    if(!result.depth)throw Error('Модель не вернула карту глубины');
    return result.depth.toCanvas();
   },report);
   status.textContent='Распознавание неба нейросетью…';
   let skySeparate=false;
   try{skySeparate=await separateSky(out,img,pipeline,RawImage,status);}catch(e){console.warn('MiniVR sky segmentation unavailable',e);status.textContent='Распознавание неба недоступно — обычное распределение глубины';}
   const hist=new Uint32Array(256),pixels=out.getContext('2d').getImageData(0,0,out.width,out.height).data;
   for(let i=0;i<pixels.length;i+=4)hist[pixels[i]]++;
   const thresholds=buildThresholds(hist,12,skySeparate);
   preview.src=out.toDataURL('image/png');preview.hidden=false;
   const blob=await new Promise(resolve=>out.toBlob(resolve,'image/png'));
   if(!blob)throw Error('Не удалось создать PNG');
   const form=new FormData();form.append('id',id);form.append('strength',amount);form.append('depth',blob,'depth.png');form.append('groups','12');form.append('thresholds',JSON.stringify(thresholds));form.append('skySeparate',skySeparate?'1':'0');
   if(options.auto){form.append('auto_gallery','1');form.append('csrf',options.csrf);form.append('expected_image',sourceImage);}
   report({...state,phase:'upload',label:'Сохраняю карту глубины на сервере…',done:10});
   const response=await fetch('/admin/depth-upload.php',{method:'POST',body:form,credentials:'same-origin'});
   const uploadResult=await response.json();if(!response.ok||!uploadResult.ok)throw Error(uploadResult.error||'Ошибка сохранения');
   const saved=panel.querySelector('[data-depth-saved]');if(saved){saved.src=uploadResult.url+'?v='+Date.now();saved.hidden=false;}
   const download=panel.querySelector('[data-depth-download]');if(download){download.href=uploadResult.url;download.hidden=false;}
   report({...state,phase:'done',label:'Карта глубины 2048 × 1024 сохранена. '+(out.dataset.depthQuality||'')+'. Параллакс включён; сохраните остальные настройки панорамы.',done:11});
   const groupInput=panel.closest('form').querySelector('[name="parallaxGroups"]');if(groupInput)groupInput.value='12';
   panel.dispatchEvent(new CustomEvent('minivr:depth-saved',{bubbles:true,detail:{id,url:uploadResult.url,strength:Number(amount),thresholds,skySeparate,effects:uploadResult.effects}}));
   return uploadResult;
  }catch(e){status.textContent='Ошибка: '+e.message;count.textContent='Генерация прервана';eta.textContent='Прошло: '+duration((performance.now()-started)/1000);bar.value=state?.done||0;console.error('MiniVR depth',e);throw e;}
  finally{clearInterval(timer);timer=null;busy=false;button.disabled=false;}
 }
 window.miniVrDepthGenerator={generate,get busy(){return busy;}};
 button.addEventListener('click',()=>generate().catch(()=>{}));
}
