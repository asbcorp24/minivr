const form=document.querySelector('#object360-form');
if(form){
 const cylindersRoot=document.querySelector('#cylinders'),template=document.querySelector('#cylinder-template');
 const button=document.querySelector('#object360-create'),status=document.querySelector('#object360-status'),bar=document.querySelector('#object360-progress');
 const directions=['front','right','back','left','top','bottom'];
 const labels={front:'0° · исходный',right:'60°',back:'120°',left:'180°',top:'240°',bottom:'300°'};
 let nextId=0;
 const setStatus=(text,percent)=>{status.textContent=text;bar.style.width=Math.max(0,Math.min(100,percent))+'%';};
 function addCylinder(){
  if(cylindersRoot.children.length>=20){setStatus('Максимум 20 цилиндров в одной панораме.',0);return;}
  const id=nextId++,node=template.content.firstElementChild.cloneNode(true);
  node.dataset.cylinderId=id;node.querySelector('.cylinder-title').textContent='Цилиндр '+(cylindersRoot.children.length+1);
  node.querySelector('.remove-cylinder').addEventListener('click',()=>{node.remove();renumber();});
  node.querySelector('.cyl-title').name='cylinder_'+id+'_title';
  node.querySelector('.cyl-yaw').name='cylinder_'+id+'_yaw';
  node.querySelector('.cyl-pitch').name='cylinder_'+id+'_pitch';
  node.querySelector('.cyl-distance').name='cylinder_'+id+'_distance';
  node.querySelector('.cyl-scale').name='cylinder_'+id+'_scale';
  const views=node.querySelector('.views');
  for(const d of directions){
   const box=document.createElement('div');box.className='view';
   const heading=document.createElement('h4');heading.textContent=labels[d];
   const input=document.createElement('input');input.type='file';input.accept='image/jpeg,image/png,image/webp';input.required=true;input.name='c'+id+'_image_'+d;input.dataset.imageDirection=d;
   const small=document.createElement('small');small.className='hint';small.textContent='Фотография этого ракурса. Одинаковая высота камеры и масштаб.';
   const preview=document.createElement('img');preview.hidden=true;preview.alt='Карта глубины '+labels[d];preview.style.cssText='width:100%;margin-top:7px;border-radius:6px';
   box.append(heading,input,small,preview);views.append(box);
  }
  cylindersRoot.append(node);renumber();
 }
 function renumber(){[...cylindersRoot.children].forEach((node,i)=>node.querySelector('.cylinder-title').textContent='Цилиндр '+(i+1));}
 document.querySelector('#add-cylinder').addEventListener('click',addCylinder);
 addCylinder();
 form.addEventListener('submit',async event=>{
  event.preventDefault();if(button.disabled)return;
  const nodes=[...cylindersRoot.children];if(!nodes.length){setStatus('Добавьте хотя бы один цилиндр.',0);return;}
  const work=[];
  for(const node of nodes){
   const id=node.dataset.cylinderId,views={};
   for(const d of directions){const input=node.querySelector('[data-image-direction="'+d+'"]'),file=input.files[0];if(!file){setStatus('Заполните все шесть ракурсов цилиндра '+(nodes.indexOf(node)+1)+'.',0);input.focus();return;}views[d]=file;}
   work.push({id,node,views});
  }
  button.disabled=true;
  try{
   setStatus('Загружаю модель Depth Anything V2 (первый запуск может занять несколько минут)…',1);
   const {pipeline,RawImage,env}=await import('https://cdn.jsdelivr.net/npm/@huggingface/transformers@3.7.6/+esm');env.allowLocalModels=false;
   let estimator;try{estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'webgpu'});}catch{setStatus('WebGPU недоступен — запускаю модель на CPU/WASM…',3);estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'wasm'});}
   const payload=new FormData(form);payload.set('cylinders_count',String(work.length));
   const total=work.length*6;let done=0;
   for(let ci=0;ci<work.length;ci++){
    const item=work[ci];
    for(const d of directions){
     const file=item.views[d];setStatus('Генерирую глубину: цилиндр '+(ci+1)+' из '+work.length+', ракурс '+labels[d]+'…',5+done/total*82);
     const bitmap=await createImageBitmap(file),canvas=document.createElement('canvas');canvas.width=1024;canvas.height=1024;
     const ctx=canvas.getContext('2d',{willReadFrequently:true});ctx.fillStyle='#000';ctx.fillRect(0,0,1024,1024);
     const scale=Math.min(1024/bitmap.width,1024/bitmap.height),w=Math.round(bitmap.width*scale),h=Math.round(bitmap.height*scale);ctx.drawImage(bitmap,(1024-w)/2,(1024-h)/2,w,h);bitmap.close();
     const source=await RawImage.fromURL(canvas.toDataURL('image/png'));const result=await estimator(source);if(!result.depth)throw new Error('Нет карты глубины для '+labels[d]);
     const depthCanvas=result.depth.toCanvas(),out=document.createElement('canvas');out.width=1024;out.height=1024;out.getContext('2d').drawImage(depthCanvas,0,0,1024,1024);
     const blob=await new Promise(resolve=>out.toBlob(resolve,'image/png'));if(!blob)throw new Error('Не удалось создать PNG карты глубины');
     payload.set('c'+item.id+'_depth_'+d,blob,'depth-'+d+'.png');
     const preview=item.node.querySelector('[data-image-direction="'+d+'"]').parentElement.querySelector('img');preview.src=URL.createObjectURL(blob);preview.hidden=false;done++;
    }
   }
   setStatus('Сохраняю сферу и '+work.length+' цилиндров…',90);
   const response=await fetch('/admin/object360.php',{method:'POST',body:payload,credentials:'same-origin'});const data=await response.json();
   if(!response.ok||!data.ok)throw new Error(data.error||'Ошибка сохранения панорамы');
   setStatus('Сфероцилиндрическая панорама создана. Открываю просмотр…',100);location.href=data.url;
  }catch(error){console.error('MiniVR spherical cylinder panorama',error);setStatus('Ошибка: '+(error?.message||String(error)),0);}
  finally{button.disabled=false;}
 });
}