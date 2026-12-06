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
// Measure coherent row/column errors relative to the global estimate, not real scene edges.
export function depthQuality(values,reference,w,h){
 const cols=new Float64Array(w),rows=new Float64Array(h);
 let squared=0;
 for(let y=0;y<h;y++)for(let x=0;x<w;x++){
  const i=y*w+x,d=values[i]-reference[i];
  cols[x]+=d/h;rows[y]+=d/w;squared+=d*d;
 }
 function profile(p,circular){
  const n=p.length,mean=p.reduce((a,b)=>a+b,0)/n;
  let variance=0,edge=0;
  const radius=Math.max(2,Math.round(n/32));
  for(let i=0;i<n;i++){
   let sum=0;
   for(let j=-radius;j<=radius;j++)sum+=p[circular?wrap(i+j,n):clamp(i+j,0,n-1)];
   variance+=(p[i]-mean)**2;
   edge+=(p[i]-sum/(2*radius+1))**2;
  }
  return Math.max(Math.sqrt(variance/n),2*Math.sqrt(edge/n));
 }
 const stripes=Math.max(profile(cols,true),profile(rows,false));
 const difference=Math.sqrt(squared/(w*h));
 const mean=cols.reduce((a,b)=>a+b,0)/w;
 // Conservative thresholds in normalized inverse-depth units.
 const severity=Math.max((stripes-.012)/.018,(difference-.065)/.065,(Math.abs(mean)-.025)/.045);
 const globalMix=severity>=1?1:severity>0?.35+.65*severity:0;
 return {stripes,difference,mean,globalMix};
}
export function protectDepth(values,reference,w,h){
 const quality=depthQuality(values,reference,w,h);
 for(let i=0;i<values.length;i++)values[i]=values[i]*(1-quality.globalMix)+reference[i]*quality.globalMix;
 return quality;
}
// Estimate local texture contrast; skip featureless crops before inference.
export function textureScore(rgba,w,h){
 let sum=0,n=0;
 for(let y=4;y<h-4;y+=4)for(let x=4;x<w-4;x+=4){
  const i=(y*w+x)*4;
  for(const j of [i+16,i+16*w]){
   sum+=(Math.abs(rgba[i]-rgba[j])+Math.abs(rgba[i+1]-rgba[j+1])+Math.abs(rgba[i+2]-rgba[j+2]))/765;n++;
  }
 }
 return sum/Math.max(1,n);
}
// Jointly align all accepted crops: anchored affine fits plus robust overlap constraints.
// The global estimate remains an anchor, preventing drift around the sphere.
export function reconcileTiles(tiles,W,T){
 const pairs=[];
 for(let i=0;i<tiles.length;i++)for(let j=i+1;j<tiles.length;j++){
  const a=tiles[i],b=tiles[j],samples=[];
  for(let y=16;y<T-16;y+=24)for(let x=16;x<T-16;x+=24){
   const bx=wrap(a.x+x-b.x,W),by=a.y+y-b.y;
   if(bx<16||bx>=T-16||by<16||by>=T-16)continue;
   samples.push([a.local[y*T+x],b.local[by*T+bx]]);
  }
  if(samples.length>=16)pairs.push({i,j,samples});
 }
 for(let pass=0;pass<12;pass++){
  const next=tiles.map((a,i)=>{
   let n=0,sx=0,sy=0,sxx=0,sxy=0;
   function add(x,y,w){n+=w;sx+=w*x;sy+=w*y;sxx+=w*x*x;sxy+=w*x*y;}
   // Use a fixed weight per overlap and preserve the global affine calibration.
   for(let y=16;y<T-16;y+=24)for(let x=16;x<T-16;x+=24){
    const k=y*T+x;add(a.local[k],a.reference[k],1);
   }
   for(const p of pairs){
    if(p.i!==i&&p.j!==i)continue;
    const first=p.i===i,b=tiles[first?p.j:p.i];
    const weight=240/p.samples.length;
    for(const pair of p.samples){
     const x=pair[first?0:1],y=pair[first?1:0]*b.scale+b.offset;
     const e=Math.abs(a.scale*x+a.offset-y);
     add(x,y,weight*Math.min(1,.06/Math.max(e,1e-6)));
    }
   }
   const v=sxx-sx*sx/n;
   if(v<.01)return [a.scale,a.offset];
   const scale=clamp((sxy-sx*sy/n)/v,Math.max(.05,a.anchorScale*.65),Math.min(4,a.anchorScale*1.35));
   const offset=clamp((sy-scale*sx)/n,a.anchorOffset-.08,a.anchorOffset+.08);
   return [a.scale*.5+scale*.5,a.offset*.5+offset*.5];
  });
  next.forEach(([s,o],i)=>{tiles[i].scale=s;tiles[i].offset=o;});
 }
}
// Separable box filter with periodic longitude only for full panorama data.
export function blurDepth(src,w,h,r,periodic=false){
 const tmp=new Float32Array(src.length),out=new Float32Array(src.length),d=2*r+1;
 const ix=x=>periodic?wrap(x,w):clamp(x,0,w-1);
 for(let y=0;y<h;y++){
  const row=y*w;let sum=0;
  for(let k=-r;k<=r;k++)sum+=src[row+ix(k)];
  for(let x=0;x<w;x++){tmp[row+x]=sum/d;sum+=src[row+ix(x+r+1)]-src[row+ix(x-r)];}
 }
 for(let x=0;x<w;x++){
  let sum=0;for(let k=-r;k<=r;k++)sum+=tmp[clamp(k,0,h-1)*w+x];
  for(let y=0;y<h;y++){out[y*w+x]=sum/d;sum+=tmp[clamp(y+r+1,0,h-1)*w+x]-tmp[clamp(y-r,0,h-1)*w+x];}
 }
 return out;
}
// Keep high-frequency residual, never replace the large-scale scene geometry.
export function tileDetail(tile,T){
 const residual=new Float32Array(T*T);
 for(let i=0;i<residual.length;i++)residual[i]=clamp(tile.local[i]*tile.scale+tile.offset,0,1)-tile.reference[i];
 const coarse=blurDepth(residual,T,T,24);
 for(let i=0;i<residual.length;i++)residual[i]=clamp(residual[i]-coarse[i],-.12,.12);
 return residual;
}
// Screened Poisson integration of blended gradients. Periodic longitude,
// no-flux latitude, zero-valued screen anchors the residual to global depth.
export async function integrateGradients(gx,gy,confidence,w,h,onPass=()=>{}){
 let a=new Float32Array(w*h),b=new Float32Array(w*h);
 for(let pass=0;pass<32;pass++){
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
   const i=y*w+x,l=y*w+wrap(x-1,w),r=y*w+wrap(x+1,w);
   let rhs=a[l]+a[r]+gx[l]-gx[i],n=2;
   if(y>0){rhs+=a[i-w]+gy[i-w];n++;}
   if(y<h-1){rhs+=a[i+w]-gy[i];n++;}
   const lambda=.12+1.5*(1-clamp(confidence[i],0,1));
   b[i]=rhs/(n+lambda);
  }
  [a,b]=[b,a];
  if((pass+1)%8===0)await onPass(pass+1);
 }
 return a;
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
 const accepted=[];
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
  const score=textureScore(tc.getImageData(0,0,T,T).data,T,T);
  if(score<.012){finished.push({...rect,fallback:true,skipped:true});await report('tileDone','Участок '+done+' / 8: мало деталей, пропуск',done+1);continue;}
  const local=readDepth(await estimate(tile),T,T),reference=new Float32Array(T*T);
  for(let y=0;y<T;y++)for(let x=0;x<T;x++)reference[y*T+x]=global[(y+y0)*W+wrap(x+x0,W)];
  const fit=alignDepth(local,reference,T,T);
  if(!fit.reliable){finished.push({...rect,fallback:true});await report('tileDone','Участок '+done+' / 8: использована общая карта',done+1);continue;}
  accepted.push({...rect,local,reference,scale:fit.scale,offset:fit.offset,anchorScale:fit.scale,anchorOffset:fit.offset,score});
  finished.push(rect);
  await report('tileDone','Участок '+done+' / 8 готов',done+1);
 }
 await report('merge','Глобальное согласование участков',9);
 reconcileTiles(accepted,W,T);
 await report('merge','Перенос мелких деталей и градиентов',9);
 const gx=new Float32Array(W*H),gy=new Float32Array(W*H),wx=new Float32Array(W*H),wy=new Float32Array(W*H);
 for(const t of accepted){
  const d=tileDetail(t,T),edge=new Float32Array(T*T);
  const confidence=clamp((t.score-.012)/.04,.2,1);
  for(let y=0;y<T;y++)for(let x=0;x<T;x++){
   const v=Math.min(t.y===0?1:smooth(y/FEATHER),t.y+T===H?1:smooth((T-1-y)/FEATHER));
   edge[y*T+x]=confidence*v*Math.min(smooth(x/FEATHER),smooth((T-1-x)/FEATHER));
  }
  for(let y=0;y<T;y++)for(let x=0;x<T;x++){
   const i=y*T+x,j=(y+t.y)*W+wrap(x+t.x,W);
   if(x+1<T){const w=Math.min(edge[i],edge[i+1]);gx[j]+=w*(d[i+1]-d[i]);wx[j]+=w;}
   if(y+1<T){const w=Math.min(edge[i],edge[i+T]);gy[j]+=w*(d[i+T]-d[i]);wy[j]+=w;}
  }
 }
 for(let i=0;i<gx.length;i++){
  gx[i]/=Math.max(1,wx[i]);gy[i]/=Math.max(1,wy[i]);wx[i]=Math.max(wx[i],wy[i]);
 }
 let detail=new Float32Array(W*H);
 if(accepted.length)detail=await integrateGradients(gx,gy,wx,W,H,pass=>report('merge','Градиентная сшивка: '+pass+' / 32',9));
 const output=canvas(W,H),ctx=output.getContext('2d'),pixels=ctx.createImageData(W,H);
 const values=Float32Array.from(global,(v,i)=>clamp(v+clamp(detail[i],-.12,.12),0,1));
 await report('quality','Проверка карты на полосы и расхождения глубины',9);
 const quality=protectDepth(values,global,W,H);
 const qualityLabel=quality.globalMix===1?'Обнаружены артефакты — использована общая карта':quality.globalMix>0?'Обнаружены расхождения — усилена общая карта':'Проверка качества пройдена';
 if(quality.globalMix===1)for(const rect of finished)rect.fallback=true;
 output.dataset.depthQuality=qualityLabel;
 output.dataset.depthGlobalMix=String(quality.globalMix);
 // Only the narrow wrap edge is blended, avoiding blur of nearby objects.
 for(let y=0;y<H;y++)for(let x=0;x<8;x++){
  const l=y*W+x,r=y*W+W-1-x,avg=(values[l]+values[r])/2,k=1-smooth(x/8);
  values[l]+=(avg-values[l])*k;values[r]+=(avg-values[r])*k;
 }
 for(let i=0;i<values.length;i++){const v=Math.round(clamp(values[i],0,1)*255);pixels.data[i*4]=v;pixels.data[i*4+1]=v;pixels.data[i*4+2]=v;pixels.data[i*4+3]=255;}
 ctx.putImageData(pixels,0,0);
 await report('merged',qualityLabel,10);
 return output;
}
