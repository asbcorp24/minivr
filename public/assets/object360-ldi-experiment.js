import * as THREE from '/assets/vendor/three/three.module.js';
const stage=document.querySelector('#stage');
if(stage){
 const data=JSON.parse(stage.dataset.scene||'{}'),status=document.querySelector('#status');
 const renderer=new THREE.WebGLRenderer({antialias:true,alpha:false,powerPreference:'high-performance'});
 renderer.setPixelRatio(Math.min(devicePixelRatio||1,1.5));renderer.outputColorSpace=THREE.SRGBColorSpace;stage.appendChild(renderer.domElement);
 const scene=new THREE.Scene(),camera=new THREE.PerspectiveCamera(55,1,.1,100);
 const loader=new THREE.TextureLoader(),objects=[];
 const clamp=THREE.MathUtils.clamp,rad=THREE.MathUtils.degToRad;
 const loadImage=src=>new Promise((resolve,reject)=>{const im=new Image();im.crossOrigin='anonymous';im.onload=()=>resolve(im);im.onerror=reject;im.src=src;});
 function makeLayerCanvases(photo,depth){
  const w=photo.naturalWidth,h=photo.naturalHeight,pc=document.createElement('canvas'),dc=document.createElement('canvas');
  pc.width=dc.width=w;pc.height=dc.height=h;
  const pctx=pc.getContext('2d',{willReadFrequently:true}),dctx=dc.getContext('2d',{willReadFrequently:true});
  pctx.drawImage(photo,0,0,w,h);dctx.drawImage(depth,0,0,w,h);
  const pixels=pctx.getImageData(0,0,w,h),dep=dctx.getImageData(0,0,w,h),out=[];
  for(let layer=0;layer<3;layer++){
   const canvas=document.createElement('canvas');canvas.width=w;canvas.height=h;
   const ctx=canvas.getContext('2d'),image=ctx.createImageData(w,h);
   const lo=layer/3,hi=(layer+1)/3;
   for(let i=0;i<pixels.data.length;i+=4){
    const z=dep.data[i]/255;
    if(pixels.data[i+3]>8 && (layer===2?z>=lo&&z<=hi:z>=lo&&z<hi)){
     image.data[i]=pixels.data[i];image.data[i+1]=pixels.data[i+1];image.data[i+2]=pixels.data[i+2];image.data[i+3]=pixels.data[i+3];
    }
   }
   ctx.putImageData(image,0,0);out.push(canvas);
  }
  return out;
 }
 const textureFromCanvas=canvas=>{const t=new THREE.CanvasTexture(canvas);t.colorSpace=THREE.SRGBColorSpace;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.generateMipmaps=true;return t;};
 async function buildCylinder(c,index){
  const count=Number(c.view_count)||Object.keys(c.views||{}).length||8;
  const angles=count===4?[0,90,180,270]:count===6?[0,60,120,180,240,300]:[0,45,90,135,180,225,270,315];
  const scale=Number(c.scale)||1,dist=Number(c.distance)||5;
  const root=new THREE.Group();root.position.set(dist*Math.sin(rad(Number(c.yaw)||0)),dist*Math.sin(rad(Number(c.pitch)||0)),-dist*Math.cos(rad(Number(c.yaw)||0)));
  const viewGroups=[];
  for(const angle of angles){
   const v=c.views?.[String(angle)];if(!v?.image_path||!v?.depth_path)continue;
   const [photo,depth]=await Promise.all([loadImage(v.image_path),loadImage(v.depth_path)]);
   const canvases=makeLayerCanvases(photo,depth),aspect=photo.naturalWidth/photo.naturalHeight;
   const width=1.6*scale*Math.max(1,aspect),height=1.6*scale*Math.max(1,1/aspect);
   const vg=new THREE.Group();vg.rotation.y=rad(angle);
   const layers=[];
   canvases.forEach((canvas,li)=>{
    const tex=textureFromCanvas(canvas),mat=new THREE.MeshBasicMaterial({map:tex,transparent:true,depthWrite:false,side:THREE.DoubleSide,opacity:1});
    const mesh=new THREE.Mesh(new THREE.PlaneGeometry(width,height,1,1),mat);
    mesh.position.z=(li-1)*.012;mesh.renderOrder=li+1;vg.add(mesh);layers.push(mesh);
   });
   root.add(vg);viewGroups.push({angle,group:vg,layers});
  }
  root.userData.viewGroups=viewGroups;root.userData.title=c.title||('Объект '+(index+1));scene.add(root);objects.push(root);
 }
 const jobs=[];for(const [i,c] of (data.cylinders||[]).entries())jobs.push(buildCylinder(c,i));
 if(data.environment){
  const env=loader.load(data.environment);env.colorSpace=THREE.SRGBColorSpace;
  const sphere=new THREE.Mesh(new THREE.SphereGeometry(50,96,64),new THREE.MeshBasicMaterial({map:env,side:THREE.BackSide,depthWrite:false}));scene.add(sphere);
 }
 await Promise.all(jobs);
 const depthInput=document.querySelector('#depth'),travelInput=document.querySelector('#travel');
 let theta=0,phi=1.42,radius=5,drag=false,lastX=0,lastY=0;
 const canvas=renderer.domElement;
 canvas.addEventListener('pointerdown',e=>{drag=true;lastX=e.clientX;lastY=e.clientY;canvas.setPointerCapture(e.pointerId);});
 canvas.addEventListener('pointermove',e=>{if(!drag)return;const dx=e.clientX-lastX,dy=e.clientY-lastY;lastX=e.clientX;lastY=e.clientY;theta-=dx*.006;phi=clamp(phi+dy*.006,.15,Math.PI-.15);});
 const stop=()=>drag=false;canvas.addEventListener('pointerup',stop);canvas.addEventListener('pointercancel',stop);
 canvas.addEventListener('wheel',e=>{e.preventDefault();radius=clamp(radius+Math.sign(e.deltaY)*.25,2.2,9);},{passive:false});
 const resize=()=>{const w=stage.clientWidth||innerWidth,h=stage.clientHeight||innerHeight;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();};const observer=new ResizeObserver(resize);observer.observe(stage);resize();
 const target=new THREE.Vector3();
 let raf=0;
 const animate=()=>{raf=requestAnimationFrame(animate);
  const travel=Number(travelInput?.value||50)/100,depthAmount=Number(depthInput?.value||35)/100;
  const orbitRadius=radius*(.75+travel*.5);
  camera.position.set(target.x+Math.sin(theta)*Math.sin(phi)*orbitRadius,target.y+Math.cos(phi)*orbitRadius,target.z+Math.cos(theta)*Math.sin(phi)*orbitRadius);camera.lookAt(target);
  for(const obj of objects){
   const localTheta=((theta%(Math.PI*2))+Math.PI*2)%(Math.PI*2),views=obj.userData.viewGroups;
   if(!views.length)continue;
   let best=views[0],bestDiff=Infinity;
   for(const v of views){const d=Math.abs(Math.atan2(Math.sin(localTheta-rad(v.angle)),Math.cos(localTheta-rad(v.angle))));if(d<bestDiff){bestDiff=d;best=v;}}
   for(const v of views){const active=v===best;v.group.visible=active;if(active){v.layers.forEach((m,i)=>{m.position.z=(i-1)*(.012+depthAmount*.025);});}}
  }
  renderer.render(scene,camera);
 };
 animate();if(status)status.hidden=true;
 window.addEventListener('pagehide',()=>{cancelAnimationFrame(raf);observer.disconnect();renderer.dispose();scene.traverse(o=>{o.geometry?.dispose();if(o.material){if(Array.isArray(o.material))o.material.forEach(m=>m.dispose());else o.material.dispose();}});});
}