import * as THREE from '/assets/vendor/three/three.module.js';

const stage=document.querySelector('#stage');
if(stage){
 const data=JSON.parse(stage.dataset.scene||'{}');
 const status=document.querySelector('#status');
 const renderer=new THREE.WebGLRenderer({antialias:true,alpha:false,powerPreference:'high-performance'});
 renderer.setPixelRatio(Math.min(devicePixelRatio||1,1.75));renderer.outputColorSpace=THREE.SRGBColorSpace;stage.appendChild(renderer.domElement);
 const scene=new THREE.Scene(),camera=new THREE.PerspectiveCamera(72,1,.05,100);
 camera.position.set(0,0,0);camera.rotation.order='YXZ';
 const loader=new THREE.TextureLoader(),raycaster=new THREE.Raycaster(),pointer=new THREE.Vector2();
 const setTexture=t=>{t.colorSpace=THREE.SRGBColorSpace;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.generateMipmaps=true;};
 let totalLoaded=0,totalExpected=1+(data.cylinders||[]).length*12,failed=false;
 let environmentSphere=null;
 const markLoaded=()=>{totalLoaded++;if(status&&totalLoaded>=totalExpected&&!failed)status.hidden=true;};
 if(data.environment){
  const env=loader.load(data.environment,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Не удалось загрузить панораму окружения';});setTexture(env);
  const sphere=new THREE.Mesh(new THREE.SphereGeometry(50,128,96),new THREE.MeshBasicMaterial({map:env,side:THREE.BackSide,depthWrite:false}));
  sphere.frustumCulled=false;scene.add(sphere);environmentSphere=sphere;
 }else{failed=true;if(status)status.textContent='Не задана панорама окружения';}

 const directions=['front','right','back','left','top','bottom'];
 const cylinderMeshes=[];
 const vertexShader=`varying vec2 vUv;uniform float depthAmount;
 uniform sampler2D depth0;uniform sampler2D depth1;uniform sampler2D depth2;uniform sampler2D depth3;uniform sampler2D depth4;uniform sampler2D depth5;
 float readDepth(int i,vec2 uv){if(i==0)return texture2D(depth0,uv).r;if(i==1)return texture2D(depth1,uv).r;if(i==2)return texture2D(depth2,uv).r;if(i==3)return texture2D(depth3,uv).r;if(i==4)return texture2D(depth4,uv).r;return texture2D(depth5,uv).r;}
 void main(){vUv=uv;float sector=vUv.x*6.0;int idx=int(floor(mod(sector,6.0)));float localU=fract(sector);float d=readDepth(idx,vec2(localU,vUv.y));vec3 p=position;vec2 radial=normalize(p.xz);p.xz+=radial*(d-.5)*depthAmount;gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.0);}`;
 const fragmentShader=`varying vec2 vUv;uniform float visibleSector;
 uniform sampler2D photo0;uniform sampler2D photo1;uniform sampler2D photo2;uniform sampler2D photo3;uniform sampler2D photo4;uniform sampler2D photo5;
 vec4 readPhoto(int i,vec2 uv){if(i==0)return texture2D(photo0,uv);if(i==1)return texture2D(photo1,uv);if(i==2)return texture2D(photo2,uv);if(i==3)return texture2D(photo3,uv);if(i==4)return texture2D(photo4,uv);return texture2D(photo5,uv);}
 void main(){float sector=vUv.x*6.0;int idx=int(floor(mod(sector,6.0)));if(float(idx)!=visibleSector)discard;int prev=idx-1;if(prev<0)prev=5;int next=idx+1;if(next>5)next=0;float u=fract(sector);vec2 uv=vec2(u,vUv.y);vec4 current=readPhoto(idx,uv);
 float blendIn=smoothstep(0.0,0.12,u);vec4 before=readPhoto(prev,vec2(.88+u/.12*.12,vUv.y));current=mix(before,current,blendIn);
 float blendOut=1.0-smoothstep(.88,1.0,u);vec4 after=readPhoto(next,vec2((u-.88)/.12,vUv.y));current=mix(after,current,blendOut);
 if(current.a<.015)discard;gl_FragColor=current;}`;

 for(const [index,cylinder] of (data.cylinders||[]).entries()){
  const views=cylinder.views||{};
  if(directions.some(d=>!views[d])){if(status)status.textContent='Цилиндр «'+(cylinder.title||index+1)+'»: отсутствует один из шести ракурсов';continue;}
  const textures={};
  for(const [i,d] of directions.entries()){
   textures['photo'+i]=loader.load(views[d].image_path,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Ошибка загрузки фото '+d+' цилиндра '+(index+1);});
   textures['depth'+i]=loader.load(views[d].depth_path,markLoaded,undefined,()=>{failed=true;if(status)status.textContent='Ошибка загрузки карты глубины '+d+' цилиндра '+(index+1);});
   setTexture(textures['photo'+i]);
  }
  const uniforms={depthAmount:{value:.12},visibleSector:{value:0}};
  for(let i=0;i<6;i++){uniforms['photo'+i]={value:textures['photo'+i]};uniforms['depth'+i]={value:textures['depth'+i]};}
  const material=new THREE.ShaderMaterial({uniforms,vertexShader,fragmentShader,transparent:true,depthWrite:true,side:THREE.DoubleSide});
  const scale=Number(cylinder.scale)||1;
  const geometry=new THREE.CylinderGeometry(1.42*scale,1.42*scale,1.55*scale,384,96,true);
  const mesh=new THREE.Mesh(geometry,material);mesh.userData.cylinderId=cylinder.id;mesh.userData.title=cylinder.title||('Цилиндр '+(index+1));
  const yaw=THREE.MathUtils.degToRad(Number(cylinder.yaw)||0),pitch=THREE.MathUtils.degToRad(Number(cylinder.pitch)||0),distance=Number(cylinder.distance)||5;
  mesh.position.set(distance*Math.sin(yaw)*Math.cos(pitch),distance*Math.sin(pitch),-distance*Math.cos(yaw)*Math.cos(pitch));
  mesh.rotation.y=0;mesh.userData.visibleSectorUniform=uniforms.visibleSector;scene.add(mesh);cylinderMeshes.push(mesh);
 }
 const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
 let active=null,dragMode='none',lastX=0,lastY=0,lastMoveTime=0,angularVelocity=0;
 const sectorSize=Math.PI*2/6;
 const damp=(value,dt)=>value*Math.exp(-dt*1.8);
 function updateVisiblePhoto(mesh){const dx=-mesh.position.x,dz=-mesh.position.z;const angle=Math.atan2(dx,dz)-mesh.rotation.y;const normalized=((angle%(Math.PI*2))+Math.PI*2)%(Math.PI*2);mesh.userData.visibleSectorUniform.value=Math.floor(normalized/sectorSize)%6;}
 function pick(e){const rect=renderer.domElement.getBoundingClientRect();pointer.x=((e.clientX-rect.left)/rect.width)*2-1;pointer.y=-((e.clientY-rect.top)/rect.height)*2+1;raycaster.setFromCamera(pointer,camera);return raycaster.intersectObjects(cylinderMeshes,false)[0]?.object||null;}
 renderer.domElement.addEventListener('pointerdown',e=>{
  active=pick(e);dragMode=active?'cylinder':'view';lastX=e.clientX;lastY=e.clientY;lastMoveTime=performance.now();angularVelocity=0;renderer.domElement.setPointerCapture(e.pointerId);renderer.domElement.style.cursor='grabbing';
 });
 renderer.domElement.addEventListener('pointermove',e=>{
  if(dragMode==='none'){renderer.domElement.style.cursor=pick(e)?'grab':'default';return;}
  const dx=e.clientX-lastX,dy=e.clientY-lastY,now=performance.now(),dt=Math.max(.008,(now-lastMoveTime)/1000);lastX=e.clientX;lastY=e.clientY;lastMoveTime=now;
  if(dragMode==='cylinder'&&active){const delta=dx*.009;active.rotation.y+=delta;active.userData.wasDragged=true;angularVelocity=THREE.MathUtils.clamp(delta/dt,-.48,.48);if(environmentSphere)environmentSphere.rotation.y+=delta*.42;}
  else if(dragMode==='view'){camera.rotation.y-=dx*.005;camera.rotation.x=clamp(camera.rotation.x-dy*.005,-Math.PI/2+.02,Math.PI/2-.02);}
 });
 const stop=()=>{active=null;dragMode='none';renderer.domElement.style.cursor='default';};
 renderer.domElement.addEventListener('pointerup',stop);renderer.domElement.addEventListener('pointercancel',stop);renderer.domElement.addEventListener('contextmenu',e=>e.preventDefault());
 renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();camera.fov=clamp(camera.fov+Math.sign(e.deltaY)*2,35,95);camera.updateProjectionMatrix();},{passive:false});
 const resize=()=>{const w=stage.clientWidth||innerWidth,h=stage.clientHeight||innerHeight;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();};
 const observer=new ResizeObserver(resize);observer.observe(stage);resize();
 let raf=0;let previousFrame=performance.now();
 const animate=()=>{raf=requestAnimationFrame(animate);const now=performance.now(),dt=Math.min(.05,Math.max(0,(now-previousFrame)/1000));previousFrame=now;if(!active&&Math.abs(angularVelocity)>.002){const delta=angularVelocity*dt;for(const mesh of cylinderMeshes)if(mesh.userData.wasDragged)mesh.rotation.y+=delta;if(environmentSphere)environmentSphere.rotation.y+=delta*.42;angularVelocity=damp(angularVelocity,dt);}for(const mesh of cylinderMeshes)updateVisiblePhoto(mesh);renderer.render(scene,camera);};animate();
 window.addEventListener('pagehide',()=>{cancelAnimationFrame(raf);observer.disconnect();renderer.dispose();scene.traverse(o=>{if(o.geometry)o.geometry.dispose();if(o.material){if(Array.isArray(o.material))o.material.forEach(m=>m.dispose());else o.material.dispose();}});});
}