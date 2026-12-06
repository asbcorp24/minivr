// Adaptive UV mesh with conforming shared edges. Depth is 0=far, 1=near.
import {sampleDepthPixels,depthDimensions} from './depth-tile-geometry.js?v=2k';
const clamp=(x,a,b)=>Math.max(a,Math.min(b,x));
export function refineDepthWithPhoto(pixels,rgb){
 const size=depthDimensions(pixels);if(!size||rgb.length!==pixels.length)return pixels;
 const {width:w,height:h}=size,out=new Uint8ClampedArray(pixels);
 // Only refine high-gradient neighborhoods. Choose existing depths with
 // matching local RGB; never invent a new depth or blur across silhouettes.
 for(let y=1;y<h-1;y++)for(let x=0;x<w;x++){
  const i=(y*w+x)*4,d=pixels[i];
  const left=(y*w+(x+w-1)%w)*4,right=(y*w+(x+1)%w)*4;
  if(Math.max(Math.abs(d-pixels[left]),Math.abs(d-pixels[right]),Math.abs(d-pixels[i-w*4]),Math.abs(d-pixels[i+w*4]))<12)continue;
  let best=d,bestScore=Infinity;
  for(let dy=-2;dy<=2;dy++)for(let dx=-2;dx<=2;dx++){
   const j=(clamp(y+dy,0,h-1)*w+(x+dx+w)%w)*4;
   // Neighbor colors estimate which side of a photographed edge we are on.
   // Exclude center from voting; retain depth if there is no strong match.
   if(!dx&&!dy)continue;
   const color=(Math.abs(rgb[i]-rgb[j])+Math.abs(rgb[i+1]-rgb[j+1])+Math.abs(rgb[i+2]-rgb[j+2]))/3;
   const score=color+2*(dx*dx+dy*dy)+Math.abs(d-pixels[j])*.035;
   if(score<bestScore){bestScore=score;best=pixels[j];}
  }
  if(bestScore<18){out[i]=out[i+1]=out[i+2]=best;}
 }
 return out;
}
export function depthEdge(pixels,u,v,du,dv){
 const d=sampleDepthPixels(pixels,u,v);
 return Math.max(Math.abs(d-sampleDepthPixels(pixels,u-du,v)),Math.abs(d-sampleDepthPixels(pixels,u+du,v)),Math.abs(d-sampleDepthPixels(pixels,u,v-dv)),Math.abs(d-sampleDepthPixels(pixels,u,v+dv)));
}
export function bandRadius(depth,settings,relief,bounds,edge=0,bias=0){
 const amount=clamp(Number(settings.parallaxStrength)||0,0,100)/100;
 if(!amount)return 500;
 const nonlinear=settings.parallaxNonlinear?clamp(Number(settings.parallaxNonlinearStrength??50),0,100)/100:0;
 let d=depth*(1-nonlinear)+Math.pow(depth,2.2)*nonlinear;
 // Each layer has its own continuous depth interval. Vertices outside
 // the mask extend its edge rather than joining an unrelated surface.
 const center=(bounds.lo+bounds.hi)/2;
 d=clamp(d,bounds.lo,bounds.hi);
 const protect=clamp((edge-.035)/.18,0,1)*.75;
 d=d*(1-protect)+center*protect;
 const near=relief?8:12,far=relief?58:46;
 const mapped=1/(1/far+(1/near-1/far)*d);
 const radius=26+(mapped-26)*(relief?Math.min(1,amount*1.55):amount);
 return Math.max(radius*.85,radius-bias);
}
// A base grid is split only at depth discontinuities. All cells independently
// agree on shared edge midpoints; center fans avoid T-junctions.
export function adaptiveTopology(pixels,u0,v0,u1,v1,nx,ny){
 const vertices=[],indices=[],cache=new Map();
 const sample=(x,y)=>sampleDepthPixels(pixels,u0+(u1-u0)*x/(2*nx),1-(v0+(v1-v0)*y/(2*ny)));
 const vertex=(x,y)=>{
  const key=y*(2*nx+1)+x;if(cache.has(key))return cache.get(key);
  const u=u0+(u1-u0)*x/(2*nx),v=v0+(v1-v0)*y/(2*ny);
  const id=vertices.length;vertices.push({u,v,d:sample(x,y),edge:depthEdge(pixels,u,1-v,(u1-u0)/(2*nx),(v1-v0)/(2*ny))});cache.set(key,id);return id;
 };
 const split=(ax,ay,bx,by)=>{
  const a=sample(ax,ay),b=sample(bx,by),m=sample((ax+bx)/2,(ay+by)/2);
  return Math.max(a,b,m)-Math.min(a,b,m)>.045;
 };
 for(let y=0;y<ny;y++)for(let x=0;x<nx;x++){
  const a=2*x,b=2*y;
  const corners=[[a,b],[a,b+2],[a+2,b+2],[a+2,b]];
  const ring=[];let refined=false;
  for(let k=0;k<4;k++){
   const p=corners[k],q=corners[(k+1)%4];ring.push(vertex(...p));
   if(split(...p,...q)){ring.push(vertex((p[0]+q[0])/2,(p[1]+q[1])/2));refined=true;}
  }
  const center=sample(a+1,b+1),ds=corners.map(p=>sample(...p));
  if(refined||Math.max(center,...ds)-Math.min(center,...ds)>.045){
   const c=vertex(a+1,b+1);for(let k=0;k<ring.length;k++)indices.push(ring[k],ring[(k+1)%ring.length],c);
  }else indices.push(ring[0],ring[1],ring[3],ring[1],ring[2],ring[3]);
 }
 return {vertices,indices,u0,v0,u1,v1};
}
export function bandMeshData(topology,settings,relief,bounds,bias=0,mirror=false,tile=false){
 const {vertices,indices,u0,v0,u1,v1}=topology;
 const positions=new Float32Array(vertices.length*3),uvs=new Float32Array(vertices.length*2);
 for(let i=0;i<vertices.length;i++){
  const {u,v,d,edge}=vertices[i],theta=(mirror?1-u:u)*Math.PI*2,phi=v*Math.PI;
  const radius=bandRadius(d,settings,relief,bounds,edge,bias);
  positions.set([-radius*Math.cos(theta)*Math.sin(phi),radius*Math.cos(phi),radius*Math.sin(theta)*Math.sin(phi)],i*3);
  uvs.set(tile?[(u-u0)/(u1-u0),1-(v-v0)/(v1-v0)]:[u,1-v],i*2);
 }
 return {positions,uvs,indices:mirror?indices.map((_,i)=>indices[i%3===1?i+1:i%3===2?i-1:i]):indices};
}
