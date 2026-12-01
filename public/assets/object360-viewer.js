import * as THREE from '/assets/vendor/three/three.module.js';

const stage=document.querySelector('#stage');
if(stage){
 const data=JSON.parse(stage.dataset.scene||'{}');
 const status=document.querySelector('#status');
 const renderer=new THREE.WebGLRenderer({antialias:true,alpha:false,powerPreference:'high-performance'});
 renderer.setPixelRatio(Math.min(devicePixelRatio||1,1.75));
 renderer.outputColorSpace=THREE.SRGBColorSpace;
 stage.appendChild(renderer.domElement);

 const scene=new THREE.Scene();
 const camera=new THREE.PerspectiveCamera(72,1,.05,100);
 camera.position.set(0,0,0);
 camera.rotation.order='YXZ';
 const loader=new THREE.TextureLoader();
 const raycaster=new THREE.Raycaster();
 const pointer=new THREE.Vector2();
 const setPhotoTexture=t=>{t.colorSpace=THREE.SRGBColorSpace;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.generateMipmaps=true;};
 const setDepthTexture=t=>{t.colorSpace=THREE.NoColorSpace;t.minFilter=THREE.LinearFilter;t.magFilter=THREE.LinearFilter;t.generateMipmaps=false;};

 let totalLoaded=0,totalExpected=1+(data.cylinders||[]).length*12,failed=false;
 let environmentSphere=null;
 const markLoaded=()=>{totalLoaded++;if(status&&totalLoaded>=totalExpected&&!failed)status.hidden=true;};
 if(data.environment){
  const env=loader.load(data.environment,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Не удалось загрузить панораму окружения';});
  env.colorSpace=THREE.SRGBColorSpace;
  const sphere=new THREE.Mesh(new THREE.SphereGeometry(50,128,96),new THREE.MeshBasicMaterial({map:env,side:THREE.BackSide,depthWrite:false}));
  sphere.frustumCulled=false;
  scene.add(sphere);
  environmentSphere=sphere;
 }else{failed=true;if(status)status.textContent='Не задана панорама окружения';}

 const allAngles=[0,45,90,135,180,225,270,315];
 const objects=[];
 const faceVertexShader=`varying vec2 vUv;uniform sampler2D depthMap;uniform float depthAmount;
 void main(){vUv=uv;float d=texture2D(depthMap,uv).r;vec3 p=position;p.z+=(d-.5)*depthAmount;gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.0);}`;
 const faceFragmentShader=`varying vec2 vUv;uniform sampler2D photoMap;uniform sampler2D depthMap;uniform float parallaxStrength;uniform float viewProgress;
 void main(){float d=texture2D(depthMap,vUv).r;float phase=sin(viewProgress*3.14159265);float shift=(d-.5)*parallaxStrength*phase;vec2 uv=clamp(vUv+vec2(shift,0.0),vec2(.001),vec2(.999));vec4 color=texture2D(photoMap,uv);if(color.a<.02)discard;gl_FragColor=color;}`;
 for(const [index,cylinder] of (data.cylinders||[]).entries()){
  const viewCount=Number(cylinder.view_count)||6,angles=viewCount===4?[0,90,180,270]:viewCount===8?allAngles:[0,60,120,180,240,300],views=cylinder.views||{};
  const viewKeys=angles.map(a=>String(a));
  if(viewKeys.some(d=>!views[d]&&!views[({0:'front',60:'right',120:'back',180:'left',240:'top',300:'bottom'})[d]])){if(status)status.textContent='В объекте «'+(cylinder.title||index+1)+'» отсутствует фотография одного из ракурсов';continue;}
  const group=new THREE.Group();
  group.userData.cylinderId=cylinder.id;group.userData.title=cylinder.title||('Объект '+(index+1));
  group.userData.yaw=0;group.userData.viewCount=viewCount;group.userData.angularVelocity=0;
  const scale=Number(cylinder.scale)||1;
  const faceWidth=1.58*scale,faceHeight=1.58*scale;
  const radius=faceWidth/(2*Math.sin(Math.PI/viewCount));
  for(let i=0;i<viewCount;i++){
   const d=viewKeys[i],legacy=({0:'front',60:'right',120:'back',180:'left',240:'top',300:'bottom'})[d],view=views[d]||views[legacy];
   const photo=loader.load(view.image_path,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Ошибка загрузки фото '+d+'° объекта '+(index+1);});
   const depth=loader.load(view.depth_path,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Ошибка загрузки глубины '+d+'° объекта '+(index+1);});
   setPhotoTexture(photo);setDepthTexture(depth);
   const material=new THREE.ShaderMaterial({uniforms:{photoMap:{value:photo},depthMap:{value:depth},depthAmount:{value:.07},parallaxStrength:{value:.06},viewProgress:{value:0}},vertexShader:faceVertexShader,fragmentShader:faceFragmentShader,transparent:true,depthWrite:true,side:THREE.DoubleSide});
   const geometry=new THREE.PlaneGeometry(faceWidth,faceHeight,64,64);
   const face=new THREE.Mesh(geometry,material);
   const angle=THREE.MathUtils.degToRad(i*360/viewCount);
   face.position.set(Math.sin(angle)*radius,0,Math.cos(angle)*radius);
   face.rotation.y=angle;
   face.userData.faceIndex=i;
   face.userData.parentObject=group;
   group.add(face);
  }
  const yaw=THREE.MathUtils.degToRad(Number(cylinder.yaw)||0);
  const pitch=THREE.MathUtils.degToRad(Number(cylinder.pitch)||0);
  const distance=Number(cylinder.distance)||5;
  group.position.set(distance*Math.sin(yaw)*Math.cos(pitch),distance*Math.sin(pitch),-distance*Math.cos(yaw)*Math.cos(pitch));
  scene.add(group);
  objects.push(group);
 }
 const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
 const sectorSize=Math.PI*2/6;
 let active=null,inertiaObject=null,dragMode='none',lastX=0,lastY=0,lastMoveTime=0,angularVelocity=0;
 let autoRotate=false,autoSpeed=.12;
 const autoButton=document.querySelector('#object360-auto-rotate');
 const autoSpeedInput=document.querySelector('#object360-auto-speed');
 const syncAutoUI=()=>{if(autoButton){autoButton.setAttribute('aria-pressed',String(autoRotate));autoButton.textContent=autoRotate?'Ⅱ Остановить вращение':'▶ Автовращение';autoButton.classList.toggle('active',autoRotate);}};
 autoButton?.addEventListener('click',()=>{autoRotate=!autoRotate;angularVelocity=0;inertiaObject=null;syncAutoUI();});
 autoSpeedInput?.addEventListener('input',()=>{autoSpeed=Number(autoSpeedInput.value)||.12;});
 syncAutoUI();
 function updateObjectView(mesh){
  // Six photos are discrete turntable views. Keep one view stable for most
  // of each 60-degree interval, physically yaw the image plane toward the
  // next camera position, then perform a short crossfade at the hand-off.
  const count=mesh.userData.viewCount||6;
  const step=Math.PI*2/count;
  const angle=((mesh.userData.yaw%(Math.PI*2))+Math.PI*2)%(Math.PI*2);
  // Keep a stable, ordered pair: 0->90->180->270 (or 45-degree steps).
  // The old nearest-sector logic reversed A/B at the midpoint, briefly
  // displaying the previous side and making the object appear to swap sides.
  const sector=angle/step;
  const a=Math.floor(sector)%count;
  const b=(a+1)%count;
  const progress=sector-Math.floor(sector);
  const transitionStart=.985;
  const blend=THREE.MathUtils.smoothstep(progress,transitionStart,1);
  // The photographic plane remains camera-facing; the view sequence itself
  // carries the turntable rotation without mirroring/reversing adjacent sides.
  mesh.userData.planeYaw=0;
  mesh.material.uniforms.viewA.value=a;
  mesh.material.uniforms.viewB.value=b;
  mesh.material.uniforms.viewBlend.value=blend;
  // Small depth-based image shift peaks halfway between two real views and returns to zero at each captured angle.
  mesh.material.uniforms.viewProgress.value=progress;
  mesh.material.uniforms.viewStep.value=step;
 }
 function faceCamera(mesh){mesh.quaternion.copy(camera.quaternion);mesh.rotateY(mesh.userData.planeYaw||0);}
 function pick(e){
  const rect=renderer.domElement.getBoundingClientRect();
  pointer.x=((e.clientX-rect.left)/rect.width)*2-1;
  pointer.y=-((e.clientY-rect.top)/rect.height)*2+1;
  raycaster.setFromCamera(pointer,camera);
  const hit=raycaster.intersectObjects(objects,true)[0]?.object||null;return hit?.userData.parentObject||hit||null;
 }
 renderer.domElement.addEventListener('pointerdown',e=>{
  active=pick(e);dragMode=active?'object':'view';inertiaObject=active;if(active){autoRotate=false;syncAutoUI();}
  lastX=e.clientX;lastY=e.clientY;lastMoveTime=performance.now();angularVelocity=0;
  renderer.domElement.setPointerCapture(e.pointerId);
  renderer.domElement.style.cursor='grabbing';
 });
 renderer.domElement.addEventListener('pointermove',e=>{
  if(dragMode==='none'){renderer.domElement.style.cursor=pick(e)?'grab':'default';return;}
  const dx=e.clientX-lastX,dy=e.clientY-lastY,now=performance.now(),dt=Math.max(.008,(now-lastMoveTime)/1000);
  lastX=e.clientX;lastY=e.clientY;lastMoveTime=now;
  if(dragMode==='object'&&active){
   const delta=dx*.0045;
   active.userData.yaw+=delta;
   angularVelocity=THREE.MathUtils.clamp(delta/dt,-.28,.28);

   updateObjectView(active);
  }else if(dragMode==='view'){
   camera.rotation.y-=dx*.005;
   camera.rotation.x=clamp(camera.rotation.x-dy*.005,-Math.PI/2+.02,Math.PI/2-.02);
  }
 });
 const stop=()=>{active=null;dragMode='none';renderer.domElement.style.cursor='default';};
 renderer.domElement.addEventListener('pointerup',stop);
 renderer.domElement.addEventListener('pointercancel',stop);
 renderer.domElement.addEventListener('contextmenu',e=>e.preventDefault());
 renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();camera.fov=clamp(camera.fov+Math.sign(e.deltaY)*2,35,95);camera.updateProjectionMatrix();},{passive:false});
 const resize=()=>{const w=stage.clientWidth||innerWidth,h=stage.clientHeight||innerHeight;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();};
 const observer=new ResizeObserver(resize);observer.observe(stage);resize();
 let raf=0,previousFrame=performance.now();
 const animate=()=>{
  raf=requestAnimationFrame(animate);
  const now=performance.now(),dt=Math.min(.05,Math.max(0,(now-previousFrame)/1000));previousFrame=now;
  if(autoRotate&&!active){
   const delta=autoSpeed*dt;
   for(const mesh of objects){mesh.userData.yaw+=delta;}

  }
  if(!active&&inertiaObject&&Math.abs(angularVelocity)>.002&&!autoRotate){
   const delta=angularVelocity*dt;
   inertiaObject.userData.yaw+=delta;

   angularVelocity*=Math.exp(-dt*2.8);
  }else if(!active&&Math.abs(angularVelocity)<=.002){angularVelocity=0;inertiaObject=null;}
  for(const mesh of objects){mesh.rotation.y=mesh.userData.yaw;}
  renderer.render(scene,camera);
 };
 animate();
 window.addEventListener('pagehide',()=>{cancelAnimationFrame(raf);observer.disconnect();renderer.dispose();scene.traverse(o=>{if(o.geometry)o.geometry.dispose();if(o.material){if(Array.isArray(o.material))o.material.forEach(m=>m.dispose());else o.material.dispose();}});});
}