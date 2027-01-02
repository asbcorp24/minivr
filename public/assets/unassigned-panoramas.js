(()=>{'use strict';
const form=document.getElementById('ua-form');if(!form)return;
const boxes=[...form.querySelectorAll('input[name="panorama_ids[]"]')],count=document.getElementById('ua-count'),submit=document.getElementById('ua-submit'),tour=form.querySelector('select[name=tour_id]');
const key='minivr.unassigned.selection';let selected=new Set();
try{selected=new Set(JSON.parse(sessionStorage.getItem(key)||'[]').map(String))}catch(_){}
if(document.querySelector('.ua-notice[role=status]'))selected.clear();
function sync(){boxes.forEach(b=>b.checked=selected.has(b.value));count.textContent='Выбрано: '+selected.size;submit.disabled=!selected.size||!tour.value;try{sessionStorage.setItem(key,JSON.stringify([...selected]))}catch(_){}}
boxes.forEach(b=>b.addEventListener('change',()=>{if(b.checked)selected.add(b.value);else selected.delete(b.value);sync()}));
document.getElementById('ua-all').onclick=()=>{boxes.forEach(b=>selected.add(b.value));sync()};
document.getElementById('ua-clear').onclick=()=>{selected.clear();sync()};
tour.addEventListener('change',sync);
form.addEventListener('submit',e=>{if(!selected.size||!tour.value){e.preventDefault();return}if(!confirm('Добавить '+selected.size+' панорам в экскурсию «'+tour.options[tour.selectedIndex].text+'»?')){e.preventDefault();return}form.querySelectorAll('[data-ua-hidden]').forEach(x=>x.remove());const visible=new Set(boxes.filter(b=>b.checked).map(b=>b.value));for(const id of selected){if(visible.has(id))continue;const input=document.createElement('input');input.type='hidden';input.name='panorama_ids[]';input.value=id;input.dataset.uaHidden='1';form.append(input)}});
sync();
})();