// Global context anchors relative monocular depth; local crops add detail.
export const WIDTH=2048,HEIGHT=1024;
const wrap=(x,w)=>((x%w)+w)%w;
const clamp=(x,a,b)=>Math.max(a,Math.min(b,x));
const smooth=x=>{x=clamp(x,0,1);return x*x*(3-2*x);};
function canvas(w,h){const c=document.createElement('canvas');c.width=w;c.height=h;return c;}
function readDepth(image,w,h){
 const c=canvas(w,h),ctx=c.getContext('2d',{willReadFrequently:true});
 ctx.drawImage(image,0,0,w,h);
 const rgba=ctx.getImageData(0,0,w,h).data,out=new Float32Array(w*h);
 for(let i=0;i<out.length;i++)out[i]=rgba[i*4]/255;
 return out;
}
// Robust affine alignment compensates for independent crop normalization.
export function alignDepth(local,global,w,h){
 let scale=1,offset=0;
 for(let pass=0;pass<3;pass++){
  let n=0,sx=0,sy=0,sxx=0,sxy=0;
  for(let y=8;y<h-8;y+=8)for(let x=8;x<w-8;x+=8){
   const i=y*w+x,a=local[i],b=global[i];
   if(pass&&Math.abs(a*scale+offset-b)>.15)continue;
   n++;sx+=a;sy+=b;sxx+=a*a;sxy+=a*b;
  }
  const variance=sxx-sx*sx/Math.max(1,n);
  if(n<32||variance<.01)return {scale:0,offset:sy/Math.max(1,n),reliable:false};
  scale=clamp((sxy-sx*sy/n)/variance,.05,4);
  offset=(sy-scale*sx)/n;
 }
 let error=0,n=0;
 for(let i=0;i<local.length;i+=37){error+=Math.abs(local[i]*scale+offset-global[i]);n++;}
 return {scale,offset,reliable:error/Math.max(1,n)<.20};
}
export async function generateTiledDepth(img,estimate,progress=()=>{}){
 const W=WIDTH,H=HEIGHT,T=768,STEP=512,FEATHER=128;
 const full=canvas(W,H),fc=full.getContext('2d');
 fc.drawImage(img,0,0,W,H);
 const finished=[];
 const report=async(phase,label,done,rect=null)=>{progress({phase,label,done,total:11,rect,finished:finished.slice()});await new Promise(resolve=>setTimeout(resolve,0));};
 await report('overview','Общий план сцены',0);
 const overview=canvas(1024,512);overview.getContext('2d').drawImage(full,0,0,1024,512);
 const global=readDepth(await estimate(overview),W,H);
 const sum=new Float32Array(W*H),weights=new Float32Array(W*H);
 const tile=canvas(T,T),tc=tile.getContext('2d');
 const starts=[-128,384,896,1408],ys=[0,256];
 let done=0;
 for(const y0 of ys)for(const x0 of starts){
  const rect={x:x0,y:y0,w:T,h:T};
  await report('tile','Детализация участка '+(++done)+' / 8',done,rect);
  const x=wrap(x0,W),first=Math.min(T,W-x);
  tc.clearRect(0,0,T,T);
  tc.drawImage(full,x,y0,first,T,0,0,first,T);
  if(first<T)tc.drawImage(full,0,y0,T-first,T,first,0,T-first,T);
  const local=readDepth(await estimate(tile),T,T),reference=new Float32Array(T*T);
  for(let y=0;y<T;y++)for(let x=0;x<T;x++)reference[y*T+x]=global[(y+y0)*W+wrap(x+x0,W)];
  const fit=alignDepth(local,reference,T,T);
  if(!fit.reliable){finished.push({...rect,fallback:true});await report('tileDone','Участок '+done+' / 8: использована общая карта',done+1);continue;}
  for(let y=0;y<T;y++){
   const wy=Math.min(y0===0?1:smooth(y/FEATHER),y0+T===H?1:smooth((T-1-y)/FEATHER));
   for(let x=0;x<T;x++){
    const weight=wy*Math.min(smooth(x/FEATHER),smooth((T-1-x)/FEATHER));
    const i=y*T+x,j=(y+y0)*W+wrap(x+x0,W);
    const refined=clamp(local[i]*fit.scale+fit.offset,0,1);
    // Preserve global ordering while letting local detail dominate.
    sum[j]+=weight*(.85*refined+.15*global[j]);weights[j]+=weight;
   }
  }
  finished.push(rect);
  await report('tileDone','Участок '+done+' / 8 готов',done+1);
 }
 await report('merge','Сшивка и обработка шва',9);
 const output=canvas(W,H),ctx=output.getContext('2d'),pixels=ctx.createImageData(W,H);
 const values=new Float32Array(W*H);
 for(let i=0;i<values.length;i++)values[i]=weights[i]>1e-5?sum[i]/weights[i]:global[i];
 // Only the narrow wrap edge is blended, avoiding blur of nearby objects.
 for(let y=0;y<H;y++)for(let x=0;x<8;x++){
  const l=y*W+x,r=y*W+W-1-x,avg=(values[l]+values[r])/2,k=1-smooth(x/8);
  values[l]+=(avg-values[l])*k;values[r]+=(avg-values[r])*k;
 }
 for(let i=0;i<values.length;i++){const v=Math.round(clamp(values[i],0,1)*255);pixels.data[i*4]=v;pixels.data[i*4+1]=v;pixels.data[i*4+2]=v;pixels.data[i*4+3]=255;}
 ctx.putImageData(pixels,0,0);
 await report('merged','Карта глубины собрана',10);
 return output;
}
