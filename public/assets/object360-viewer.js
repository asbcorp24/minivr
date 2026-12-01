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

 const allAngles=[0,45,90,135,180,225,270,315];
 const legacyNames={0:'front',60:'right',120:'back',180:'left',240:'top',300:'bottom'};
 const expectedViews=(data.cylinders||[]).reduce((sum,cylinder)=>sum+Object.values(cylinder.views||{}).reduce((n,v)=>n+(v&&v.image_path?1:0)+(v&&v.depth_path?1:0),0),0);
 let totalLoaded=0,totalExpected=(data.environment?1:0)+expectedViews,failed=false;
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

 const objects=[];
 const neutralDepth=new THREE.DataTexture(new Uint8Array([128,128,128,255]),1,1,THREE.RGBAFormat);neutralDepth.needsUpdate=true;setDepthTexture(neutralDepth);
 const faceVertexShader=`varying vec2 vUv;uniform sampler2D depthMap;uniform float depthAmount;
 void main(){vUv=uv;float d=texture2D(depthMap,uv).r;vec3 p=position;p.z+=(d-.5)*depthAmount;gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.0);}`;
 const faceFragmentShader=`varying vec2 vUv;uniform sampler2D photoMap;uniform sampler2D depthMap;uniform float parallaxStrength;uniform float viewProgress;
 void main(){float d=texture2D(depthMap,vUv).r;float phase=sin(viewProgress*6.2831853);float shift=(d-.5)*parallaxStrength*phase;vec2 uv=clamp(vUv+vec2(shift,0.0),vec2(.001),vec2(.999));vec4 color=texture2D(photoMap,uv);if(color.a<0.18){uv=vUv;color=texture2D(photoMap,uv);}if(color.a<0.12)discard;gl_FragColor=color;}`;
 console.info('[Object360 viewer] scene payload', {sceneId:data.id,cylinderCount:(data.cylinders||[]).length,environment:data.environment});
