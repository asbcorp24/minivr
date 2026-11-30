const form=document.querySelector('#object360-form');
if(form){
 const button=document.querySelector('#object360-create'),status=document.querySelector('#object360-status'),bar=document.querySelector('#object360-progress');
 const directions=['front','right','back','left','top','bottom'];
 const labels={front:'0° — спереди',right:'60°',back:'120°',left:'180° — сзади',top:'240°',bottom:'300°'};
 const setStatus=(text,percent)=>{status.textContent=text;bar.style.width=Math.max(0,Math.min(100,percent))+'%';};
 form.addEventListener('submit',async event=>{
  event.preventDefault();if(button.disabled)return;
  const files={};for(const d of directions){const f=form.elements['image_'+d].files[0];if(!f){setStatus('Добавьте фотографию '+labels[d]+'.',0);return;}if(!f.type.startsWith('image/')){setStatus('Файл '+labels[d]+' не является изображением.',0);return;}files[d]=f;}
  button.disabled=true;
  try{
   setStatus('Загружаю модель оценки глубины (первый запуск может занять несколько минут)…',2);
   const {pipeline,RawImage,env}=await import('https://cdn.jsdelivr.net/npm/@huggingface/transformers@3.7.6/+esm');
   env.allowLocalModels=false;
   let estimator;
   try{estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'webgpu'});}
   catch{setStatus('WebGPU недоступен — запускаю модель на CPU/WASM…',5);estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'wasm'});}
   const payload=new FormData(form);
   for(let i=0;i<directions.length;i++){
    const d=directions[i],file=files[d];setStatus('Рассчитываю глубину: '+labels[d]+' ('+(i+1)+'/6)…',8+i*13);
    const bitmap=await createImageBitmap(file);
    const canvas=document.createElement('canvas');canvas.width=1024;canvas.height=1024;
    const ctx=canvas.getContext('2d',{willReadFrequently:true});ctx.fillStyle='#000';ctx.fillRect(0,0,1024,1024);
    const scale=Math.min(1024/bitmap.width,1024/bitmap.height),w=Math.round(bitmap.width*scale),h=Math.round(bitmap.height*scale);
    ctx.drawImage(bitmap,(1024-w)/2,(1024-h)/2,w,h);bitmap.close();
    const source=await RawImage.fromURL(canvas.toDataURL('image/png'));
    const result=await estimator(source);if(!result.depth)throw new Error('Нейросеть не вернула глубину для '+labels[d]);
    const depthCanvas=result.depth.toCanvas(),out=document.createElement('canvas');out.width=1024;out.height=1024;
    const outCtx=out.getContext('2d');outCtx.drawImage(depthCanvas,0,0,1024,1024);
    const blob=await new Promise(resolve=>out.toBlob(resolve,'image/png'));if(!blob)throw new Error('Не удалось создать depth PNG');
    payload.set('depth_'+d,blob,d+'-depth.png');
    const preview=form.querySelector('[data-depth-preview="'+d+'"]');preview.src=URL.createObjectURL(blob);preview.parentElement.hidden=false;
   }
   setStatus('Загружаю шесть фотографий и карт глубины на сервер…',88);
   const response=await fetch('/admin/object360.php',{method:'POST',body:payload,credentials:'same-origin'});
   const data=await response.json();if(!response.ok||!data.ok)throw new Error(data.error||'Ошибка сохранения объекта');
   setStatus('Объект создан. Открываю просмотр…',100);location.href=data.url;
  }catch(error){console.error('MiniVR Object360',error);setStatus('Ошибка: '+(error?.message||String(error)),0);}
  finally{button.disabled=false;}
 });
}