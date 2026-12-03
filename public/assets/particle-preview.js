import * as THREE from '/assets/vendor/three/three.module.js';
import {createPanoramaEffects} from './panorama-effects.js?v=4';
export function createParticlePreview(host){
 const renderer=new THREE.WebGLRenderer({antialias:false,alpha:false,powerPreference:'low-power'});
 renderer.setPixelRatio(1);renderer.setClearColor(0x080b14);
 host.replaceChildren(renderer.domElement);renderer.domElement.style.cssText='width:100%;height:100%;display:block';
 const scene=new THREE.Scene(),camera=new THREE.PerspectiveCamera(75,1,.1,1100);
 let system=null,frame=0,last=0,disposed=false,visible=true;
 const resize=()=>{const w=Math.max(1,host.clientWidth),h=Math.max(1,host.clientHeight);renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix()};
 const observer=new ResizeObserver(resize);observer.observe(host);resize();
 const visibility=new IntersectionObserver(entries=>{visible=entries[0]?.isIntersecting??false});visibility.observe(host);
 function tick(time){if(disposed)return;frame=requestAnimationFrame(tick);if(!visible||document.hidden||time-last<33)return;last=time;system?.update(time,camera);renderer.render(scene,camera)}
 frame=requestAnimationFrame(tick);
 return {setEmitter(row){system?.dispose();system=null;
 const legacy=row.type.startsWith('legacy-');const yaw=Number(legacy?(row.fireworksYaw||0):row.yaw||0)*Math.PI/180,pitch=Number(row.pitch||0)*Math.PI/180;
 camera.lookAt(Math.cos(pitch)*Math.cos(yaw),Math.sin(pitch),Math.cos(pitch)*Math.sin(yaw));
 system=createPanoramaEffects(scene,{unifiedParticles:true,particles:'none',particleEmitters:[row]});},
 dispose(){if(disposed)return;disposed=true;cancelAnimationFrame(frame);observer.disconnect();visibility.disconnect();system?.dispose();renderer.dispose();renderer.forceContextLoss();renderer.domElement.remove();}};
}
