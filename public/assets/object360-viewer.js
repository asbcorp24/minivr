import * as THREE from '/assets/vendor/three/three.module.js';

const stage=document.querySelector('#stage');
if(stage){
 const data=JSON.parse(stage.dataset.object||'{}');
 const status=document.querySelector('#status');
 const renderer=new THREE.WebGLRenderer({antialias:true,alpha:false,powerPreference:'high-performance'});
 renderer.setPixelRatio(Math.min(devicePixelRatio||1,2));
 renderer.outputColorSpace=THREE.SRGBColorSpace;
 stage.appendChild(renderer.domElement);
 const scene=new THREE.Scene();
 const camera=new THREE.PerspectiveCamera(68,1,.01,100);
 const loader=new THREE.TextureLoader();
 let environment=null;
 const environmentUrl=data.environment;
 if(environmentUrl){
  environment=loader.load(environmentUrl,()=>{if(status)status.hidden=true;},undefined,e=>{if(status)status.textContent='Не удалось загрузить панораму окружения';});
  environment.colorSpace=THREE.SRGBColorSpace;
  const sphere=new THREE.Mesh(new THREE.SphereGeometry(45,96,64),new THREE.MeshBasicMaterial({map:environment,side:THREE.BackSide,depthWrite:false}));
  sphere.frustumCulled=false;scene.add(sphere);
 }else if(status){status.textContent='Для объекта не загружена панорама окружения';}
 const objectRoot=new THREE.Group();scene.add(objectRoot);
 const specs=[
  ['front',[0,0,1],[0,0,0]],['back',[0,0,-1],[0,Math.PI,0]],
  ['right',[1,0,0],[0,Math.PI/2,0]],['left',[-1,0,0],[0,-Math.PI/2,0]],
  ['top',[0,1,0],[-Math.PI/2,0,0]],['bottom',[0,-1,0],[Math.PI/2,0,0]]
 ];
 const loaded=[];
 const makeDepthMaterial=(imageTexture,depthTexture)=>{
  const geometry=new THREE.PlaneGeometry(1.15,1.15,96,96);
  const material=new THREE.ShaderMaterial({
   uniforms:{photo:{value:imageTexture},depthMap:{value:depthTexture},depthAmount:{value:.22},opacity:{value:1}},
   vertexShader:`varying vec2 vUv;uniform sampler2D depthMap;uniform float depthAmount;
    void main(){vUv=uv;vec3 p=position;float d=texture2D(depthMap,uv).r;p.z+=(d-.5)*depthAmount;gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.0);}`,
   fragmentShader:`varying vec2 vUv;uniform sampler2D photo;uniform float opacity;
    void main(){vec4 c=texture2D(photo,vUv);gl_FragColor=vec4(c.rgb,c.a*opacity);}`,
   transparent:true,side:THREE.DoubleSide,depthWrite:true
  });
  return new THREE.Mesh(geometry,material);
 };
 for(const [key,normal,rotation] of specs){
  const view=data.views?.[key];if(!view)continue;
  const photo=loader.load(view.image_path);photo.colorSpace=THREE.SRGBColorSpace;
  const depth=loader.load(view.depth_path);
  const panel=makeDepthMaterial(photo,depth);
  panel.position.set(normal[0]*.59,normal[1]*.59,normal[2]*.59);
  panel.rotation.set(rotation[0],rotation[1],rotation[2]);
  objectRoot.add(panel);loaded.push(panel);
 }
 // A subtle central axis marker helps orient the object while retaining the photo surfaces.
 const light=new THREE.HemisphereLight(0xd7f2ff,0x182536,1.1);scene.add(light);
 let theta=0,phi=Math.PI/2,radius=3.2,targetTheta=0,targetPhi=Math.PI/2,targetRadius=3.2;
 const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
 const setView=(key)=>{
  const map={front:[0,Math.PI/2],back:[Math.PI,Math.PI/2],left:[-Math.PI/2,Math.PI/2],right:[Math.PI/2,Math.PI/2],top:[0,.12],bottom:[0,Math.PI-.12]};
  if(map[key]){targetTheta=map[key][0];targetPhi=map[key][1];document.querySelectorAll('[data-view]').forEach(b=>b.classList.toggle('active',b.dataset.view===key));}
 };
 document.querySelectorAll('[data-view]').forEach(b=>b.addEventListener('click',()=>setView(b.dataset.view)));
 document.querySelector('#reset')?.addEventListener('click',()=>{targetTheta=0;targetPhi=Math.PI/2;targetRadius=3.2;});
 let dragging=false,lastX=0,lastY=0;
 renderer.domElement.addEventListener('pointerdown',e=>{dragging=true;lastX=e.clientX;lastY=e.clientY;renderer.domElement.setPointerCapture(e.pointerId);});
 renderer.domElement.addEventListener('pointermove',e=>{if(!dragging)return;const dx=e.clientX-lastX,dy=e.clientY-lastY;lastX=e.clientX;lastY=e.clientY;targetTheta-=dx*.006;targetPhi=clamp(targetPhi+dy*.006,.08,Math.PI-.08);});
 const stop=()=>{dragging=false;};renderer.domElement.addEventListener('pointerup',stop);renderer.domElement.addEventListener('pointercancel',stop);
 renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();targetRadius=clamp(targetRadius+Math.sign(e.deltaY)*.22,1.7,7);},{passive:false});
 renderer.domElement.addEventListener('dblclick',()=>{targetTheta=0;targetPhi=Math.PI/2;targetRadius=3.2;});
 const resize=()=>{const w=stage.clientWidth||innerWidth,h=stage.clientHeight||innerHeight;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();};
 new ResizeObserver(resize).observe(stage);resize();
 const clock=new THREE.Clock();
 const animate=()=>{
  requestAnimationFrame(animate);
  theta+=(targetTheta-theta)*.12;phi+=(targetPhi-phi)*.12;radius+=(targetRadius-radius)*.12;
  camera.position.set(radius*Math.sin(phi)*Math.sin(theta),radius*Math.cos(phi),radius*Math.sin(phi)*Math.cos(theta));
  camera.lookAt(0,0,0);
  // Keep the equirectangular world centered on the viewer: it behaves like a true 360° panorama,
  // while the six depth-photo surfaces remain at the center as the object being inspected.
  if(environment)scene.children[0].position.copy(camera.position);
  renderer.render(scene,camera);
 };
 animate();
 window.addEventListener('pagehide',()=>{renderer.dispose();environment?.dispose();loaded.forEach(p=>{p.geometry.dispose();p.material.dispose();});});
}