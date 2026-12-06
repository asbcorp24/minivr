import assert from 'node:assert/strict';
import {layerOwners,fillLayer,cleanBackdrop} from '../public/assets/depth-occlusion-fill.js';
const w=16,h=8,n=w*h,depth=new Float32Array(n),original=new Uint8Array(n*4);
for(let y=0;y<h;y++)for(let x=0;x<w;x++){
 const i=y*w+x,near=x>=6&&x<=9&&y>=2&&y<=5;
 depth[i]=near?.9:.1;
 original.set(near?[255,255,255,255]:[20,100,160,255],i*4);
}
const owners=layerOwners(depth,[{hi:.5},{hi:1}]);
const fill=fillLayer(original,owners,w,h,0,3);
const middle=3*w+7;
assert.equal(owners[middle],1);
assert.ok(fill.alpha[middle]>0);
assert.deepEqual([...fill.pixels.slice(middle*4,middle*4+4)],[20,100,160,255]);
assert.equal(fill.alpha[0],0);
assert.deepEqual([...fill.pixels.slice(0,4)],[20,100,160,255]);
const backdrop=cleanBackdrop(original,owners,w,h);
assert.deepEqual([...backdrop.slice(middle*4,middle*4+4)],[20,100,160,255]);
assert.equal(original[middle*4],255);
const seamOwners=new Uint8Array(8);seamOwners.fill(1);seamOwners[0]=0;
const seamOriginal=new Uint8Array(32);seamOriginal.set([12,34,56,255]);
const seam=fillLayer(seamOriginal,seamOwners,8,1,0,1);
assert.equal(seam.alpha[7],255);
assert.equal(seam.pixels[28],12);
assert.equal(seam.alpha[4],0);
console.log('depth-occlusion-fill: passed');
