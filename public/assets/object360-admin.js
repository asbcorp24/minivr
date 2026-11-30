const form=document.querySelector('#object360-form');
if(form){
 const cylindersRoot=document.querySelector('#cylinders'),template=document.querySelector('#cylinder-template');
 const button=document.querySelector('#object360-create'),status=document.querySelector('#object360-status'),bar=document.querySelector('#object360-progress');
 const directions=['front','right','back','left','top','bottom'];
 const labels={front:'0°',right:'60°',back:'120°',left:'180°',top:'240°',bottom:'300°'};
 let nextId=0;
 const setStatus=(text,percent)=>{status.textContent=text;bar.style.width=Math.max(0,Math.min(100,percent))+'%';};
 function addCylinder(){
  if(cylindersRoot.children.length>=20){setStatus('Максимум 20 цилиндров в одной панораме.',0);return;}
  const id=nextId++,node=template.content.firstElementChild.cloneNode(true);
  node.dataset.cylinderId=id;node.querySelector('.cylinder-title').textContent='Цилиндр '+(cylindersRoot.children.length+1);
  node.querySelector('.remove-cylinder').addEventListener('click',()=>{node.remove();renumber();});
  for(const [selector,suffix] of [['.cyl-title','title'],['.cyl-yaw','yaw'],['.cyl-pitch','pitch'],['.cyl-distance','distance'],['.cyl-scale','scale']])node.querySelector(selector).name='cylinder_'+id+'_'+suffix;
  const views=node.querySelector('.views');
  for(const d of directions){const box=document.createElement('div');box.className='view';const heading=document.createElement('h4');heading.textContent=labels[d];const input=document.createElement('input');input.type='file';input.accept='image/jpeg,image/png,image/webp';input.required=true;input.name='c'+id+'_image_'+d;input.dataset.imageDirection=d;const small=document.createElement('small');small.className='hint';small.textContent='Фото на этой высоте, одинаковые масштаб и расстояние.';const preview=document.createElement('img');preview.hidden=true;preview.alt='Карта глубины '+labels[d];preview.style.cssText='width:100%;margin-top:7px;border-radius:6px';box.append(heading,input,small,preview);views.append(box);}
  cylindersRoot.append(node);renumber();
 }
 function renumber(){[...cylindersRoot.children].forEach((node,i)=>node.querySelector('.cylinder-title').textContent='Цилиндр '+(i+1));}
 document.querySelector('#add-cylinder').addEventListener('click',addCylinder);addCylinder();
 form.addEventListener('submit',async event=>{
  event.preventDefault();if(button.disabled)return;
  const nodes=[...cylindersRoot.children];if(!nodes.length){setStatus('Добавьте хотя бы один цилиндр.',0);return;}
  const environment=form.elements.environment.files[0];if(!environment){setStatus('Загрузите панораму окружения.',0);return;}
  const work=[];
  for(const node of nodes){const views={};for(const d of directions){const input=node.querySelector('[data-image-direction="'+d+'"]'),file=input.files[0];if(!file){setStatus('Заполните все шесть ракурсов цилиндра '+(nodes.indexOf(node)+1)+'.',0);input.focus();return;}views[d]=file;}work.push({node,views});}
  button.disabled=true;let token=null,sceneId=null;
  try{
   setStatus('Загружаю Depth Anything V2…',1);
   const {pipeline,RawImage,env}=await import('https://cdn.jsdelivr.net/npm/@huggingface/transformers@3.7.6/+esm');env.allowLocalModels=false;
   let estimator;try{estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'webgpu'});}catch{setStatus('WebGPU недоступен — запускаю CPU/WASM…',3);estimator=await pipeline('depth-estimation','onnx-community/depth-anything-v2-small',{device:'wasm'});}
   const init=new FormData();init.set('csrf',form.elements.csrf.value);init.set('action','init');init.set('title',form.elements.title.value);init.set('description',form.elements.description.value);init.set('environment',environment,environment.name);
   setStatus('Создаю сферическое окружение…',5);
   let response=await fetch('/admin/object360.php',{method:'POST',body:init,credentials:'same-origin'});let result=await response.json();if(!response.ok||!result.ok)throw new Error(result.error||'Не удалось создать сферу');
   token=result.token;sceneId=result.scene_id;
   const total=work.length*6;let done=0;
   for(let ci=0;ci<work.length;ci++){
    const item=work[ci],id=item.node.dataset.cylinderId,depths={};
    for(const d of directions){
     const file=item.views[d];setStatus('Цилиндр '+(ci+1)+'/'+work.length+': ракурс '+labels[d]+' — расчёт глубины…',8+done/total*78);
     const bitmap=await createImageBitmap(file),canvas=document.createElement('canvas');canvas.width=1024;canvas.height=1024;const ctx=canvas.getContext('2d',{willReadFrequently:true});ctx.fillStyle='#000';ctx.fillRect(0,0,1024,1024);
     const scale=Math.min(1024/bitmap.width,1024/bitmap.height),w=Math.round(bitmap.width*scale),h=Math.round(bitmap.height*scale);ctx.drawImage(bitmap,(1024-w)/2,(1024-h)/2,w,h);bitmap.close();
     const source=await RawImage.fromURL(canvas.toDataURL('image/png')),depthResult=await estimator(source);if(!depthResult.depth)throw new Error('Не получена карта глубины '+labels[d]);
     const out=document.createElement('canvas');out.width=1024;out.height=1024;out.getContext('2d').drawImage(depthResult.depth.toCanvas(),0,0,1024,1024);
     depths[d]=await new Promise(resolve=>out.toBlob(resolve,'image/png'));if(!depths[d])throw new Error('Не удалось сформировать PNG глубины');
     const preview=item.node.querySelector('[data-image-direction="'+d+'"]').parentElement.querySelector('img');preview.src=URL.createObjectURL(depths[d]);preview.hidden=false;done++;
    }
    const upload=new FormData();upload.set('csrf',form.elements.csrf.value);upload.set('action','add_cylinder');upload.set('token',token);upload.set('scene_id',String(sceneId));
    upload.set('title',item.node.querySelector('.cyl-title').value||('Цилиндр '+(ci+1)));upload.set('yaw',item.node.querySelector('.cyl-yaw').value);upload.set('pitch',item.node.querySelector('.cyl-pitch').value);upload.set('distance',item.node.querySelector('.cyl-distance').value);upload.set('scale',item.node.querySelector('.cyl-scale').value);
    for(const d of directions){upload.set('image_'+d,item.views[d],item.views[d].name);upload.set('depth_'+d,depths[d],d+'-depth.png');}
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