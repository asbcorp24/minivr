export function createEducationStereo({THREE,scene,camera,renderer}){
 const group=new THREE.Group();group.visible=false;scene.add(group);
 const targets=[],ray=new THREE.Raycaster(),origin=new THREE.Vector3(),dir=new THREE.Vector3(),q=new THREE.Quaternion();
 let focus=null,since=0,latched=false,enabled=false;
 const ring=new THREE.Mesh(new THREE.RingGeometry(.018,.025,48),new THREE.MeshBasicMaterial({color:0x6af4ff,depthTest:false,depthWrite:false,transparent:true,side:THREE.DoubleSide}));
 ring.renderOrder=1002;ring.layers.enableAll();ring.visible=false;scene.add(ring);
 const cam=()=>renderer.xr.isPresenting?renderer.xr.getCamera(camera):camera;
 function pose(){const c=cam();c.updateMatrixWorld(true);c.getWorldPosition(origin);c.getWorldDirection(dir);c.getWorldQuaternion(q)}
 function clear(){for(const m of group.children.slice()){group.remove(m);m.geometry.dispose();m.material.map?.dispose();m.material.dispose()}targets.length=0;focus=null;since=0;latched=false;ring.visible=false}
 function textMesh(text,w,h,x,y,action,color){
  const cv=document.createElement('canvas');cv.width=1024;cv.height=Math.max(80,Math.round(1024*h/w));const ctx=cv.getContext('2d');ctx.fillStyle=color||'#102c3e';ctx.fillRect(0,0,cv.width,cv.height);ctx.strokeStyle='#57a8bd';ctx.lineWidth=5;ctx.strokeRect(3,3,cv.width-6,cv.height-6);
  const size=Math.min(50,Math.floor(cv.height*.42));ctx.font='600 '+size+'px sans-serif';ctx.fillStyle='#fff';ctx.textAlign='center';ctx.textBaseline='middle';
  const lines=[];let line='';for(const word of String(text).split(/\s+/)){const n=line?line+' '+word:word;if(line&&ctx.measureText(n).width>940){lines.push(line);line=word}else line=n}if(line)lines.push(line);
  const lh=size*1.15,max=Math.max(1,Math.floor((cv.height-12)/lh));const shown=lines.slice(0,max);if(lines.length>max)shown[max-1]+='…';shown.forEach((s,i)=>ctx.fillText(s,512,cv.height/2+(i-(shown.length-1)/2)*lh,950));
  const map=new THREE.CanvasTexture(cv);map.colorSpace=THREE.SRGBColorSpace;
  const m=new THREE.Mesh(new THREE.PlaneGeometry(w,h),new THREE.MeshBasicMaterial({map,depthTest:false,depthWrite:false,side:THREE.DoubleSide}));m.position.set(x,y,0);m.renderOrder=1000;m.layers.enableAll();group.add(m);if(action){m.userData.action=action;targets.push(m)}return m;
 }
 function show(title,buttons=[],color,anchor=true,compact=false){clear();enabled=true;group.visible=true;if(anchor){pose();group.position.copy(origin).addScaledVector(dir,2.8);group.quaternion.copy(q)}
  if(compact){
   // Slim header: title and small gaze-selectable icons share one row.
   textMesh(title,1.36,.30,-.17,.72,null,color);
   buttons.slice(0,2).forEach((b,i)=>textMesh(b.text,.24,.24,.66+i*.30,.72,b.action,b.color||'#123b4a'));
  }else{
   textMesh(title,1.8,.42,0,.76,null,color);
   const rows=Math.ceil(buttons.length/2),height=Math.min(.29,1.25/Math.max(rows,1));buttons.forEach((b,i)=>textMesh(b.text,.86,height,(i%2===0?-.46:.46),.46-height/2-Math.floor(i/2)*(height+.045),b.action,b.color));
  }
 }
 function hide(){enabled=false;group.visible=false;clear()}
 function update(now){if(!enabled)return false;pose();ray.set(origin,dir);const hit=ray.intersectObjects(targets,false)[0]?.object||null;
  if(hit!==focus){focus=hit;since=now;latched=false}
  const progress=hit?Math.min(1,Math.max(0,(now-since)/2000)):0;
  ring.position.copy(origin).addScaledVector(dir,1.4);ring.quaternion.copy(q);ring.visible=true;ring.geometry.setDrawRange(0,Math.max(6,Math.floor(progress*48)*6));ring.material.color.setHex(hit?0x6af4ff:0xffffff);
  if(hit&&progress>=1&&!latched){latched=true;hit.userData.action()}
  return true;
 }
 return {show,hide,update,get active(){return enabled},get focused(){return !!focus}};
}
