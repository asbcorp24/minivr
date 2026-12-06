import assert from 'node:assert/strict';
import {adaptiveTopology,bandMeshData,bandRadius,refineDepthWithPhoto} from '../public/assets/adaptive-depth-mesh.js';
const w=64,h=32,flat=new Uint8Array(w*h*4),step=new Uint8Array(flat.length),rgb=new Uint8Array(flat.length);
for(let y=0;y<h;y++)for(let x=0;x<w;x++){
 const i=(y*w+x)*4;flat[i]=80;flat[i+3]=step[i+3]=rgb[i+3]=255;
 step[i]=step[i+1]=step[i+2]=x<32?20:220;
 rgb[i]=rgb[i+1]=rgb[i+2]=x<32?20:220;
}
const a=adaptiveTopology(flat,0,0,1,1,16,8);
const b=adaptiveTopology(step,0,0,1,1,16,8);
assert.equal(a.indices.length,16*8*6);
assert.ok(b.indices.length>a.indices.length);
assert.ok(b.indices.length<=16*8*24);
assert.ok(b.indices.every(i=>i>=0&&i<b.vertices.length));
const left=adaptiveTopology(step,0,0,.5,1,8,8),right=adaptiveTopology(step,.5,0,1,1,8,8);
const edge=(mesh,u)=>mesh.vertices.filter(p=>p.u===u).map(p=>p.v).sort((a,b)=>a-b);
assert.deepEqual(edge(left,.5),edge(right,.5));
const settings={parallaxStrength:80},far={lo:0,hi:.2},near={lo:.7,hi:1};
assert.ok(bandRadius(.9,settings,true,far)>bandRadius(.1,settings,true,near));
assert.ok(bandRadius(.1,settings,true,far,.3)<bandRadius(.1,settings,true,far,0));
assert.equal(bandRadius(.9,{parallaxStrength:0},true,near),500);
const data=bandMeshData(b,settings,true,near);
assert.ok(data.positions.every(Number.isFinite));
assert.equal(data.uvs.length,b.vertices.length*2);
assert.deepEqual(refineDepthWithPhoto(step,rgb),new Uint8ClampedArray(step));
console.log('adaptive-depth-mesh passed');
