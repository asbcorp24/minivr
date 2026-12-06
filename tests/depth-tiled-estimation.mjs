import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
// Import browser module as ESM regardless of package.json type.
const source=await readFile(new URL('../public/assets/depth-tiled-estimation.js',import.meta.url),'utf8');
const {alignDepth,WIDTH,HEIGHT,depthQuality,protectDepth,textureScore,blurDepth,tileDetail,reconcileTiles,integrateGradients}=await import('data:text/javascript;base64,'+Buffer.from(source).toString('base64'));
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

const flat=new Uint8Array(w*h*4).fill(100);
assert.equal(textureScore(flat,w,h),0);
const constant=new Float32Array(w*h).fill(.25);
assert.ok(blurDepth(constant,w,h,24).every(v=>Math.abs(v-.25)<1e-6));
const offsetTile={local:new Float32Array(w*h).fill(.6),reference:constant,scale:1,offset:0};
assert.ok(tileDetail(offsetTile,w).every(v=>Math.abs(v)<1e-6));
const zero=new Float32Array(w*h),conf=new Float32Array(w*h).fill(1);
assert.ok((await integrateGradients(zero,zero,conf,w,h)).every(v=>v===0));
const gx=new Float32Array(w*h);
for(let y=0;y<h;y++)gx[y*w+63]=.08;
const edgeResult=await integrateGradients(gx,zero,conf,w,h);
assert.ok(edgeResult[64]>edgeResult[63]);
assert.ok(edgeResult.every(Number.isFinite));
const tiles=[{x:0,y:0,local:a,reference:b,scale:.6,offset:.2,anchorScale:.6,anchorOffset:.2},{x:0,y:0,local:a,reference:b,scale:.6,offset:.22,anchorScale:.6,anchorOffset:.22}];
reconcileTiles(tiles,w,w);
assert.ok(Math.abs(tiles[0].offset-tiles[1].offset)<.02);
console.log('Adaptive detail and gradient integration tests passed');
