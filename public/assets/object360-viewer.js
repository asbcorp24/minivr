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
 const setTexture=t=>{t.colorSpace=THREE.SRGBColorSpace;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.generateMipmaps=true;};
 let environment=null,environmentLoaded=!data.environment,loadedCount=0;
 if(data.environment){
  environment=loader.load(data.environment,()=>{environmentLoaded=true;if(status&&loadedCount===6)status.hidden=true;},undefined,()=>{if(status)status.textContent='Не удалось загрузить панораму окружения';});
  setTexture(environment);
  const sphere=new THREE.Mesh(new THREE.SphereGeometry(45,96,64),new THREE.MeshBasicMaterial({map:environment,side:THREE.BackSide,depthWrite:false}));
  sphere.frustumCulled=false;scene.add(sphere);
 }else if(status){status.textContent='Для объекта не загружена панорама окружения';}

 // Legacy database keys are retained for existing records; their new meaning is six azimuths.
 const keys=['front','right','back','left','top','bottom'];
 const angles=[0,60,120,180,240,300];
 const views={};
 for(let i=0;i<6;i++){
  const key=keys[i],view=data.views?.[key];
  if(!view){if(status)status.textContent='Не хватает фотографии ракурса '+angles[i]+'°';return;}
  views[key]={photo:loader.load(view.image_path,()=>{loadedCount++;if(loadedCount===6&&environmentLoaded&&status)status.hidden=true;}),depth:loader.load(view.depth_path)};
  setTexture(views[key].photo);
 }
 const uniforms={depthAmount:{value:.12}};
 for(let i=0;i<6;i++){uniforms['photo'+i]={value:views[keys[i]].photo};uniforms['depth'+i]={value:views[keys[i]].depth};}
 const vertexShader=`varying vec2 vUv;uniform float depthAmount;
 uniform sampler2D depth0;uniform sampler2D depth1;uniform sampler2D depth2;uniform sampler2D depth3;uniform sampler2D depth4;uniform sampler2D depth5;
 float getDepth(int i,vec2 uv){if(i==0)return texture2D(depth0,uv).r;if(i==1)return texture2D(depth1,uv).r;if(i==2)return texture2D(depth2,uv).r;if(i==3)return texture2D(depth3,uv).r;if(i==4)return texture2D(depth4,uv).r;return texture2D(depth5,uv).r;}
 void main(){vUv=uv;float sector=vUv.x*6.0;int idx=int(floor(mod(sector,6.0)));float localU=fract(sector);float sampleU=mix(localU,localU,1.0);float d=getDepth(idx,vec2(sampleU,vUv.y));vec3 p=position;vec2 radial=normalize(p.xz);p.xz+=radial*(d-.5)*depthAmount;gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.0);}`;
 const fragmentShader=`varying vec2 vUv;
 uniform sampler2D photo0;uniform sampler2D photo1;uniform sampler2D photo2;uniform sampler2D photo3;uniform sampler2D photo4;uniform sampler2D photo5;
 vec4 getPhoto(int i,vec2 uv){if(i==0)return texture2D(photo0,uv);if(i==1)return texture2D(photo1,uv);if(i==2)return texture2D(photo2,uv);if(i==3)return texture2D(photo3,uv);if(i==4)return texture2D(photo4,uv);return texture2D(photo5,uv);}
 void main(){float sector=vUv.x*6.0;int idx=int(floor(mod(sector,6.0)));int prev=(idx+5);if(prev>=6)prev-=6;float localU=fract(sector);
 // Blend the previous view's right edge into the next view's left edge at each 60-degree boundary.
 float t=smoothstep(0.0,0.18,localU);vec2 currentUv=vec2(localU,vUv.y);vec2 previousUv=vec2(0.82+localU/0.18*0.18,vUv.y);
 vec4 current=getPhoto(idx,currentUv);vec4 previous=getPhoto(prev,previousUv);vec4 c=mix(previous,current,t);if(c.a<0.01)discard;gl_FragColor=c;}`;
 const material=new THREE.ShaderMaterial({uniforms,vertexShader,fragmentShader,transparent:true,depthWrite:true,side:THREE.DoubleSide});
 const geometry=new THREE.CylinderGeometry(.88,.88,1.85,384,96,true);
 const object=new THREE.Mesh(geometry,material);scene.add(object);
 const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
 let yaw=0,targetYaw=0,depthStrength=.12,autoRotate=false,autoSpeed=.22;
 let environmentYaw=0,environmentPitch=0,envDragging=false,envLastX=0,envLastY=0;
 document.querySelectorAll('[data-view]').forEach(button=>button.addEventListener('click',()=>{
  const angle=Number(button.dataset.angle||0)*Math.PI/180;targetYaw=angle;autoRotate=false;document.querySelector('#auto-rotate')?.classList.remove('active');
 }));
 document.querySelector('#reset')?.addEventListener('click',()=>{targetYaw=0;environmentYaw=0;environmentPitch=0;camera.position.z=3.2;});
 document.querySelector('#auto-rotate')?.addEventListener('click',e=>{autoRotate=!autoRotate;e.currentTarget.classList.toggle('active',autoRotate);});
 const depthSlider=document.querySelector('#depth-strength');
 depthSlider?.addEventListener('input',()=>{depthStrength=Number(depthSlider.value)/1000;material.uniforms.depthAmount.value=depthStrength;});
 const speedSlider=document.querySelector('#auto-speed');
 speedSlider?.addEventListener('input',()=>{autoSpeed=Number(speedSlider.value)/100;});
 let dragging=false,lastX=0;
 renderer.domElement.addEventListener('pointerdown',e=>{
  if(e.button===2){envDragging=true;envLastX=e.clientX;envLastY=e.clientY;renderer.domElement.setPointerCapture(e.pointerId);return;}
  dragging=true;lastX=e.clientX;renderer.domElement.setPointerCapture(e.pointerId);
 });
 renderer.domElement.addEventListener('pointermove',e=>{
  if(envDragging){const dx=e.clientX-envLastX,dy=e.clientY-envLastY;envLastX=e.clientX;envLastY=e.clientY;environmentYaw-=dx*.004;environmentPitch=clamp(environmentPitch+dy*.004,-1.45,1.45);return;}
  if(!dragging)return;const dx=e.clientX-lastX;lastX=e.clientX;targetYaw-=dx*.008;autoRotate=false;document.querySelector('#auto-rotate')?.classList.remove('active');
 });
 const stop=()=>{dragging=false;envDragging=false;};
 renderer.domElement.addEventListener('pointerup',stop);renderer.domElement.addEventListener('pointercancel',stop);renderer.domElement.addEventListener('contextmenu',e=>e.preventDefault());
 renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();camera.position.z=clamp(camera.position.z+Math.sign(e.deltaY)*.18,2.0,5.5);},{passive:false});
 renderer.domElement.addEventListener('dblclick',()=>{targetYaw=0;camera.position.z=3.2;});
 const resize=()=>{const w=stage.clientWidth||innerWidth,h=stage.clientHeight||innerHeight;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();};
 const observer=new ResizeObserver(resize);observer.observe(stage);resize();
 const clock=new THREE.Clock();
 const animate=()=>{requestAnimationFrame(animate);const dt=Math.min(clock.getDelta(),.05);if(autoRotate)targetYaw-=autoSpeed*dt;yaw+=(targetYaw-yaw)*.16;object.rotation.y=yaw;if(environment){const sphere=scene.children[0];sphere.position.copy(camera.position);sphere.rotation.set(environmentPitch,environmentYaw,0);}renderer.render(scene,camera);};
 animate();
 window.addEventListener('pagehide',()=>{observer.disconnect();renderer.dispose();environment?.dispose();Object.values(views).forEach(v=>{v.photo.dispose();v.depth.dispose();});geometry.dispose();material.dispose();});
}