import * as THREE from '/assets/vendor/three/three.module.js';
export function createParticleEmitters(scene,settings){
 const rows=Array.isArray(settings?.particleEmitters)?settings.particleEmitters.slice(0,8):[];
 const clamp=(v,d,a,b)=>Math.max(a,Math.min(b,Number.isFinite(Number(v))?Number(v):d));
 const systems=[];let budget=matchMedia('(max-width:800px)').matches?3000:8000;
 for(const e of rows){if(!e||!budget)continue;const count=Math.min(budget,Math.floor(clamp(e.count,300,1,2000)));budget-=count;
 const radius=clamp(e.radius,12,1,100),speed=clamp(e.speed,1,0,8),size=clamp(e.size,.08,.01,2),chaos=clamp(e.chaos,1,0,4);
 const yaw=clamp(e.yaw,0,-180,180)*Math.PI/180,pitch=clamp(e.pitch,0,-90,90)*Math.PI/180,d=clamp(e.distance,0,0,250);
 const mode=['vortex','plasma'].includes(e.type)?1:['meteor','jet','blood','synapse','cytoplasm'].includes(e.type)?2:e.type==='flight'?3:e.type==='diffusion'?4:e.type==='brownian'?5:0;
 const shape=['bacteria','meteor','jet'].includes(e.type)?1:e.type==='blood'?2:e.type==='virus'?3:0;
 const positions=new Float32Array(count*3),seeds=new Float32Array(count);
 for(let i=0;i<count;i++){const z=Math.random()*2-1,a=Math.random()*Math.PI*2,r=radius*Math.cbrt(Math.random());positions.set([r*Math.sqrt(1-z*z)*Math.cos(a),r*z,r*Math.sqrt(1-z*z)*Math.sin(a)],i*3);seeds[i]=Math.random()}
 const geo=new THREE.BufferGeometry();geo.setAttribute('position',new THREE.BufferAttribute(positions,3));geo.setAttribute('seed',new THREE.BufferAttribute(seeds,1));
 const glow=e.glowEnabled===true?clamp(e.glowIntensity,60,0,100)/100:0;const spread=glow>0?1+clamp(e.glowRadius,17,0,100)/100*(matchMedia('(max-width:800px)').matches?1.5:2.5):1;
 const mat=new THREE.ShaderMaterial({blending:glow>0&&e.glowAdditive===true?THREE.AdditiveBlending:THREE.NormalBlending,transparent:true,depthWrite:false,depthTest:false,uniforms:{glow:{value:glow},spread:{value:spread},glowTint:{value:new THREE.Color(/^#[0-9a-f]{6}$/i.test(e.glowColor)?e.glowColor:'#bc78ff')},pulse:{value:clamp(e.glowPulse,0,0,100)/100},pulseSpeed:{value:clamp(e.glowPulseSpeed,1,0,5)},t:{value:0},radius:{value:radius},speed:{value:speed},size:{value:size},chaos:{value:chaos},mode:{value:mode},shape:{value:shape},tint:{value:new THREE.Color(/^#[0-9a-f]{6}$/i.test(e.color)?e.color:'#a8dfff')},opacity:{value:clamp(e.opacity,.7,0,1)}},vertexShader:`
 attribute float seed;uniform float t,radius,speed,size,chaos,spread;uniform int mode;varying float s;
 void main(){s=seed;vec3 p=position;float a=t*speed;float phase=seed*6.283;
 if(mode==1){float ang=a*.3+phase; p.xz=mat2(cos(ang),-sin(ang),sin(ang),cos(ang))*p.xz;p.y*=.2;}
 else if(mode==2){p.x=mod(p.x+radius+a*2.,2.*radius)-radius;p.yz*=.35;}
 else if(mode==3){p*=1.+mod(a*.15+seed,1.)*2.;}
 else if(mode==4){p*=mod(a*.12+seed,1.);}
 else {float f=mode==5?2.5:.35; p+=chaos*vec3(sin(a*f+phase)+.35*sin(a*7.+phase*3.),cos(a*f*1.7+phase*2.),sin(a*f*.8+phase*4.));}
 vec4 mv=modelViewMatrix*vec4(p,1.);gl_Position=projectionMatrix*mv;gl_PointSize=min(96.,clamp(size*900./max(.2,-mv.z)*(.7+seed),3.,96.)*spread);}
 `,fragmentShader:`
 uniform vec3 tint,glowTint;uniform float opacity,glow,spread,t,pulse,pulseSpeed;uniform int shape;varying float s;
 void main(){vec2 p=gl_PointCoord*2.-1.;if(shape==1)p.y*=2.5;float haloR=length(p);if(haloR>1.)discard;float r=haloR*spread;float alpha=(1.-smoothstep(.65,1.,r))*opacity;float light=.85+.15*(1.-r);if(shape==2)light*=.55+.45*smoothstep(.15,.6,r);if(shape==3)light*=.8+.2*cos(atan(p.y,p.x)*8.);float halo=glow*(1.-smoothstep(0.,1.,haloR))*opacity*(1.-pulse*.5+pulse*.5*sin(t*pulseSpeed*6.283+s*6.283));float total=alpha+halo*(1.-alpha);vec3 rgb=(tint*max(0.,light)*alpha+glowTint*halo*(1.-alpha))/max(total,.0001);gl_FragColor=vec4(rgb,total);}
 `});const points=new THREE.Points(geo,mat);points.position.set(d*Math.cos(pitch)*Math.cos(yaw),d*Math.sin(pitch),d*Math.cos(pitch)*Math.sin(yaw));points.layers.enableAll();points.frustumCulled=false;points.renderOrder=14;scene.add(points);systems.push({points,geo,mat});}
 return {update(time){for(const s of systems)s.mat.uniforms.t.value=time*.001},dispose(){for(const s of systems){scene.remove(s.points);s.geo.dispose();s.mat.dispose()}}};
}