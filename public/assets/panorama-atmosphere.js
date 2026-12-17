import {atmosphereMask} from '/assets/planet-atmosphere-mask.js?v=1';
import * as THREE from '/assets/vendor/three/three.module.js';
/** Additive atmospheric layers. All resources are owned and disposed by this module. */
export function createAtmosphere(scene,settings={}){
 const parts=[],updates=[];const clamp=(v,a,b)=>Math.min(b,Math.max(a,Number(v)||0));
 const makeCloud=(color,alpha,count,radius,baseY,kind)=>{
  const positions=new Float32Array(count*3),phase=new Float32Array(count),size=new Float32Array(count);
  for(let i=0;i<count;i++){const a=Math.random()*Math.PI*2,r=radius*(.35+.65*Math.random());positions[3*i]=Math.cos(a)*r;positions[3*i+1]=baseY+(Math.random()-.5)*8;positions[3*i+2]=Math.sin(a)*r;phase[i]=Math.random()*6.283;size[i]=.6+Math.random()*.9}
  const geo=new THREE.BufferGeometry();geo.setAttribute('position',new THREE.BufferAttribute(positions,3));geo.setAttribute('aPhase',new THREE.BufferAttribute(phase,1));geo.setAttribute('aSize',new THREE.BufferAttribute(size,1));
  const mat=new THREE.ShaderMaterial({uniforms:{uTime:{value:0},uAlpha:{value:alpha},uColor:{value:new THREE.Color(color)},uPixel:{value:Math.min(devicePixelRatio||1,2)}},
   vertexShader:'precision mediump float;attribute float aPhase;attribute float aSize;uniform float uTime;uniform float uPixel;varying float vFade;void main(){vec3 p=position;p.x+=sin(uTime*.16+aPhase)*1.8;p.y+=sin(uTime*.27+aPhase)*.55;vec4 mv=modelViewMatrix*vec4(p,1.);float d=max(1.,-mv.z);vFade=smoothstep(1.,4.,d)*(1.-smoothstep(25.,40.,d));gl_Position=projectionMatrix*mv;gl_PointSize=clamp('+ (kind==='fog'?'160.':'19.') +'*aSize*uPixel*10./d,2.,'+(kind==='fog'?'190.':'25.')+');}',
   fragmentShader:'precision mediump float;uniform vec3 uColor;uniform float uAlpha;uniform float uTime;varying float vFade;void main(){vec2 uv=gl_PointCoord*2.-1.;float d=length(uv);float a=pow(max(0.,1.-smoothstep(.0,1.,d)),'+(kind==='fog'?'2.':'1.5')+');'+(kind==='fireflies'?'a*=.65+.35*sin(uTime*3.+gl_FragCoord.x*.05);':'')+'gl_FragColor=vec4(uColor,a*uAlpha*vFade);}',
   transparent:true,depthWrite:false,depthTest:true,blending:kind==='fireflies'?THREE.AdditiveBlending:THREE.NormalBlending});
  const points=new THREE.Points(geo,mat);points.frustumCulled=false;points.layers.enableAll();scene.add(points);parts.push({object:points,geo,mat});
  updates.push((t,camera)=>{mat.uniforms.uTime.value=t*.001;camera.updateMatrixWorld(true);camera.getWorldPosition(points.position)});
 };
 if(settings.fog){
  // Panorama fog is a continuous, slowly drifting atmospheric veil, not point sprites.
  const density=clamp(settings.fogDensity??40,0,100)/100;
  const height=clamp(settings.fogHeight??0,-10,10);
  const fogGeo=new THREE.SphereGeometry(65,64,32);
  const fogMat=new THREE.ShaderMaterial({
   uniforms:{uTime:{value:0},uDensity:{value:density},uHeight:{value:height}},
   vertexShader:`precision highp float;
    varying vec3 vDir;
    void main(){vDir=normalize(position);gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.0);}`,
   fragmentShader:`precision highp float;
    varying vec3 vDir;uniform float uTime;uniform float uDensity;uniform float uHeight;
    float hash(vec3 p){p=fract(p*.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}
    float noise3(vec3 p){vec3 i=floor(p),f=fract(p);f=f*f*(3.0-2.0*f);
     return mix(mix(mix(hash(i),hash(i+vec3(1,0,0)),f.x),mix(hash(i+vec3(0,1,0)),hash(i+vec3(1,1,0)),f.x),f.y),
                mix(mix(hash(i+vec3(0,0,1)),hash(i+vec3(1,0,1)),f.x),mix(hash(i+vec3(0,1,1)),hash(i+vec3(1,1,1)),f.x),f.y),f.z);}
    void main(){
     vec3 d=normalize(vDir);
     float latitude=asin(clamp(d.y,-1.0,1.0));
     float horizon=uHeight*.018;
     float low=1.0-smoothstep(-.19+horizon,.32+horizon,latitude);
     float ground=smoothstep(-1.3,-.30+horizon,latitude);
     vec3 p=d*5.2+vec3(uTime*.012,0.,uTime*.008);
     float n=noise3(p)*.55+noise3(p*2.15+8.3)*.3+noise3(p*4.2+16.7)*.15;
     float banks=smoothstep(.20,.79,n);
     float alpha=uDensity*(.075+.34*banks)*low*ground;
     alpha*=smoothstep(0.005,.08,uDensity);
     gl_FragColor=vec4(vec3(.78,.84,.87),clamp(alpha,0.,.52));
    }`,
   transparent:true,side:THREE.BackSide,depthWrite:false,depthTest:false,blending:THREE.NormalBlending
  });
  const fogMesh=new THREE.Mesh(fogGeo,fogMat);fogMesh.layers.enableAll();fogMesh.renderOrder=5;scene.add(fogMesh);
  parts.push({object:fogMesh,geo:fogGeo,mat:fogMat});
  updates.push((time,camera)=>{fogMat.uniforms.uTime.value=time*.001;camera.getWorldPosition(fogMesh.position)});
 }
 if(settings.fireflies)makeCloud('#ffdc70',.85,Math.round(clamp(settings.fireflyDensity,0,100)*1.2),12,0,'fireflies');
 let lightning=null;
 if(settings.storm){
  const intensity=clamp(settings.stormIntensity,0,100)/100;
  const flash=new THREE.Mesh(new THREE.SphereGeometry(490,24,12),new THREE.MeshBasicMaterial({color:0xc2ddff,transparent:true,opacity:0,side:THREE.BackSide,depthWrite:false,depthTest:false}));
  flash.layers.enableAll();flash.renderOrder=20;scene.add(flash);parts.push({object:flash,geo:flash.geometry,mat:flash.material});
  let next=3+Math.random()*7,start=-100;
  updates.push((time,camera)=>{const t=time*.001;if(t>next){start=t;next=t+4+Math.random()*11/(intensity+.15)}const dt=t-start;flash.material.opacity=dt>=0&&dt<.36?intensity*(dt<.07?.24:dt<.14?.04:dt<.23?.14:.0):0;camera.updateMatrixWorld(true);camera.getWorldPosition(flash.position)});
 }
 // Low-cost, camera-relative 3D light shafts. No source pixels are blurred
 // or modified, and the effect is only enabled by the existing lightBeams switch.
 if(settings.lightBeams){
  const strength=clamp(settings.beamIntensity??40,0,100)/100;
  const yaw=THREE.MathUtils.degToRad(clamp(settings.sunYaw??0,-180,180));
  const pitch=THREE.MathUtils.degToRad(clamp(settings.sunPitch??35,-90,90));
  const sunDir=new THREE.Vector3(Math.cos(pitch)*Math.cos(yaw),Math.sin(pitch),-Math.cos(pitch)*Math.sin(yaw));
  const beams=new THREE.Group();beams.layers.enableAll();scene.add(beams);
  const beamGeo=new THREE.PlaneGeometry(1,1,1,1);
  const mats=[];
  const mobile=typeof matchMedia==='function'&&matchMedia('(max-width: 767px)').matches;
  const shaftCount=mobile?5:9;
  const viewDirection=new THREE.Vector3();
  // Multiple angled, overlapping translucent planes produce parallax
  // without destructive depth cutouts or screen-space bloom.
  for(let i=0;i<shaftCount;i++){
   const material=new THREE.ShaderMaterial({
    uniforms:{uTime:{value:0},uStrength:{value:strength},uVisibility:{value:1},uSeed:{value:i*2.39996}},
    vertexShader:`precision mediump float;varying vec2 vUv;void main(){vUv=uv;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}`,
    fragmentShader:`precision mediump float;varying vec2 vUv;uniform float uTime;uniform float uStrength;uniform float uVisibility;uniform float uSeed;
     void main(){
      float x=abs(vUv.x-.5)*2.;
      float across=pow(max(0.,1.-x*x),3.);
      float along=smoothstep(0.,.18,vUv.y)*(1.-smoothstep(.7,1.,vUv.y));
      float drift=.84+.16*sin(uTime*.24+uSeed+vUv.y*5.);
      float streak=.78+.22*sin(vUv.x*18.+uSeed*3.+vUv.y*2.);
      float alpha=uStrength*uVisibility*.038*across*along*drift*streak;
      gl_FragColor=vec4(1.,.88,.65,alpha);
     }`,
    transparent:true,depthWrite:false,depthTest:true,side:THREE.DoubleSide,blending:THREE.AdditiveBlending
   });
   const plane=new THREE.Mesh(beamGeo,material);
   const angle=i*2.39996;
   const distance=13+(i%3)*3.5;
   plane.position.copy(sunDir).multiplyScalar(distance);
   plane.position.x+=Math.cos(angle)*4.5;
   plane.position.z+=Math.sin(angle)*4.5;
   plane.position.y-=3.5;
   plane.scale.set(2.4+(i%4)*1.1,19+(i%3)*6,1);
   plane.rotation.y=angle;
   plane.rotation.z=.16*Math.sin(angle);
   plane.renderOrder=6;plane.layers.enableAll();beams.add(plane);mats.push(material);
  }
  updates.push((time,camera)=>{
   camera.getWorldPosition(beams.position);
   camera.getWorldDirection(viewDirection);
   // Fade shafts when looking away from the sun, rather than showing
   // bright streaks in unrelated parts of the panorama.
   const alignment=THREE.MathUtils.clamp(viewDirection.dot(sunDir),-1,1);
   const visibility=THREE.MathUtils.smoothstep(alignment,-.25,.55);
   for(const mat of mats){mat.uniforms.uTime.value=time*.001;mat.uniforms.uVisibility.value=visibility;}
  });
  parts.push({object:beams,geo:beamGeo,mat:{dispose(){for(const mat of mats)mat.dispose()}}});
 }

 // Planetary limb scattering and stellar corona. The selected centre is
 // placed in panorama longitude/latitude; the body itself remains in the
 // source panorama, while this layer adds only its atmospheric envelope.
 if(settings.planetAtmosphere&&Array.isArray(settings.masks?.planet)&&settings.masks.planet.length>=3){
  const texture=new THREE.CanvasTexture(atmosphereMask(settings.masks.planet,settings));
  texture.colorSpace=THREE.SRGBColorSpace;texture.wrapS=THREE.RepeatWrapping;texture.minFilter=THREE.LinearFilter;
  const geometry=new THREE.SphereGeometry(100,96,48);
  const material=new THREE.MeshBasicMaterial({map:texture,side:THREE.BackSide,transparent:true,depthWrite:false,depthTest:false,toneMapped:false});
  const mesh=new THREE.Mesh(geometry,material);mesh.layers.enableAll();mesh.renderOrder=9;scene.add(mesh);
  parts.push({object:mesh,geo:geometry,mat:{dispose(){texture.dispose();material.dispose()}}});
  updates.push((time,camera)=>camera.getWorldPosition(mesh.position));
 }else if(settings.planetAtmosphere&&!settings.planetAtmosphereContour){
  const presets={
   earth:{color:'#55bfff',rim:'#bceeff',gain:1.0,corona:false},
   mars:{color:'#ff7448',rim:'#ffc09a',gain:.92,corona:false},
   venus:{color:'#f4c36d',rim:'#fff0bf',gain:.88,corona:false},
   jupiter:{color:'#d99a65',rim:'#ffe0b0',gain:.78,corona:false},
   saturn:{color:'#e4c27e',rim:'#fff0c5',gain:.82,corona:false},
   uranus:{color:'#75dfe5',rim:'#d1ffff',gain:.86,corona:false},
   neptune:{color:'#548bff',rim:'#b6caff',gain:.92,corona:false},
   star:{color:'#ffbd63',rim:'#fff4d2',gain:1.25,corona:true}
  };
  const preset=presets[settings.planetAtmosphereType]||presets.earth;
  const yaw=THREE.MathUtils.degToRad(clamp(settings.planetAtmosphereYaw??0,-180,180));
  const pitch=THREE.MathUtils.degToRad(clamp(settings.planetAtmospherePitch??20,-90,90));
  const centre=new THREE.Vector3(Math.cos(pitch)*Math.cos(yaw),Math.sin(pitch),-Math.cos(pitch)*Math.sin(yaw)).normalize();
  const radius=THREE.MathUtils.degToRad(clamp(settings.planetAtmosphereRadius??8,.5,45));
  const thickness=THREE.MathUtils.degToRad(clamp(settings.planetAtmosphereThickness??3,.2,18));
  const strength=clamp(settings.planetAtmosphereIntensity??65,0,100)/100*preset.gain;
  const opacity=clamp(settings.planetAtmosphereOpacity??75,0,100)/100;
  const glow=clamp(settings.planetAtmosphereGlow??65,0,100)/100;
  const geometry=new THREE.SphereGeometry(100,96,48);
  const material=new THREE.ShaderMaterial({
   uniforms:{
    uCentre:{value:centre},
    uRadius:{value:radius},
    uThickness:{value:thickness},
    uStrength:{value:strength},
    uOpacity:{value:opacity},
    uGlow:{value:glow},
    uTime:{value:0},
    uColour:{value:new THREE.Color(preset.color)},
    uRim:{value:new THREE.Color(preset.rim)},
    uCorona:{value:preset.corona?1:0}
   },
   vertexShader:`precision highp float;varying vec3 vDirection;void main(){vDirection=normalize(position);gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.0);}`,
   fragmentShader:`precision highp float;
    varying vec3 vDirection;
    uniform vec3 uCentre,uColour,uRim;
    uniform float uRadius,uThickness,uStrength,uOpacity,uGlow,uTime,uCorona;
    void main(){
     float cosine=clamp(dot(normalize(vDirection),normalize(uCentre)),-1.0,1.0);
     float angle=acos(cosine);
     float edge=angle-uRadius;
     float width=max(.0001,uThickness);
     float rim=exp(-pow(edge/(width*.13),2.0));
     float inner=exp(-pow((edge+width*.10)/(width*.30),2.0))*smoothstep(-width*.55,-width*.08,edge);
     float outer=exp(-max(edge,0.0)/(width*(.34+.95*uGlow)))*smoothstep(-width*.18,width*.035,edge);
     float haze=exp(-max(edge,0.0)/(width*(.85+1.8*uGlow)))*smoothstep(-width*.1,width*.16,edge);
     float corona=0.0;
     if(uCorona>.5){
      float azimuth=atan(vDirection.z-uCentre.z,vDirection.x-uCentre.x);
      float rays=.78+.22*sin(azimuth*37.0+sin(azimuth*9.0)*3.0+uTime*.18);
      corona=haze*rays;
     }
     float alpha=(rim*.42+inner*.20+outer*.27+haze*.13*uGlow+corona*.28)*uStrength*uOpacity;
     if(alpha<.001)discard;
     vec3 colour=mix(uColour,uRim,clamp(rim*.82+inner*.18,0.0,1.0));
     if(uCorona>.5)colour=mix(colour,vec3(1.0,.88,.66),clamp(corona*.75,0.0,1.0));
     gl_FragColor=vec4(colour,clamp(alpha,0.0,.82));
    }`,
   side:THREE.BackSide,transparent:true,depthWrite:false,depthTest:false,blending:THREE.AdditiveBlending
  });
  const mesh=new THREE.Mesh(geometry,material);mesh.layers.enableAll();mesh.renderOrder=9;scene.add(mesh);
  parts.push({object:mesh,geo:geometry,mat:material});
  updates.push((time,camera)=>{material.uniforms.uTime.value=time*.001;camera.getWorldPosition(mesh.position)});
 }
 if(settings.sunRays){
  const intensity=clamp(settings.sunIntensity,0,100)/100;
  const sun=new THREE.Sprite(new THREE.SpriteMaterial({color:0xffdfa0,transparent:true,opacity:intensity*.13,depthWrite:false,depthTest:false,blending:THREE.AdditiveBlending}));
  const yaw=THREE.MathUtils.degToRad(clamp(settings.sunYaw,-180,180)),pitch=THREE.MathUtils.degToRad(clamp(settings.sunPitch,-90,90));sun.position.set(280*Math.cos(pitch)*Math.cos(yaw),280*Math.sin(pitch),-280*Math.cos(pitch)*Math.sin(yaw));sun.scale.set(210,210,1);sun.layers.enableAll();scene.add(sun);parts.push({object:sun,geo:null,mat:sun.material});
  updates.push((t)=>{sun.material.opacity=intensity*(.12+.025*Math.sin(t*.0004))});
 }
 return {update(time,camera){for(const fn of updates)fn(time,camera)},dispose(){for(const p of parts){scene.remove(p.object);p.geo?.dispose();p.mat.dispose()}}};
}
