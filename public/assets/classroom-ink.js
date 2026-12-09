// Angular brush strokes are stored independently of screen size, zoom and seam.
export function createClassroomInk({THREE,scene,camera,renderer,send,getScene,getMode}){
 const group=new THREE.Group();group.name='classroom-spherical-ink';scene.add(group);
 const saved=new THREE.Group(),preview=new THREE.Group();group.add(saved,preview);
 let config={enabled:false,color:'#ff4040',width:.5},stroke=null,pointer=null,lastSignature='',lastScene=null;
 const canvas=renderer.domElement,ray=new THREE.Raycaster(),ndc=new THREE.Vector2(),radius=480;
 function clear(target){for(const obj of [...target.children]){target.remove(obj);obj.geometry.dispose();obj.material.dispose();}}
 function direction(p){const yaw=p[0]*Math.PI/180,pitch=p[1]*Math.PI/180;return new THREE.Vector3(Math.cos(pitch)*Math.cos(yaw),Math.sin(pitch),Math.cos(pitch)*Math.sin(yaw));}
 function mesh(target,ink){
  const points=ink.points.map(direction),positions=[],half=ink.width*Math.PI/360;
  const add=(v)=>positions.push(v.x*radius,v.y*radius,v.z*radius);
  // Round discs and short geodesic ribbon segments avoid seam artifacts.
  function disc(p){
   const axis=Math.abs(p.y)>.95?new THREE.Vector3(1,0,0):new THREE.Vector3(0,1,0);
   const u=new THREE.Vector3().crossVectors(p,axis).normalize(),v=new THREE.Vector3().crossVectors(p,u).normalize();
   const edge=a=>p.clone().multiplyScalar(Math.cos(half)).addScaledVector(u,Math.sin(half)*Math.cos(a)).addScaledVector(v,Math.sin(half)*Math.sin(a));
   for(let i=0;i<8;i++){add(p);add(edge(i*Math.PI/4));add(edge((i+1)*Math.PI/4));}
  }
  for(let i=0;i<points.length;i++){
   const a=points[i];disc(a);if(!i)continue;
   const b=points[i-1],angle=a.angleTo(b);if(angle<.00001||angle>Math.PI-.001)continue;
   const axis=new THREE.Vector3().crossVectors(b,a).normalize(),steps=Math.min(180,Math.max(1,Math.ceil(angle/(Math.PI/180))));
   const side=(p,sign)=>p.clone().multiplyScalar(Math.cos(half)).addScaledVector(axis,sign*Math.sin(half));
   for(let j=0;j<steps;j++){
    const p=b.clone().applyAxisAngle(axis,angle*j/steps),q=b.clone().applyAxisAngle(axis,angle*(j+1)/steps);
    const a0=side(p,-1),a1=side(p,1),b0=side(q,-1),b1=side(q,1);
    add(a0);add(a1);add(b0);add(a1);add(b1);add(b0);
   }
  }
  if(!positions.length)return;
  const geometry=new THREE.BufferGeometry();geometry.setAttribute('position',new THREE.Float32BufferAttribute(positions,3));
  const material=new THREE.MeshBasicMaterial({color:ink.color,side:THREE.DoubleSide,transparent:true,opacity:1,depthTest:false,depthWrite:false,toneMapped:false});
  const object=new THREE.Mesh(geometry,material);object.renderOrder=100000;object.frustumCulled=false;object.layers.enableAll();target.add(object);
 }
 function point(e){
  const r=canvas.getBoundingClientRect();if(!r.width||!r.height)return null;
  ndc.set((e.clientX-r.left)/r.width*2-1,1-(e.clientY-r.top)/r.height*2);
  camera.updateMatrixWorld(true);ray.setFromCamera(ndc,camera);
  // Intersect the fixed world sphere, not the screen or moving depth mesh.
  const hit=ray.ray.intersectSphere(new THREE.Sphere(new THREE.Vector3(),radius),new THREE.Vector3());
  if(!hit)return null;hit.normalize();
  return [Math.atan2(hit.z,hit.x)*180/Math.PI,Math.asin(Math.max(-1,Math.min(1,hit.y)))*180/Math.PI].map(n=>Math.round(n*1000)/1000);
 }
 function consume(e){e.preventDefault();e.stopImmediatePropagation();}
 function start(e){
  if(!config.enabled||getMode()!=='desktop'||e.button!==0)return;
  consume(e);const p=point(e);if(!p)return;
  pointer=e.pointerId;stroke={color:config.color,width:config.width,points:[p],scene:getScene()};
  canvas.setPointerCapture?.(pointer);clear(preview);mesh(preview,stroke);
 }
 function move(e){
  if(pointer!==e.pointerId||!stroke)return;consume(e);
  const p=point(e);if(!p)return;const last=stroke.points.at(-1);
  if(direction(last).angleTo(direction(p))<.002||stroke.points.length>=400)return;
  stroke.points.push(p);clear(preview);mesh(preview,stroke);
 }
 function finish(e){
  if(pointer!==e.pointerId||!stroke)return;consume(e);
  const completed=stroke;stroke=null;pointer=null;
  if(canvas.hasPointerCapture?.(e.pointerId))canvas.releasePointerCapture(e.pointerId);
  if(e.type!=='pointercancel'&&completed.scene===getScene())send('ink',{scene:completed.scene,stroke:{color:completed.color,width:completed.width,points:completed.points}});
  // Keep the completed local preview visible until the server acknowledges it.
  if(e.type==='pointercancel')clear(preview);
 }
 // Capture phase prevents the panorama drag and hotspot handlers from consuming ink gestures.
 canvas.addEventListener('pointerdown',start,true);
 canvas.addEventListener('pointermove',move,true);
 canvas.addEventListener('pointerup',finish,true);
 canvas.addEventListener('pointercancel',finish,true);
 function cancel(){if(pointer!==null&&canvas.hasPointerCapture?.(pointer))canvas.releasePointerCapture(pointer);pointer=null;stroke=null;clear(preview);}
 return {
  configure(next){const wasEnabled=config.enabled;config=next;if(wasEnabled&&!next.enabled)cancel();canvas.style.cursor=next.enabled?'crosshair':'';},
  isDrawingEnabled(){return config.enabled;},
  update(sceneId,strokes){
   const signature=JSON.stringify(strokes);
   if(sceneId===lastScene&&signature===lastSignature)return;
   if(sceneId!==lastScene)cancel();
   lastScene=sceneId;lastSignature=signature;clear(saved);if(!stroke)clear(preview);
   for(const ink of strokes)mesh(saved,ink);
  },
  reset(){cancel();clear(saved);lastSignature='';lastScene=null;}
 };
}
