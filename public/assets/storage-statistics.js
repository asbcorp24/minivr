(() => {
'use strict';
const data=JSON.parse(document.getElementById('inventory').textContent);
const $=id=>document.getElementById(id);
const fmt=n=>n>=1073741824?(n/1073741824).toFixed(2)+' ГБ':n>=1048576?(n/1048576).toFixed(2)+' МБ':(n/1024).toFixed(1)+' КБ';
const res=r=>r.width&&r.height?r.width+' × '+r.height:'—';
const sets={
 panoramas:data.panoramas.map(r=>({...r,name:r.title,bytes:r.total,kind:r.projection+' / '+r.stereo,status:!r.original?'Нет оригинала':r.published?'Опубликовано':'Скрыто'})),
 files:data.files.map(r=>({...r,name:r.path,owner:r.owners.join(' · ')})),
 owners:Object.entries(data.owners).map(([name,r])=>({name,...r}))
};
const columns={
 panoramas:[['name','Название'],['kind','Проекция'],['width','Разрешение',res],['original','Оригинал',r=>fmt(r.original)],['tiles','Тайлы',r=>fmt(r.tiles)],['other','Доп. файлы',r=>fmt(r.other)],['bytes','Всего',r=>fmt(r.bytes)],['files','Файлов'],['status','Статус']],
 files:[['name','Файл / комплект тайлов'],['kind','Тип'],['owner','Владелец'],['width','Разрешение',res],['format','Формат'],['bytes','Размер',r=>fmt(r.bytes)],['count','Файлов'],['modified','Изменён',r=>new Date(r.modified*1000).toLocaleString('ru-RU')],['status','Связь']],
 owners:[['name','Владелец'],['bytes','Связанный объём',r=>fmt(r.bytes)],['count','Файлов']]
};
let mode='panoramas',sort='bytes',desc=true,page=0,filtered=[];
function options(id,values,placeholder){
 const s=$(id);s.replaceChildren(new Option(placeholder,''));
 for(const v of [...new Set(values.filter(Boolean))].sort((a,b)=>a.localeCompare(b,'ru')))s.add(new Option(v,v));
}
function changeMode(next){
 mode=next;sort='bytes';desc=true;page=0;
 options('kind',sets[mode].map(r=>r.kind),'Все типы');
 options('status',sets[mode].map(r=>r.status),'Все статусы');
 $('kind').disabled=mode==='owners';$('status').disabled=mode==='owners';
 $('resolution').disabled=mode==='owners';$('resolution').value='';
 $('storage-tabs').querySelectorAll('button').forEach(b=>b.classList.toggle('selected',b.dataset.mode===mode));
 render();
}
function render(){
 const q=$('search').value.trim().toLocaleLowerCase('ru'),kind=$('kind').value,status=$('status').value,range=$('resolution').value,min=Number($('minsize').value);
 filtered=sets[mode].filter(r=>{
 if(q&&!([r.name,r.owner,r.kind,r.status,r.image].filter(Boolean).join(' ').toLocaleLowerCase('ru').includes(q)))return false;
 if(kind&&kind!==r.kind||status&&status!==r.status||r.bytes<min)return false;
 if(mode!=='owners'&&range){const w=r.width||0;if(range==='unknown'&&w||range==='small'&&(!w||w>=3840)||range==='4k'&&(w<3840||w>=7680)||range==='8k'&&w<7680)return false;}
 return true;
 }).sort((a,b)=>{const x=a[sort]??'',y=b[sort]??'';const c=typeof x==='number'&&typeof y==='number'?x-y:String(x).localeCompare(String(y),'ru',{numeric:true});return (desc?-c:c)||String(a.name).localeCompare(String(b.name),'ru');});
 const limit=Number($('limit').value),pages=Math.max(1,Math.ceil(filtered.length/limit));page=Math.min(page,pages-1);
 const cols=columns[mode];const head=document.createElement('tr');
 for(const [key,label] of cols){const th=document.createElement('th');th.scope='col';const btn=document.createElement('button');btn.type='button';btn.style.cssText='background:none;border:0;padding:0;color:inherit;font:inherit;cursor:pointer';btn.textContent=label+(sort===key?(desc?' ↓':' ↑'):'');btn.onclick=()=>{if(sort===key)desc=!desc;else{sort=key;desc=typeof filtered[0]?.[key]==='number';}page=0;render();};th.append(btn);head.append(th);}
 $('thead').replaceChildren(head);
 const fragment=document.createDocumentFragment();
 for(const r of filtered.slice(page*limit,(page+1)*limit)){const tr=document.createElement('tr');
 for(const [key,,display] of cols){const td=document.createElement('td');const value=display?display(r):r[key]??'—';
 if(key==='name'&&mode==='panoramas'){const a=document.createElement('a');a.href='/admin/panorama.php?id='+encodeURIComponent(r.id);a.textContent=value;td.append(a);}else td.textContent=value;
 tr.append(td);}fragment.append(tr);}
 if(!filtered.length){const tr=document.createElement('tr'),td=document.createElement('td');td.colSpan=cols.length;td.textContent='Нет записей по выбранным фильтрам';tr.append(td);fragment.append(tr);}
 $('tbody').replaceChildren(fragment);$('result').textContent='Найдено: '+filtered.length+' из '+sets[mode].length+' · '+fmt(filtered.reduce((n,r)=>n+r.bytes,0))+(mode==='files'?'':' (связанный объём, возможны общие файлы)');
 $('page').textContent='Страница '+(page+1)+' / '+pages;$('prev').disabled=page===0;$('next').disabled=page>=pages-1;
}
$('storage-tabs').addEventListener('click',e=>{const b=e.target.closest('[data-mode]');if(b)changeMode(b.dataset.mode);});
document.querySelectorAll('[data-kind]').forEach(b=>b.onclick=()=>{changeMode('files');$('kind').value=b.dataset.kind;render();});
for(const id of ['search','kind','status','resolution','minsize','limit'])$(id).addEventListener(id==='search'?'input':'change',()=>{page=0;render();});
$('prev').onclick=()=>{page=Math.max(0,page-1);render();};$('next').onclick=()=>{page++;render();};
$('reset').onclick=()=>{$('search').value='';$('minsize').value='0';changeMode(mode);};
$('csv').onclick=()=>{
 const cols=columns[mode];
 const quote=v=>{let s=String(v??'');if(/^[\s]*[=+@-]/.test(s))s="'"+s;return '"'+s.replace(/"/g,'""')+'"';};
 const lines=[cols.map(c=>quote(c[1])).join(';'),...filtered.map(r=>cols.map(([key,,display])=>quote(key==='width'?res(r):key==='modified'?display(r):r[key])).join(';'))];
 const url=URL.createObjectURL(new Blob(['\ufeff'+lines.join('\r\n')],{type:'text/csv;charset=utf-8'}));const a=document.createElement('a');a.href=url;a.download='minivr-storage-'+mode+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
};
changeMode('panoramas');
})();
