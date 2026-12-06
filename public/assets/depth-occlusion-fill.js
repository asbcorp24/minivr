// Local disocclusion fill. Band ownership is exclusive; soft masks are used
// only for rendering. Longitude wraps, latitude never wraps.
export function layerOwners(depth,bounds){
 const owners=new Uint8Array(depth.length);
 for(let i=0;i<depth.length;i++){
  let b=0;while(b<bounds.length-1&&depth[i]>=bounds[b].hi)b++;
  owners[i]=b;
 }
 return owners;
}
function neighbors(i,w,h,visit){
 const x=i%w,y=(i-x)/w;
 visit(y*w+(x+w-1)%w);visit(y*w+(x+1)%w);
 if(y>0)visit(i-w);if(y<h-1)visit(i+w);
}
// Grow only into nearer objects. A donor is always a real pixel from this
// band, never an original pixel belonging to the object being removed.
export function fillLayer(original,owners,w,h,band,radius){
 const n=w*h,dist=new Uint16Array(n),donor=new Int32Array(n),queue=new Int32Array(n);
 dist.fill(65535);donor.fill(-1);
 let head=0,tail=0;
 for(let i=0;i<n;i++){
  if(owners[i]!==band)continue;
  let edge=false;neighbors(i,w,h,j=>{if(owners[j]>band)edge=true;});
  if(edge){dist[i]=0;donor[i]=i;queue[tail++]=i;}
 }
 while(head<tail){
  const i=queue[head++],d=dist[i]+1;if(d>radius)continue;
  neighbors(i,w,h,j=>{
   if(owners[j]<=band||dist[j]!==65535)return;
   dist[j]=d;donor[j]=donor[i];queue[tail++]=j;
  });
 }
 const pixels=new Uint8Array(original),alpha=new Uint8Array(n);
 // Blend multiple nearby real donors to avoid narrow streaks, preserving
 // the original texture of all visible pixels.
 for(let k=0;k<tail;k++){
  const i=queue[k];if(!dist[i])continue;
  let r=0,g=0,b=0,weight=0;
  const add=j=>{const src=donor[j];if(src<0||dist[j]>dist[i])return;
   const f=src*4;r+=original[f];g+=original[f+1];b+=original[f+2];weight++;};
  add(i);neighbors(i,w,h,add);
  const p=i*4;pixels[p]=Math.round(r/weight);pixels[p+1]=Math.round(g/weight);pixels[p+2]=Math.round(b/weight);
  alpha[i]=Math.round(255*Math.min(1,(radius-dist[i]+1)/Math.max(1,radius*.2)));
 }
 return {pixels,alpha,dist};
}
// Build a fallback with no original foreground copies where a farther
// donor exists. Propagate from every depth transition into nearer regions.
// Prefer the nearest farther donor; never sample the foreground itself.
export function cleanBackdrop(original,owners,w,h){
 const n=w*h,pixels=new Uint8Array(original),queue=new Int32Array(n),donor=new Int32Array(n);
 donor.fill(-1);let head=0,tail=0;
 for(let i=0;i<n;i++){
  let best=-1;neighbors(i,w,h,j=>{if(owners[j]<owners[i]&&(best<0||owners[j]>owners[best]))best=j;});
  if(best>=0){donor[i]=best;queue[tail++]=i;}
 }
 while(head<tail){
  const i=queue[head++],src=donor[i];
  neighbors(i,w,h,j=>{if(donor[j]<0&&owners[j]>=owners[i]&&owners[j]>owners[src]){
   donor[j]=src;queue[tail++]=j;
  }});
 }
 for(let k=0;k<tail;k++){
  const i=queue[k]*4,j=donor[queue[k]]*4;
  pixels[i]=original[j];pixels[i+1]=original[j+1];pixels[i+2]=original[j+2];
 }
 return pixels;
}
