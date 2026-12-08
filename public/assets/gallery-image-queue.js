// All entries have exactly one state; changing selection never cancels a transfer.
export class GalleryImageQueue {
 constructor(items,{load,onChange=()=>{},concurrency=3,attempts=3,delay=ms=>new Promise(r=>setTimeout(r,ms))}={}){
  this.items=items;this.load=load;this.onChange=onChange;this.concurrency=Math.max(1,concurrency);this.attempts=attempts;this.delay=delay;
  this.states=items.map(()=>({status:'queued',attempt:0,loaded:0,total:0,url:null,error:''}));
  this.pending=items.map((_,i)=>i);this.active=new Set();this.current=-1;this.started=false;
 }
 notify(i){this.onChange(i,this.states[i]);}
 select(i){
  if(!this.states[i])return;
  this.current=i;
  const pos=this.pending.indexOf(i);if(pos>=0){this.pending.splice(pos,1);this.pending.unshift(i);}
  this.started=true;this.notify(i);this.pump();
 }
 retryFailed(){
  for(let i=0;i<this.states.length;i++){const s=this.states[i];if(s.status!=='failed')continue;Object.assign(s,{status:'queued',attempt:0,loaded:0,total:0,error:''});this.pending.push(i);this.notify(i);}
  if(this.current>=0)this.select(this.current);else this.pump();
 }
 pump(){
  if(!this.started)return;
  while(this.active.size<this.concurrency&&this.pending.length){
   // Keep one slot for a newly selected image while prefetch runs.
   let pos=this.pending.indexOf(this.current);
   if(pos<0){if(this.active.size>=Math.max(1,this.concurrency-1))break;pos=0;}
   const i=this.pending.splice(pos,1)[0];if(this.states[i].status!=='queued')continue;
   this.active.add(i);void this.run(i);
  }
 }
 async run(i){
  const s=this.states[i];s.status='loading';this.notify(i);
  try{
   for(let attempt=1;attempt<=this.attempts;attempt++){
    s.attempt=attempt;s.loaded=0;s.total=0;this.notify(i);
    try{
     const url=await this.load(this.items[i],(loaded,total)=>{s.loaded=loaded;s.total=total;this.notify(i);},attempt);
     s.url=url;s.status='ready';s.error='';return;
    }catch(e){s.error=e?.message||String(e);if(attempt<this.attempts){s.status='retrying';this.notify(i);await this.delay(500*2**(attempt-1));s.status='loading';}}
   }
   s.status='failed';
  }finally{this.active.delete(i);this.notify(i);this.pump();}
 }
 summary(){
  const result={ready:0,failed:0,queued:0,loading:0,retrying:0,total:this.states.length};
  for(const s of this.states)result[s.status]++;
  return result;
 }
}
export async function fetchGalleryImage(item,progress,attempt){
 // Thumbnail first; if it is missing or corrupt, retry with the original photo.
 const src=attempt>1&&item.image&&item.image!==item.src?item.image:item.src;
 const controller=new AbortController();let timer;
 const arm=()=>{clearTimeout(timer);timer=setTimeout(()=>controller.abort(),45000);};
 arm();let objectUrl=null;
 try{
  const response=await fetch(src,{signal:controller.signal,cache:attempt>1?'reload':'default',credentials:'same-origin'});
  if(!response.ok)throw Error('HTTP '+response.status);
  let blob;
  const total=Number(response.headers.get('Content-Length'))||0;
  if(response.body?.getReader){
   const reader=response.body.getReader(),chunks=[];let loaded=0;
   while(true){const {done,value}=await reader.read();if(done)break;arm();chunks.push(value);loaded+=value.byteLength;progress(loaded,total);}
   blob=new Blob(chunks,{type:response.headers.get('Content-Type')||'application/octet-stream'});
  }else{blob=await response.blob();progress(blob.size,total);}
  if(!blob.size)throw Error('Пустой файл');
  objectUrl=URL.createObjectURL(blob);
  const image=new Image();image.src=objectUrl;
  await image.decode();if(!image.naturalWidth||!image.naturalHeight)throw Error('Неверное изображение');
  return objectUrl;
 }catch(e){if(objectUrl)URL.revokeObjectURL(objectUrl);throw e;}
 finally{clearTimeout(timer);}
}
