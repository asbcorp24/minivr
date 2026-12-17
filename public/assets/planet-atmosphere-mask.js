// Shared CPU-generated alpha texture; rebuilt only when settings change.
export function atmospherePoints(points){
 const out=[];
 for(const p of Array.isArray(points)?points.slice(0,80):[]){
  if(!Array.isArray(p)||p.length!==2||!p.every(Number.isFinite))continue;
  let x=p[0];if(out.length){const prev=out[out.length-1][0];x=prev+((x-prev+540)%360+360)%360-180;}
  out.push([x,Math.max(-90,Math.min(90,p[1]))]);
 }
 return out;
}
export function atmosphereMask(points,settings={},width=1024,height=512){
 const p=atmospherePoints(points);
 const cv=document.createElement('canvas');cv.width=width;cv.height=height;
 if(p.length<3)return cv;
 const ctx=cv.getContext('2d');
 const clamp=(v,d)=>Math.max(0,Math.min(1,Number(v??d)/100));
 const opacity=clamp(settings.planetAtmosphereOpacity,75),strength=clamp(settings.planetAtmosphereIntensity,65);
 const surface=clamp(settings.planetAtmosphereSurface,35),glow=clamp(settings.planetAtmosphereGlow,65);
 const radius=Math.max(.2,Math.min(18,Number(settings.planetAtmosphereThickness)||3))*width/360;
 const colors={earth:'#55bfff',mars:'#ff7448',venus:'#f4c36d',jupiter:'#d99a65',saturn:'#e4c27e',uranus:'#75dfe5',neptune:'#548bff',star:'#ffbd63'};
 const color=colors[settings.planetAtmosphereType]||colors.earth;
 const shape=document.createElement('canvas');shape.width=width*3;shape.height=height;
 const s=shape.getContext('2d');s.fillStyle=color;s.strokeStyle=color;s.lineJoin='round';s.lineCap='round';
 const base=Math.floor((p[0][0]+180)/360)*360;
 const path=()=>{s.beginPath();for(let shift=-2;shift<=3;shift++){p.forEach(([x,y],i)=>{const a=(x-base+180)/360*width+shift*width,b=(90-y)/180*height;i?s.lineTo(a,b):s.moveTo(a,b)});s.closePath()}};
 // Soft external envelope, stronger limb and independent translucent surface.
 path();s.filter='blur('+Math.max(.5,radius*.48)+'px)';s.globalAlpha=opacity*strength*glow*.65;s.lineWidth=radius*1.6;s.stroke();
 s.filter='blur('+Math.max(.4,radius*.12)+'px)';s.globalAlpha=opacity*strength*.48;s.lineWidth=Math.max(1,radius*.25);s.stroke();
 s.filter='none';s.globalAlpha=opacity*strength*surface;s.fill();
 ctx.drawImage(shape,width,0,width,height,0,0,width,height);
 return cv;
}