for(const [index,cylinder] of (data.cylinders||[]).entries()){
 console.info('[Object360 viewer] cylinder data', {index,id:cylinder.id,title:cylinder.title,viewCount:cylinder.view_count,position:{yaw:cylinder.yaw,pitch:cylinder.pitch,distance:cylinder.distance,scale:cylinder.scale},views:Object.entries(cylinder.views||{}).map(([angle,v])=>({angle,image:!!v?.image_path,depth:!!v?.depth_path,imagePath:v?.image_path,depthPath:v?.depth_path}))});
  const configuredCount=Number(cylinder.view_count)||6,configuredAngles=configuredCount===4?[0,90,180,270]:configuredCount===8?allAngles:[0,60,120,180,240,300],views=cylinder.views||{};
  let selected=configuredAngles.map(a=>({angle:a,view:views[String(a)]||views[legacyNames[a]]})).filter(x=>x.view&&x.view.image_path);
  if(!selected.length)selected=Object.entries(views).map(([key,view])=>({angle:Number(key),view})).filter(x=>Number.isFinite(x.angle)&&x.view?.image_path).sort((a,b)=>a.angle-b.angle);
  if(!selected.length){if(status)status.textContent='В объекте «'+(cylinder.title||index+1)+'» нет загруженных фотографий';continue;}
  const viewCount=selected.length;
  const group=new THREE.Group();
  group.userData.cylinderId=cylinder.id;group.userData.title=cylinder.title||('Объект '+(index+1));
  group.userData.yaw=0;group.userData.viewCount=viewCount;group.userData.angularVelocity=0;group.userData.viewMaterials=[];
  const scale=Number(cylinder.scale)||1,firstView=selected[0].view,photoAspect=(Number(firstView.width)>0&&Number(firstView.height)>0)?Number(firstView.width)/Number(firstView.height):1,faceWidth=1.58*scale*Math.max(1,photoAspect),faceHeight=1.58*scale*Math.max(1,1/photoAspect);
  const photoTextures=[],depthTextures=[];
  for(const item of selected){
   const photo=loader.load(item.view.image_path,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Ошибка загрузки фото '+item.angle+'° объекта '+(index+1);});
   const depth=item.view.depth_path?loader.load(item.view.depth_path,markLoaded,undefined,()=>{if(status)status.textContent='Не удалось загрузить карту глубины '+item.angle+'°; используется нейтральная глубина';}):neutralDepth;
   setPhotoTexture(photo);if(depth!==neutralDepth)setDepthTexture(depth);photoTextures.push(photo);depthTextures.push(depth);
  }
  const material=new THREE.ShaderMaterial({uniforms:{photoMap:{value:photoTextures[0]},depthMap:{value:depthTextures[0]},depthAmount:{value:.025},parallaxStrength:{value:0},viewProgress:{value:0}},vertexShader:faceVertexShader,fragmentShader:faceFragmentShader,transparent:true,depthWrite:true,side:THREE.DoubleSide});
  const face=new THREE.Mesh(new THREE.PlaneGeometry(faceWidth,faceHeight,64,64),material);
  face.userData.parentObject=group;group.add(face);
  group.userData.photoTextures=photoTextures;group.userData.depthTextures=depthTextures;
  const placementYaw=THREE.MathUtils.degToRad(Number(cylinder.yaw)||0),pitch=THREE.MathUtils.degToRad(Number(cylinder.pitch)||0),distance=Number(cylinder.distance)||5;
  group.position.set(distance*Math.sin(placementYaw)*Math.cos(pitch),distance*Math.sin(pitch),-distance*Math.cos(placementYaw)*Math.cos(pitch));
  const syncObjectView=()=>{
   const turn=((group.userData.yaw%(Math.PI*2))+Math.PI*2)%(Math.PI*2);let index=0,best=Infinity;
   selected.forEach((item,i)=>{const a=THREE.MathUtils.degToRad(item.angle),d=Math.abs(Math.atan2(Math.sin(turn-a),Math.cos(turn-a)));if(d<best){best=d;index=i;}});
   material.uniforms.photoMap.value=photoTextures[index];material.uniforms.depthMap.value=depthTextures[index];material.uniforms.viewProgress.value=0;
   face.rotation.y=group.userData.yaw-placementYaw;
  };
  group.userData.syncObjectView=syncObjectView;
  group.userData.applyLivePlacement=(p)=>{
   const yaw=THREE.MathUtils.degToRad(Number(p.yaw)||0),pitch=THREE.MathUtils.degToRad(Number(p.pitch)||0),distance=Number(p.distance)||5;
   group.position.set(distance*Math.sin(yaw)*Math.cos(pitch),distance*Math.sin(pitch),-distance*Math.cos(yaw)*Math.cos(pitch));
   const initialScale=Number(cylinder.scale)||1,nextScale=Number(p.scale)||1;group.scale.setScalar(nextScale/initialScale);
   face.rotation.y=group.userData.yaw-yaw;
  };
  syncObjectView();
  scene.add(group);objects.push(group);console.info('[Object360 viewer] cylinder mesh created',{id:group.userData.cylinderId,selectedAngles:selected.map(v=>v.angle),position:group.position.toArray(),scale:group.scale.toArray(),faceWidth,faceHeight});
 }
 window.addEventListener('message',(event)=>{
  if(event.origin!==location.origin||event.data?.type!=='object360:live-placement')return;
  const p=event.data.placement||{},target=objects.find(o=>String(o.userData.cylinderId)===String(p.id));
  console.debug('[Object360 viewer] live placement received',{placement:p,found:!!target,knownIds:objects.map(o=>o.userData.cylinderId)});
  if(target?.userData.applyLivePlacement){target.userData.applyLivePlacement(p);console.debug('[Object360 viewer] live placement applied',{id:p.id,position:target.position.toArray(),scale:target.scale.toArray()});}else console.warn('[Object360 viewer] cylinder not found for live placement',p.id);
 });
 if(window.parent!==window){console.info('[Object360 viewer] posting viewer-ready');window.parent.postMessage({type:'object360:viewer-ready'},location.origin);}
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

   active.rotation.y=-active.userData.yaw;active.userData.syncObjectView();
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
  for(const mesh of objects){mesh.rotation.y=-mesh.userData.yaw;mesh.userData.syncObjectView();}
  renderer.render(scene,camera);
 };
 animate();
 window.addEventListener('pagehide',()=>{cancelAnimationFrame(raf);observer.disconnect();renderer.dispose();scene.traverse(o=>{if(o.geometry)o.geometry.dispose();if(o.material){if(Array.isArray(o.material))o.material.forEach(m=>m.dispose());else o.material.dispose();}});});
}