const $=id=>document.getElementById(id),root=$('ai-catalog'),url='/admin/ai-catalog.php?api=1';
const dictionary=[
 ['Природа','nature landscape','Природа'],['Лес','forest trees','Природа'],['Горы','mountains','Природа'],['Снег','snow winter','Природа'],['Река','river','Природа'],['Водопад','waterfall','Природа'],['Море','ocean sea','Природа'],['Пустыня','desert sand dunes','Природа'],['Пещера','cave','Природа'],['Закат','sunset','Природа'],['Северное сияние','aurora borealis','Природа'],['Космос','outer space','Космос'],['Планета','planet','Космос'],['Звёзды','stars galaxy nebula','Космос'],['Луна','moon surface','Космос'],['Микромир','microscopic biology','Микромир'],['Клетка','biological cell','Микромир'],['Бактерии','bacteria','Микромир'],['Организм','human anatomy organs','Микромир'],['Техника','engineering machinery','Техника'],['Двигатель','engine motor','Техника'],['Механизм','gears mechanical mechanism','Техника'],['Завод','industrial factory','Техника'],['Робот','industrial robot','Техника'],['Искусство','fine art painting','Искусство'],['Музей','museum gallery','Искусство'],['Город','city urban street','Города и страны'],['Архитектура','architecture building','Города и страны'],['Дворец','palace castle','Города и страны'],['Животные','wild animals','Животный мир'],['Насекомые','insects','Животный мир'],['Птицы','birds','Животный мир'],['Подводный мир','underwater marine life','Животный мир'],['Динозавры','prehistoric dinosaurs','История'],['История','ancient historical civilization','История'],['Интерьер','room interior','Интерьер']
];
let items=[],selected=new Set(),busy=false,stop=false,models=null;
const status=s=> $('ai-status').textContent=s;
const dot=(a,b)=>a.reduce((sum,x,i)=>sum+x*b[i],0);
function normalize(a){const n=Math.hypot(...a);if(!n||!Number.isFinite(n))throw Error('Пустой вектор');return Array.from(a,x=>x/n);}
function vectors(item){try{return JSON.parse(item.vectors||'[]')}catch{return []}}
function tags(item){try{return JSON.parse(item.tags||'[]')}catch{return []}}
async function api(data){const r=await fetch(url,data?{method:'POST',headers:{'Content-Type':'application/json','X-CSRF-Token':root.dataset.csrf},body:JSON.stringify(data)}:{cache:'no-store'});const j=await r.json();if(!r.ok||!j.ok)throw Error(j.error||'Ошибка API');return j;}
function visible(){const q=$('ai-filter').value.trim().toLowerCase();return items.filter(x=>[x.title,x.category,...tags(x)].join(' ').toLowerCase().includes(q));}
function render(){const body=$('ai-rows');body.replaceChildren();for(const item of visible()){
 const tr=document.createElement('tr'),cell=()=>tr.insertCell();const cb=document.createElement('input');cb.type='checkbox';cb.checked=selected.has(item.id);cb.onchange=()=>cb.checked?selected.add(item.id):selected.delete(item.id);cell().append(cb);
 const img=document.createElement('img');img.loading='lazy';img.src=item.preview||item.image;img.alt='';cell().append(img);
 const a=document.createElement('a');a.href='/admin/panorama.php?id='+item.id;a.textContent=item.title;cell().append(a);cell().textContent=item.category||'—';cell().textContent=tags(item).join(', ');cell().textContent=item.error|| (item.model==='mobileclip-s0-v1'?'Готово':'Не обработано');body.append(tr);
}}
async function initModel(){if(models)return models;
 const lib=await import('https://cdn.jsdelivr.net/npm/@huggingface/transformers@3.7.6/+esm');lib.env.allowLocalModels=false;const id='Xenova/mobileclip_s0',progress_callback=p=>{if(p.status==='progress')status('Модель: '+p.file+' '+Math.round(p.progress||0)+'%');};
 const tokenizer=await lib.AutoTokenizer.from_pretrained(id,{progress_callback}),processor=await lib.AutoProcessor.from_pretrained(id,{progress_callback});
 let vision,text,device='webgpu';try{vision=await lib.CLIPVisionModelWithProjection.from_pretrained(id,{device,dtype:'q8',progress_callback});text=await lib.CLIPTextModelWithProjection.from_pretrained(id,{device,dtype:'q8',progress_callback});}catch(e){await vision?.dispose();device='wasm';status('WebGPU недоступен, CPU…');vision=await lib.CLIPVisionModelWithProjection.from_pretrained(id,{device,dtype:'q8',progress_callback});text=await lib.CLIPTextModelWithProjection.from_pretrained(id,{device,dtype:'q8',progress_callback});}
 const encodeText=async texts=>{const out=await text(tokenizer(texts,{padding:'max_length',truncation:true}));try{return out.text_embeds.tolist().map(normalize)}finally{for(const v of Object.values(out))v?.dispose?.();}};
 const refs=await encodeText(dictionary.map(x=>'a picture of '+x[1]));
 models={device,encodeText,encode:async canvas=>{const im=await lib.RawImage.read(canvas.toDataURL('image/png'));const input=await processor(im);const out=await vision(input);try{return normalize(out.image_embeds.tolist()[0])}finally{for(const v of Object.values(out))v?.dispose?.();for(const v of Object.values(input))v?.dispose?.();}},refs};return models;
}
function faces(img,item){
 const source=document.createElement('canvas');source.width=Math.min(2048,img.naturalWidth);source.height=Math.round(img.naturalHeight*source.width/img.naturalWidth);const ctx=source.getContext('2d',{willReadFrequently:true});ctx.drawImage(img,0,0,source.width,source.height);
 if(item.projection!=='360'||item.stereo!=='mono')return [source];
 const w=source.width,h=source.height,data=ctx.getImageData(0,0,w,h).data,n=256;
 return [[0,0],[Math.PI/2,0],[Math.PI,0],[-Math.PI/2,0],[0,Math.PI/2],[0,-Math.PI/2]].map(([yaw,pitch])=>{
 const c=document.createElement('canvas');c.width=c.height=n;const cx=c.getContext('2d'),f=cx.createImageData(n,n);
 for(let y=0;y<n;y++)for(let x=0;x<n;x++){
 const a=2*(x+.5)/n-1,b=1-2*(y+.5)/n;
 const X=a,Y=b*Math.cos(pitch)+Math.sin(pitch),Z=Math.cos(pitch)-b*Math.sin(pitch);
 const rx=X*Math.cos(yaw)+Z*Math.sin(yaw),rz=Z*Math.cos(yaw)-X*Math.sin(yaw);
 const u=((Math.atan2(rx,rz)/(2*Math.PI)+.5)%1+1)%1,v=.5-Math.asin(Y/Math.hypot(X,Y,Z))/Math.PI;
 const j=(Math.min(h-1,Math.max(0,Math.floor(v*h)))*w+Math.floor(u*w))*4,i=(y*n+x)*4;
 f.data[i]=data[j];f.data[i+1]=data[j+1];f.data[i+2]=data[j+2];f.data[i+3]=255;
 }cx.putImageData(f,0,0);return c;});
}
async function analyze(item,m,applyTags){
 const img=new Image();img.src=item.image;await img.decode();const views=faces(img,item),vs=[];
 for(let i=0;i<views.length;i++){if(stop)return false;status(item.title+' · ракурс '+(i+1)+'/'+views.length+' · '+m.device);vs.push(await m.encode(views[i]));}
 const scores=dictionary.map((d,i)=>({d,score:Math.max(...vs.map(v=>dot(v,m.refs[i])))})).sort((a,b)=>b.score-a.score);
 const top=scores.filter(x=>x.score>=Math.max(.18,scores[0].score-.08)).slice(0,7),ts=top.map(x=>x.d[0]),category=top[0]?.d[2]||'';
 await api({id:item.id,image:item.image,model:'mobileclip-s0-v1',vectors:vs,tags:ts,category,applyTags});
 Object.assign(item,{model:'mobileclip-s0-v1',vectors:JSON.stringify(vs),tags:JSON.stringify(ts),category,error:''});return true;
}
function lock(value){busy=value;$('ai-start').disabled=value;$('ai-search').disabled=value;$('ai-duplicates').disabled=value;$('ai-stop').disabled=!value;}
$('ai-start').onclick=async()=>{if(busy)return;const scope=$('ai-scope').value,rows=items.filter(i=>scope==='all'||scope==='selected'&&selected.has(i.id)||scope==='new'&&i.model!=='mobileclip-s0-v1');if(!rows.length){status('Нет панорам для обработки');return;}lock(true);stop=false;let ok=0,fail=0;const apply=$('ai-apply').checked;$('ai-progress').max=rows.length;$('ai-progress').value=0;try{const m=await initModel();for(const item of rows){if(stop)break;try{if(!await analyze(item,m,apply))break;ok++;}catch(e){item.error=e.message;fail++;} $('ai-progress').value=ok+fail;render();status('Готово '+ok+' / '+rows.length+' · ошибок '+fail);}status((stop?'Остановлено':'Завершено')+': '+ok+' / '+rows.length+' · ошибок '+fail);}catch(e){status(e.message)}finally{lock(false)}};
$('ai-stop').onclick=()=>{stop=true;status('Остановка после текущей операции…');};
$('ai-filter').oninput=render;$('ai-select').onclick=()=>{visible().forEach(x=>selected.add(x.id));render();};$('ai-clear').onclick=()=>{selected.clear();render();};
function showResults(rows){const box=$('ai-results');box.replaceChildren();for(const [label,score] of rows){const p=document.createElement('p');p.textContent=label+' · сходство '+score.toFixed(3);box.append(p);}if(!rows.length)box.textContent='Нет результатов';}
$('ai-search').onclick=async()=>{if(busy)return;const q=prompt('Запрос по-английски (или точный русский тег):');if(!q?.trim())return;lock(true);stop=false;try{const m=await initModel();const mapped=dictionary.find(x=>x[0].toLowerCase()===q.trim().toLowerCase());const [v]=await m.encodeText([mapped?mapped[1]:q]);showResults(items.filter(x=>vectors(x).length).map(x=>[x.title,Math.max(...vectors(x).map(a=>dot(a,v)))]).sort((a,b)=>b[1]-a[1]).slice(0,20));status('Поиск завершён');}catch(e){status(e.message)}finally{lock(false)}};
$('ai-duplicates').onclick=async()=>{if(busy)return;lock(true);stop=false;try{const rows=items.filter(x=>vectors(x).length).map(x=>({title:x.title,vs:vectors(x)})),result=[];for(let i=0;i<rows.length&&!stop;i++){for(let j=i+1;j<rows.length;j++){const a=rows[i],b=rows[j];const score=(a.vs.reduce((s,v)=>s+Math.max(...b.vs.map(w=>dot(v,w))),0)/a.vs.length+b.vs.reduce((s,v)=>s+Math.max(...a.vs.map(w=>dot(v,w))),0)/b.vs.length)/2;if(score>.88)result.push([a.title+' ↔ '+b.title,score]);}if(i%4===0){status('Сравнение '+i+' / '+rows.length);await new Promise(r=>setTimeout(r,0));}}showResults(result.sort((a,b)=>b[1]-a[1]).slice(0,100));status(stop?'Остановлено':'Похожие панорамы: '+result.length);}finally{lock(false)}};
try{items=(await api()).items;render();status('Панорам: '+items.length+' · обработано: '+items.filter(x=>x.model==='mobileclip-s0-v1').length);}catch(e){status(e.message);}
