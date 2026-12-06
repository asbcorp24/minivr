// Browser-only depth estimation: global context plus overlapping local estimates.
import {generateTiledDepth} from './depth-tiled-estimation.js?v=1';
const panel=document.querySelector('[data-depth-panel]');
if(panel){
 const button=panel.querySelector('[data-depth-generate]');
 const status=panel.querySelector('[data-depth-status]');
 const preview=panel.querySelector('[data-depth-preview]');
 const strength=panel.closest('form').querySelector('[name="parallaxStrength"]');
 button.addEventListener('click',async()=>{
  button.disabled=true;
  try{
   status.textContent='Загрузка модели ИИ (первый запуск может занять несколько минут)…';
   const {pipeline,RawImage,env}=await import('https://cdn.jsdelivr.net/npm/@huggingface/transformers@3.7.6/+esm');
   env.allowLocalModels=false;
   const estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'webgpu'}).catch(async()=>{
    status.textContent='WebGPU недоступен — запускаю обработку на CPU…';
    return pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'wasm'});
   });
   const img=new Image();img.crossOrigin='anonymous';img.src=panel.dataset.image;
   await img.decode();
   const out=await generateTiledDepth(img,async canvas=>{
    const source=await RawImage.fromURL(canvas.toDataURL('image/png'));
    const result=await estimator(source);
    if(!result.depth)throw Error('Модель не вернула карту глубины');
    return result.depth.toCanvas();
   },message=>{status.textContent=message;});
   preview.src=out.toDataURL('image/png');preview.hidden=false;
   const blob=await new Promise(resolve=>out.toBlob(resolve,'image/png'));
   if(!blob)throw Error('Не удалось создать PNG');
   const form=new FormData();form.append('id',panel.dataset.id);form.append('strength',strength.value);form.append('depth',blob,'depth.png');
   status.textContent='Сохраняю карту глубины на Timeweb…';
   const response=await fetch('/admin/depth-upload.php',{method:'POST',body:form,credentials:'same-origin'});
   const uploadResult=await response.json();if(!response.ok||!uploadResult.ok)throw Error(uploadResult.error||'Ошибка сохранения');
   const saved=panel.querySelector('[data-depth-saved]');if(saved){saved.src=uploadResult.url+'?v='+Date.now();saved.hidden=false;}
   const download=panel.querySelector('[data-depth-download]');if(download){download.href=uploadResult.url;download.hidden=false;}
   status.textContent='Карта глубины 2048 × 1024 сохранена. Параллакс включён; сохраните остальные настройки панорамы.';
   panel.dispatchEvent(new CustomEvent('minivr:depth-saved',{bubbles:true,detail:{id:Number(panel.dataset.id),url:uploadResult.url,strength:Number(strength.value)}}));
  }catch(e){status.textContent='Ошибка: '+e.message;console.error('MiniVR depth',e);}
  finally{button.disabled=false;}
 });
}
