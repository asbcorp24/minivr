import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
// Import browser module as ESM regardless of package.json type.
const source=await readFile(new URL('../public/assets/depth-tiled-estimation.js',import.meta.url),'utf8');
const {alignDepth,WIDTH,HEIGHT}=await import('data:text/javascript;base64,'+Buffer.from(source).toString('base64'));
assert.equal(WIDTH,2048);assert.equal(HEIGHT,1024);
const w=128,h=128,a=new Float32Array(w*h),b=new Float32Array(w*h);
for(let i=0;i<a.length;i++){a[i]=(i%w)/w;b[i]=.6*a[i]+.2;}
const fit=alignDepth(a,b,w,h);
assert.equal(fit.reliable,true);assert.ok(Math.abs(fit.scale-.6)<1e-5);assert.ok(Math.abs(fit.offset-.2)<1e-5);
assert.equal(alignDepth(new Float32Array(w*h).fill(.5),b,w,h).reliable,false);
console.log('Depth alignment tests passed');
