#pragma once
namespace MiniShaders {
inline constexpr const char* baseVertex=R"GLSL(#version 330 core
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID==1)?3.0:-1.0,(gl_VertexID==2)?3.0:-1.0);uv=p;gl_Position=vec4(p,0,1);})GLSL";
inline constexpr const char* baseFragment=R"GLSL(#version 330 core
in vec2 uv;out vec4 color;
uniform sampler2D photo,depthMap,waterMap,foliageMap,tileAtlas,tileLookup;
uniform int hasTiles,layerBackdrop;uniform vec2 tileDimensions;
uniform float depthLevels[12];
uniform float yaw,pitch,scale,aspect,strength,nonlinear,phase,waterAmount,foliageAmount,waterSpeed,foliageSpeed;
uniform float fogAmount,fogHeight,starAmount,dayPhase,beamAmount;uniform int dayEnabled;uniform vec3 sunDirection;
uniform vec3 shift;uniform int projection,stereo,depthMode,hasDepth,hasWater,hasFoliage;
const float PI=3.14159265359;
vec2 spherical(vec3 d){d=normalize(d);return vec2(fract(atan(d.x,d.z)/(2.0*PI)+0.5),0.5-asin(clamp(d.y,-1.0,1.0))/PI);}
vec4 samplePhoto(vec2 q){
 vec4 base=texture(photo,q);if(hasTiles==0)return base;
 vec2 pixel=clamp(q*tileDimensions,vec2(0),tileDimensions-vec2(.001));ivec2 cell=ivec2(floor(pixel/512.0));
 vec4 loc=texelFetch(tileLookup,cell,0);if(loc.a<.5)return base;
 vec2 slot=floor(loc.rg*255.0+.5);vec2 extent=min(vec2(512),tileDimensions-vec2(cell)*512.0);
 vec2 local=clamp(pixel-vec2(cell)*512.0,vec2(.5),extent-vec2(.5));
 vec2 edge=min(local,extent-local);float weight=smoothstep(0.0,2.0,min(edge.x,edge.y));
 return mix(base,texture(tileAtlas,(slot*512.0+local)/4096.0),weight);
}
float radiusAt(vec3 d){vec2 q=spherical(d);float v=texture(depthMap,q).r;v=mix(.5,v,clamp(sin(PI*q.y)*8.0,0.0,1.0));if(depthMode==1){float best=depthLevels[0];for(int i=1;i<12;i++)if(abs(v-depthLevels[i])<abs(v-best))best=depthLevels[i];v=best;}v=mix(v,pow(v,2.2),nonlinear);return mix(26.0,1.0/(1.0/58.0+(1.0/8.0-1.0/58.0)*v),min(1.0,strength*1.55));}
float hash3(vec3 p){p=fract(p*.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}
float noise3(vec3 p){vec3 i=floor(p),f=fract(p);f=f*f*(3.0-2.0*f);return mix(mix(mix(hash3(i),hash3(i+vec3(1,0,0)),f.x),mix(hash3(i+vec3(0,1,0)),hash3(i+vec3(1,1,0)),f.x),f.y),mix(mix(hash3(i+vec3(0,0,1)),hash3(i+vec3(1,0,1)),f.x),mix(hash3(i+vec3(0,1,1)),hash3(i+vec3(1,1,1)),f.x),f.y),f.z);}
void main(){
 vec3 d=normalize(vec3(uv.x*aspect*scale,uv.y*scale,1.0));float c=cos(pitch),s=sin(pitch);d=vec3(d.x,c*d.y+s*d.z,-s*d.y+c*d.z);float cy=cos(yaw),sy=sin(yaw);d=vec3(cy*d.x+sy*d.z,d.y,-sy*d.x+cy*d.z);
 vec3 origin=vec3(cy*shift.x,shift.y,-sy*shift.x)+vec3(sy*cos(pitch),sin(pitch),cy*cos(pitch))*shift.z;
 vec3 hit=d;if(layerBackdrop==1){float t=-dot(origin,d)+sqrt(max(0.,dot(origin,d)*dot(origin,d)+6400.-dot(origin,origin)));hit=normalize(origin+d*t);}
 if(layerBackdrop==0&&hasDepth==1&&depthMode!=0&&strength>0.0&&dot(origin,origin)>0.000001){
  if(depthMode==1){float t=radiusAt(d);for(int i=0;i<4;i++)t=radiusAt(origin+d*t);hit=normalize(origin+d*t);}
  else{float lo=0.0,hi=60.0;float prev=0.0;for(int i=1;i<=48;i++){float t=60.0*float(i)/48.0;vec3 p=origin+d*t;if(length(p)>=radiusAt(p)){lo=prev;hi=t;break;}prev=t;}for(int i=0;i<6;i++){float mid=(lo+hi)*0.5;vec3 p=origin+d*mid;if(length(p)>=radiusAt(p))hi=mid;else lo=mid;}hit=normalize(origin+d*hi);}
 }
 vec2 q=spherical(hit);vec2 maskUv=q;
 if(projection==180){float lon=atan(hit.x,hit.z);if(abs(lon)>PI*.5){color=vec4(0,0,0,1);return;}q.x=lon/PI+.5;}
 if(hasWater==1){float m=smoothstep(.02,.28,texture(waterMap,q).a);float t=phase*waterSpeed;float w=sin(q.y*75.0+t*1.8+sin(q.x*6.0*PI+t)*.7);float r=sin(q.x*52.0*PI+t*2.1)*cos(q.y*145.0-t*1.4);q+=vec2(w*.0025+r*.0008,r*.0013)*m*waterAmount;}
 if(hasFoliage==1){float m=smoothstep(.025,.32,texture(foliageMap,maskUv).a);float t=phase*foliageSpeed;q+=vec2(sin(t*1.3+q.y*34.0+sin(q.x*12.0*PI))*.006+sin(t*.8+q.x*16.0*PI)*.002,cos(t*.8+q.x*16.0*PI)*.003)*m*foliageAmount;}
 q.x=projection==360?fract(q.x):clamp(q.x,0.0,1.0);q.y=clamp(q.y,0.0,1.0);
 if(stereo==1)q.x*=0.5;if(stereo==2)q.y*=0.5;color=samplePhoto(q);
 if(dayEnabled==1){float daylight=smoothstep(-.18,.25,sin((dayPhase-.25)*2.0*PI));color.rgb*=mix(vec3(.28,.38,.58),vec3(1.0),daylight);}
 if(starAmount>0.0&&d.y>.18){vec3 grid=d*240.0;vec3 cell=floor(grid);float h=hash3(cell);float point=1.0-smoothstep(.03,.19,length(fract(grid)-.5));float dark=1.0-smoothstep(.12,.48,dot(color.rgb,vec3(.299,.587,.114)));color.rgb+=vec3(.85,.9,1.0)*point*step(1.0-starAmount*.12,h)*dark*smoothstep(.18,.45,d.y);}
 if(fogAmount>0.0){float lat=asin(clamp(d.y,-1.0,1.0)),h=fogHeight*.018;float band=(1.0-smoothstep(-.19+h,.32+h,lat))*smoothstep(-1.3,-.30+h,lat);vec3 p=d*5.2+vec3(phase*.012,0,phase*.008);float n=noise3(p)*.65+noise3(p*2.15+8.3)*.35;color.rgb=mix(color.rgb,vec3(.78,.84,.87),fogAmount*band*(.075+.34*smoothstep(.2,.79,n)));}
 if(beamAmount>0.0){float glow=pow(max(0.0,dot(d,sunDirection)),20.0);color.rgb=mix(color.rgb,vec3(1.0,.91,.73),glow*beamAmount*.27);}
})GLSL";
inline constexpr const char* particleVertex=R"GLSL(#version 330 core
uniform float yaw,pitch,scale,aspect,phase,speed,wind,pixels;uniform int kind;
out float alpha;out float seed;
float hash(float n){return fract(sin(n*127.1+17.3)*43758.5453);}
void main(){float id=float(gl_VertexID);seed=hash(id+23.0);float t=phase*speed;float a=hash(id+1.0)*6.2831853;float r=4.0+hash(id+2.0)*22.0;
 float vel=kind==1?9.0:kind==6?0.25:kind==7?-1.8:.65;float y=mod(hash(id+3.0)*22.0-t*vel,22.0)-11.0;
 a+=t*(kind==6?.11:.012)*(.5+seed);vec3 p=vec3(sin(a)*r+sin(t*.5+seed*20.0)*wind*.18,y,cos(a)*r);
 float cy=cos(yaw),sy=sin(yaw);p=vec3(cy*p.x-sy*p.z,p.y,sy*p.x+cy*p.z);float c=cos(pitch),s=sin(pitch);p=vec3(p.x,c*p.y-s*p.z,s*p.y+c*p.z);
 alpha=smoothstep(1.0,4.0,p.z);if(p.z<=1.0){gl_Position=vec4(2,2,0,1);gl_PointSize=1;return;}
 gl_Position=vec4(p.x/(scale*aspect),p.y/scale,0,p.z);
 float size=kind==1?32.0:kind==6?29.0:kind==3?18.0:kind==7?13.0:kind==2?9.0:5.0;
 gl_PointSize=clamp(size*pixels*(.65+seed)/p.z,1.0,48.0);
})GLSL";
inline constexpr const char* particleFragment=R"GLSL(#version 330 core
in float alpha;in float seed;out vec4 color;uniform int kind;uniform float opacity,phase;
void main(){vec2 p=gl_PointCoord*2.0-1.0;float r=length(p);float a=1.0-smoothstep(.2,1.0,r);vec3 c=vec3(.9,.95,1);
 if(kind==1){a=(1.0-smoothstep(.035,.16,abs(p.x+p.y*.16)))*(1.0-smoothstep(.5,1.0,abs(p.y)));c=vec3(.74,.85,.97);}
 if(kind==3){a=1.0-smoothstep(.65,.95,length(vec2(p.x*1.65,p.y)));c=mix(vec3(.45,.21,.06),vec3(.95,.65,.18),seed);}
 if(kind==4){c=vec3(1,.83,.32);a*=.5+.5*sin(phase*3.0+seed*40.0);}
 if(kind==5)c=vec3(.85,.76,.58);
 if(kind==6){a=(1.0-smoothstep(.04,.19,abs(p.y-abs(p.x)*(.3+.24*sin(phase*6.0+seed*12.0)))))*(1.0-smoothstep(.6,1.0,abs(p.x)));c=vec3(.12,.15,.18);}
 if(kind==7){a=smoothstep(.55,.78,r)*(1.0-smoothstep(.86,1.0,r));c=vec3(.75,.91,.98);}
 color=vec4(c,a*alpha*opacity);}
)GLSL";
inline constexpr const char* layerVertex=R"GLSL(#version 330 core
layout(location=0)in vec3 position;layout(location=1)in vec2 texCoord;
out vec2 layerUv;out vec3 worldDir;
uniform float yaw,pitch,scale,aspect;uniform vec3 shift;
void main(){float cy=cos(yaw),sy=sin(yaw),c=cos(pitch),s=sin(pitch);
 vec3 origin=vec3(cy*shift.x,shift.y,-sy*shift.x)+vec3(sy*c,s,cy*c)*shift.z;
 vec3 p=position-origin;worldDir=p;layerUv=texCoord;
 p=vec3(cy*p.x-sy*p.z,p.y,sy*p.x+cy*p.z);p=vec3(p.x,c*p.y-s*p.z,s*p.y+c*p.z);
 gl_Position=vec4(p.x/(scale*aspect),p.y/scale,p.z*1.002-.2,p.z);
})GLSL";
inline constexpr const char* layerFragment=R"GLSL(#version 330 core
in vec2 layerUv;in vec3 worldDir;out vec4 color;
uniform sampler2D photo,layerImage,fillMask,waterMap,foliageMap,tileAtlas,tileLookup;
uniform int hasTiles,hasWater,hasFoliage,dayEnabled;uniform vec2 tileDimensions;
uniform float phase,waterAmount,foliageAmount,waterSpeed,foliageSpeed,dayPhase,fogAmount,fogHeight,beamAmount;
uniform vec3 sunDirection;
const float PI=3.14159265359;
vec4 samplePhoto(vec2 q){
 vec4 base=texture(photo,q);if(hasTiles==0)return base;
 vec2 pixel=clamp(q*tileDimensions,vec2(0),tileDimensions-vec2(.001));ivec2 cell=ivec2(floor(pixel/512.0));
 vec4 loc=texelFetch(tileLookup,cell,0);if(loc.a<.5)return base;
 vec2 slot=floor(loc.rg*255.0+.5);vec2 extent=min(vec2(512),tileDimensions-vec2(cell)*512.0);
 vec2 local=clamp(pixel-vec2(cell)*512.0,vec2(.5),extent-vec2(.5));vec2 edge=min(local,extent-local);
 return mix(base,texture(tileAtlas,(slot*512.0+local)/4096.0),smoothstep(0.0,2.0,min(edge.x,edge.y)));
}
void main(){
 vec2 q=layerUv;vec3 d=normalize(worldDir);
 if(hasWater==1){float m=smoothstep(.02,.28,texture(waterMap,q).a);float t=phase*waterSpeed;float w=sin(q.y*75.0+t*1.8+sin(q.x*6.0*PI+t)*.7);float r=sin(q.x*52.0*PI+t*2.1)*cos(q.y*145.0-t*1.4);q+=vec2(w*.0025+r*.0008,r*.0013)*m*waterAmount;}
 if(hasFoliage==1){float m=smoothstep(.025,.32,texture(foliageMap,layerUv).a);float t=phase*foliageSpeed;q+=vec2(sin(t*1.3+q.y*34.0+sin(q.x*12.0*PI))*.006+sin(t*.8+q.x*16.0*PI)*.002,cos(t*.8+q.x*16.0*PI)*.003)*m*foliageAmount;}
 q=vec2(fract(q.x),clamp(q.y,0.,1.));vec4 layer=texture(layerImage,q);if(layer.a<.055)discard;
 color=vec4(mix(samplePhoto(q).rgb,layer.rgb,texture(fillMask,q).r),layer.a);
 if(dayEnabled==1){float daylight=smoothstep(-.18,.25,sin((dayPhase-.25)*2.0*PI));color.rgb*=mix(vec3(.28,.38,.58),vec3(1),daylight);}
 if(fogAmount>0.){float lat=asin(clamp(d.y,-1.,1.)),h=fogHeight*.018;float band=(1.-smoothstep(-.19+h,.32+h,lat))*smoothstep(-1.3,-.30+h,lat);color.rgb=mix(color.rgb,vec3(.78,.84,.87),fogAmount*band*.23);}
 if(beamAmount>0.)color.rgb=mix(color.rgb,vec3(1.,.91,.73),pow(max(0.,dot(d,sunDirection)),20.)*beamAmount*.27);
})GLSL";
}
