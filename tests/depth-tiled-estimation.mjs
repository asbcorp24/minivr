import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
// Import browser module as ESM regardless of package.json type.
const source=await readFile(new URL('../public/assets/depth-tiled-estimation.js',import.meta.url),'utf8');
const {alignDepth,WIDTH,HEIGHT,depthQuality,protectDepth}=await import('data:text/javascript;base64,'+Buffer.from(source).toString('base64'));
assert.equal(WIDTH,2048);assert.equal(HEIGHT,1024);
const w=128,h=128,a=new Float32Array(w*h),b=new Float32Array(w*h);
for(let i=0;i<a.length;i++){a[i]=(i%w)/w;b[i]=.6*a[i]+.2;}
const fit=alignDepth(a,b,w,h);
assert.equal(fit.reliable,true);assert.ok(Math.abs(fit.scale-.6)<1e-5);assert.ok(Math.abs(fit.offset-.2)<1e-5);
assert.equal(alignDepth(new Float32Array(w*h).fill(.5),b,w,h).reliable,false);
console.log('Depth alignment tests passed');

const baseline=new Float32Array(w*h),striped=new Float32Array(w*h),detail=new Float32Array(w*h);
for(let y=0;y<h;y++)for(let x=0;x<w;x++){
 const i=y*w+x;
 baseline[i]=x<w/2?.3:.6;
 striped[i]=baseline[i]+.05*Math.sin(2*Math.PI*x/w*4);
 detail[i]=baseline[i]+.03*((x+y)%2?1:-1);
}
assert.equal(depthQuality(baseline,baseline,w,h).globalMix,0);
assert.equal(depthQuality(detail,baseline,w,h).globalMix,0);
assert.equal(protectDepth(striped,baseline,w,h).globalMix,1);
assert.deepEqual(striped,baseline);
const mild=Float32Array.from(baseline,(v,i)=>v+.022*Math.sin(2*Math.PI*(i%w)/w*4));
assert.ok(depthQuality(mild,baseline,w,h).globalMix>0&&depthQuality(mild,baseline,w,h).globalMix<1);
console.log('Depth banding fallback tests passed');
