(() => {
 const panel=document.getElementById('tour-title-sync');
 if(!panel)return;
 const buttons=[...panel.querySelectorAll('[data-sync-scope]')], status=panel.querySelector('[data-sync-status]');
 let busy=false;
 // Preserve unrelated edits and do not silently overwrite unsaved scene title edits.
 function titleEdits(){
  return [...document.querySelectorAll('input[name="scene_title"]')].some(el=>el.value!==el.defaultValue);
 }
 async function call(scope,mode,hash=''){
  const data=new URLSearchParams({tour_id:panel.dataset.tour,csrf_token:panel.dataset.csrf,scope,sync_scene_titles:mode,plan_hash:hash});
  const response=await fetch('/admin/tours.php',{method:'POST',body:data,credentials:'same-origin',headers:{Accept:'application/json'}});
  const result=await response.json().catch(()=>null);
  if(!response.ok||!result?.ok)throw new Error(result?.error||'Сайт не подтвердил действие. Проверьте вход в админку.');
  return result;
 }
 function updateScene(row){
  const field=document.querySelector('#scene-edit-'+row.id+' input[name="scene_title"]');
  if(field){
   const untouched=field.value===field.defaultValue;
   const draft=field.value;
   field.defaultValue=row.new_title;
   field.value=untouched?row.new_title:draft;
  }
  const heading=document.querySelector('[data-scene-id="'+row.id+'"] .tour-storyboard-description strong');
  if(heading)heading.textContent=row.new_title;
  const option=document.querySelector('select[name="start_scene_id"] option[value="'+row.id+'"]');
  if(option)option.textContent=row.new_title;
 }
 for(const button of buttons)button.addEventListener('click',async()=>{
  if(busy)return;
  if(titleEdits()){status.textContent='Сначала сохраните или отмените ручные правки названий сцен.';return;}
  busy=true;buttons.forEach(b=>b.disabled=true);
  const scope=button.dataset.syncScope;
  try{
   status.textContent='Проверка названий…';
   const plan=await call(scope,'preview');
   if(!plan.count){status.textContent='Все названия уже совпадают.';return;}
   const target=scope==='all'?'во всех экскурсиях':'в текущей экскурсии';
   if(!confirm('Будет обновлено сцен: '+plan.count+' ('+target+').\nРучные названия также будут заменены названиями панорам. Продолжить?')){
    status.textContent='Синхронизация отменена.';return;
   }
   status.textContent='Синхронизация…';
   const result=await call(scope,'apply',plan.hash);
   (result.changes||[]).forEach(updateScene);
   status.textContent='Готово. Обновлено сцен: '+result.count+'.'+(titleEdits()?' Несохранённые ручные правки оставлены в полях.':'');
  }catch(e){status.textContent='Ошибка: '+e.message;}
  finally{busy=false;buttons.forEach(b=>b.disabled=false);}
 });
})();
