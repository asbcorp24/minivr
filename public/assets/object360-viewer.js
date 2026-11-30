import * as THREE from '/assets/vendor/three/three.module.js';

const stage=document.querySelector('#stage');
if(stage){
 const data=JSON.parse(stage.dataset.object||'{}');
 const status=document.querySelector('#status');
 const renderer=new THREE.WebGLRenderer({antialias:true,alpha:false,powerPreference:'high-performance'});
 renderer.setPixelRatio(Math.min(devicePixelRatio||1,1.75));
 renderer.outputColorSpace=THREE.SRGBColorSpace;
 stage.appendChild(renderer.domElement);
 const scene=new THREE.Scene();
 const camera=new THREE.PerspectiveCamera(68,1,.01,100);
 camera.position.set(0,0,3.2);camera.lookAt(0,0,0);
 const loader=new THREE.TextureLoader();
 const setTexture=(texture)=>{texture.colorSpace=THREE.SRGBColorSpace;texture.minFilter=THREE.LinearMipmapLinearFilter;texture.magFilter=THREE.LinearFilter;texture.generateMipmaps=true;};
 let environment=null;
 if(data.environment){
  environment=loader.load(data.environment,()=>{if(status)status.hidden=true;},undefined,()=>{if(status)status.textContent='Не удалось загрузить панораму окружения';});
  setTexture(environment);
  const sphere=new THREE.Mesh(new THREE.SphereGeometry(45,96,64),new THREE.MeshBasicMaterial({map:environment,side:THREE.BackSide,depthWrite:false}));
  sphere.frustumCulled=false;scene.add(sphere);
 }else if(status){status.textContent='Для объекта не загружена панорама окружения';}
 const directionOrder=['front','right','back','left','top','bottom'];
 const labels={front:'Спереди',right:'Справа',back:'Сзади',left:'Слева',top:'Сверху',bottom:'Снизу'};
 const views={};
 let loadedCount=0;
 const required=directionOrder.filter(key=>data.views?.[key]);
 for(const key of required){
  const view=data.views[key];
  views[key]={photo:loader.load(view.image_path,()=>{loadedCount++;if(loadedCount>=required.length&&status)status.hidden=true;}),depth:loader.load(view.depth_path)};
  setTexture(views[key].photo);
 }
 const first=views.front||views[required[0]];
 if(!first){if(status)status.textContent='Нет фотографий объекта';return;}
 const material=new THREE.ShaderMaterial({
  uniforms:{
   photoA:{value:first.photo},photoB:{value:first.photo},
   depthA:{value:first.depth},depthB:{value:first.depth},
   blend:{value:0},depthAmount:{value:.12},transitionSoftness:{value:.5}
  },
  vertexShader:`varying vec2 vUv;uniform sampler2D depthA;uniform sampler2D depthB;uniform float blend;uniform float depthAmount;
   void main(){vUv=uv;float da=texture2D(depthA,uv).r;float db=texture2D(depthB,uv).r;float d=mix(da,db,blend);vec3 p=position;p.z+=(d-.5)*depthAmount;gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.0);}`,
  fragmentShader:`varying vec2 vUv;uniform sampler2D photoA;uniform sampler2D photoB;uniform float blend;uniform float transitionSoftness;
   void main(){vec4 a=texture2D(photoA,vUv);vec4 b=texture2D(photoB,vUv);float t=smoothstep(0.0,1.0,blend);vec4 c=mix(a,b,t);if(c.a<0.01)discard;gl_FragColor=c;}`,
  transparent:true,depthWrite:true,side:THREE.DoubleSide
 });
 const object=new THREE.Mesh(new THREE.PlaneGeometry(1.25,1.25,128,128),material);
 scene.add(object);
 scene.add(new THREE.HemisphereLight(0xd7f2ff,0x182536,1.1));
 const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
 let yaw=0,pitch=0,targetYaw=0,targetPitch=0,depthStrength=.12,transitionSoftness=.5,autoRotate=false,autoSpeed=.22;
 let environmentYaw=0,environmentPitch=0,envDragging=false,envLastX=0,envLastY=0;
 const dirVectors={front:[0,0,1],right:[1,0,0],back:[0,0,-1],left:[-1,0,0],top:[0,1,0],bottom:[0,-1,0]};
 let activeA='',activeB='';
 const updateBlend=()=>{
  const cp=Math.cos(pitch),direction=[Math.sin(yaw)*cp,Math.sin(pitch),Math.cos(yaw)*cp];
  const ranked=required.map(key=>({key,dot:direction[0]*dirVectors[key][0]+direction[1]*dirVectors[key][1]+direction[2]*dirVectors[key][2]})).sort((a,b)=>b.dot-a.dot);
  const a=ranked[0],b=ranked[1]||ranked[0];
  if(a.key!==activeA||b.key!==activeB){
   activeA=a.key;activeB=b.key;
   material.uniforms.photoA.value=views[activeA].photo;material.uniforms.depthA.value=views[activeA].depth;
   material.uniforms.photoB.value=views[activeB].photo;material.uniforms.depthB.value=views[activeB].depth;
   document.querySelectorAll('[data-view]').forEach(button=>button.classList.toggle('active',button.dataset.view===activeA));
  }
  const sum=Math.max(.0001,a.dot+b.dot);
  material.uniforms.blend.value=clamp(b.dot/sum,0,1);
 };
 const setView=(key)=>{
  const vectors={front:[0,0],right:[Math.PI/2,0],back:[Math.PI,0],left:[-Math.PI/2,0],top:[0,Math.PI/2],bottom:[0,-Math.PI/2]};
  if(vectors[key]){targetYaw=vectors[key][0];targetPitch=vectors[key][1];autoRotate=false;const toggle=document.querySelector('#auto-rotate');if(toggle)toggle.classList.remove('active');}
 };
 document.querySelectorAll('[data-view]').forEach(button=>button.addEventListener('click',()=>setView(button.dataset.view)));
 document.querySelector('#reset')?.addEventListener('click',()=>{targetYaw=0;targetPitch=0;environmentYaw=0;environmentPitch=0;});
 document.querySelector('#auto-rotate')?.addEventListener('click',e=>{autoRotate=!autoRotate;e.currentTarget.classList.toggle('active',autoRotate);});
 const depthSlider=document.querySelector('#depth-strength');
 depthSlider?.addEventListener('input',()=>{depthStrength=Number(depthSlider.value)/1000;material.uniforms.depthAmount.value=depthStrength;});
 const softnessSlider=document.querySelector('#transition-softness');
 softnessSlider?.addEventListener('input',()=>{transitionSoftness=Number(softnessSlider.value)/100;material.uniforms.transitionSoftness.value=transitionSoftness;});
 const speedSlider=document.querySelector('#auto-speed');
 speedSlider?.addEventListener('input',()=>{autoSpeed=Number(speedSlider.value)/100;});
 let dragging=false,lastX=0,lastY=0;
 renderer.domElement.addEventListener('pointerdown',e=>{
  if(e.button===2){envDragging=true;envLastX=e.clientX;envLastY=e.clientY;renderer.domElement.setPointerCapture(e.pointerId);return;}
  dragging=true;lastX=e.clientX;lastY=e.clientY;renderer.domElement.setPointerCapture(e.pointerId);
 });
 renderer.domElement.addEventListener('pointermove',e=>{
  if(envDragging){const dx=e.clientX-envLastX,dy=e.clientY-envLastY;envLastX=e.clientX;envLastY=e.clientY;environmentYaw-=dx*.004;environmentPitch=clamp(environmentPitch+dy*.004,-1.45,1.45);return;}
  if(!dragging)return;const dx=e.clientX-lastX,dy=e.clientY-lastY;lastX=e.clientX;lastY=e.clientY;targetYaw-=dx*.008;targetPitch=clamp(targetPitch+dy*.008,-Math.PI/2,Math.PI/2);autoRotate=false;document.querySelector('#auto-rotate')?.classList.remove('active');
 });
 const stop=()=>{dragging=false;envDragging=false;};
 renderer.domElement.addEventListener('pointerup',stop);renderer.domElement.addEventListener('pointercancel',stop);renderer.domElement.addEventListener('contextmenu',e=>e.preventDefault());
 renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();const scale=clamp(camera.position.z+Math.sign(e.deltaY)*.18,2.0,5.5);camera.position.z=scale;},{passive:false});
 renderer.domElement.addEventListener('dblclick',()=>{targetYaw=0;targetPitch=0;camera.position.z=3.2;});
 const resize=()=>{const w=stage.clientWidth||innerWidth,h=stage.clientHeight||innerHeight;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();};
 const observer=new ResizeObserver(resize);observer.observe(stage);resize();
 const clock=new THREE.Clock();
 const animate=()=>{
  requestAnimationFrame(animate);
  const dt=Math.min(clock.getDelta(),.05);
  if(autoRotate)targetYaw-=autoSpeed*dt;
  yaw+=(targetYaw-yaw)*.16;pitch+=(targetPitch-pitch)*.16;
  updateBlend();
  if(environment){const sphere=scene.children[0];sphere.position.copy(camera.position);sphere.rotation.set(environmentPitch,environmentYaw,0);}
  renderer.render(scene,camera);
 };
 animate();
 window.addEventListener('pagehide',()=>{observer.disconnect();renderer.dispose();environment?.dispose();Object.values(views).forEach(v=>{v.photo.dispose();v.depth.dispose();});object.geometry.dispose();material.dispose();});
}