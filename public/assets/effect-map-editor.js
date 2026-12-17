import {atmosphereMask,atmospherePoints} from '/assets/planet-atmosphere-mask.js?v=1';
(()=>{'use strict';
const canvas=document.getElementById('effect-map'),form=canvas?.closest('form');if(!canvas||!form)return;
const ctx=canvas.getContext('2d'),mode=document.getElementById('effect-map-mode'),hint=document.getElementById('effect-map-hint');
const directions={river:'riverDirection',waterfall:'waterfallDirection'};
const names={sun:['sunYaw','sunPitch'],moon:['moonYaw','moonPitch'],planet:['planetAtmosphereYaw','planetAtmospherePitch']};
const field=name=>form.elements.namedItem(name);
const number=name=>Number(field(name)?.value)||0;
const set=(name,value)=>{if(field(name)){field(name).value=String(Math.round(value*10)/10);field(name).dispatchEvent(new Event('change',{bubbles:true}))}};
let image=new Image(),loaded=false,dragging=false,anchor=null,previewArrow=null,editingArrow=-1,editingEnd=-1;
const arrowsField=field('effectFlowArrows');let flowArrows={river:[],waterfall:[]};try{const saved=JSON.parse(arrowsField?.value||'{}');for(const kind of ['river','waterfall'])if(Array.isArray(saved[kind]))flowArrows[kind]=saved[kind]}catch(_){}
const saveArrows=()=>{if(arrowsField)arrowsField.value=JSON.stringify(flowArrows)};
const masksField=field('effectMasks'),lampsField=field('effectLamps');
let masks={river:[],waterfall:[],water:[],sky:[],light:[],vegetation:[],bubbles:[],steam:[],floating:[],planet:[]},lamps=[];try{Object.assign(masks,JSON.parse(masksField?.value||'{}'));lamps=JSON.parse(lampsField?.value||'[]')}catch(_){}
const saveLayers=()=>{if(masksField)masksField.value=JSON.stringify(masks);if(lampsField)lampsField.value=JSON.stringify(lamps)};
const current=()=>mode.value.startsWith('mask-')?masks[mode.value.slice(5)]:mode.value==='lamp'?lamps:polygon;
const polygonField=field('waterPolygon');let polygon=[];try{const parsed=JSON.parse(polygonField?.value||'[]');if(Array.isArray(parsed))polygon=parsed.filter(p=>Array.isArray(p)&&p.length===2&&p.every(Number.isFinite)).slice(0,80)}catch(_){}
const savePolygon=()=>{if(polygonField)polygonField.value=JSON.stringify(polygon)};
document.getElementById('effect-map-undo')?.addEventListener('click',()=>{(mode.value.startsWith('direction-')?flowArrows[mode.value.slice(10)]:current()).pop();saveArrows();savePolygon();saveLayers();draw()});
document.getElementById('effect-map-clear')?.addEventListener('click',()=>{if(mode.value.startsWith('direction-'))flowArrows[mode.value.slice(10)]=[];else if(mode.value==='polygon')polygon=[];else if(mode.value==='lamp')lamps=[];else if(mode.value.startsWith('mask-'))masks[mode.value.slice(5)]=[];saveArrows();savePolygon();saveLayers();draw()});

const normalize=(yaw,pitch)=>({x:(yaw+180)/360*canvas.width,y:(90-pitch)/180*canvas.height});
const read=(e)=>{const rect=canvas.getBoundingClientRect(),x=Math.max(0,Math.min(1,(e.clientX-rect.left)/rect.width)),y=Math.max(0,Math.min(1,(e.clientY-rect.top)/rect.height));return {yaw:x*360-180,pitch:90-y*180}};
const marker=(yaw,pitch,color,label,radius=0,innerRadius=0)=>{
 const p=normalize(yaw,pitch);ctx.strokeStyle=color;ctx.fillStyle=color;ctx.lineWidth=2;ctx.beginPath();ctx.arc(p.x,p.y,6,0,Math.PI*2);ctx.fill();ctx.strokeStyle='#10202a';ctx.stroke();
 ctx.font='bold 14px system-ui';ctx.fillStyle='#fff';ctx.fillText(label,Math.min(canvas.width-110,p.x+12),Math.max(18,p.y-10));
 if(radius>0){const ry=radius/180*canvas.height,rx=radius/360*canvas.width;ctx.setLineDash([7,5]);ctx.strokeStyle=color;ctx.lineWidth=2;for(const offset of [-canvas.width,0,canvas.width]){ctx.beginPath();ctx.ellipse(p.x+offset,p.y,rx,ry,0,0,Math.PI*2);ctx.stroke()}if(innerRadius>0){const iry=innerRadius/180*canvas.height,irx=innerRadius/360*canvas.width;ctx.setLineDash([2,4]);ctx.lineWidth=1.5;for(const offset of [-canvas.width,0,canvas.width]){ctx.beginPath();ctx.ellipse(p.x+offset,p.y,irx,iry,0,0,Math.PI*2);ctx.stroke()}}ctx.setLineDash([])}
};
function drawPlanetAtmospherePreview(){
 if(!field('planetAtmosphere')?.checked||masks.planet.length<3)return;
 const settings={};
 for(const name of ['Type','Thickness','Opacity','Intensity','Glow','Surface'])settings['planetAtmosphere'+name]=field('planetAtmosphere'+name)?.value;
 ctx.drawImage(atmosphereMask(masks.planet,settings,canvas.width,canvas.height),0,0);
}
function draw(){
 ctx.clearRect(0,0,canvas.width,canvas.height);ctx.fillStyle='#14232b';ctx.fillRect(0,0,canvas.width,canvas.height);
 if(loaded)ctx.drawImage(image,0,0,canvas.width,canvas.height);
 drawPlanetAtmospherePreview();
 ctx.fillStyle='rgba(0,0,0,.08)';ctx.fillRect(0,0,canvas.width,canvas.height);
 ctx.strokeStyle='rgba(255,255,255,.28)';ctx.lineWidth=1;
 for(let i=1;i<6;i++){ctx.beginPath();ctx.moveTo(i*canvas.width/6,0);ctx.lineTo(i*canvas.width/6,canvas.height);ctx.stroke()}
 for(let i=1;i<4;i++){ctx.beginPath();ctx.moveTo(0,i*canvas.height/4);ctx.lineTo(canvas.width,i*canvas.height/4);ctx.stroke()}
 if(polygon.length){ctx.save();ctx.beginPath();polygon.forEach((p,i)=>{const xy=normalize(p[0],p[1]);if(i===0)ctx.moveTo(xy.x,xy.y);else ctx.lineTo(xy.x,xy.y)});if(polygon.length>=3){ctx.closePath();ctx.fillStyle='rgba(64,190,255,.25)';ctx.fill()}ctx.strokeStyle='#36caff';ctx.lineWidth=3;ctx.stroke();for(const p of polygon){const xy=normalize(p[0],p[1]);ctx.beginPath();ctx.arc(xy.x,xy.y,4,0,Math.PI*2);ctx.fillStyle='#fff';ctx.fill()}ctx.restore()}
 for(const [name,points] of Object.entries(masks)){
  if(!Array.isArray(points)||!points.length)continue;
  if(name==='planet'){if(mode.value!=='mask-planet')continue;const p=atmospherePoints(points);ctx.save();ctx.strokeStyle='#75dfff';ctx.fillStyle='#fff';ctx.lineWidth=2;for(const shift of [-canvas.width,0,canvas.width]){ctx.beginPath();p.forEach(([x,y],i)=>{const q=normalize(x,y);i?ctx.lineTo(q.x+shift,q.y):ctx.moveTo(q.x+shift,q.y)});if(p.length>=3)ctx.closePath();ctx.stroke();}for(const [x,y] of points){const q=normalize(x,y);ctx.beginPath();ctx.arc(q.x,q.y,4,0,Math.PI*2);ctx.fill()}ctx.restore();continue;}
  const colors={river:'#50e0e6',waterfall:'#d4faff',water:'#4cc9ff',sky:'#a6d2ff',light:'#ffd178',vegetation:'#8ce3a1',bubbles:'#9be7fa',steam:'#e3e7ee',floating:'#e6b46a'};
  ctx.save();ctx.beginPath();points.forEach((p,i)=>{const xy=normalize(p[0],p[1]);if(i)ctx.lineTo(xy.x,xy.y);else ctx.moveTo(xy.x,xy.y)});
  if(points.length>=3){ctx.closePath();ctx.fillStyle=({river:'rgba(80,224,230,.24)',waterfall:'rgba(212,250,255,.25)',water:'rgba(76,201,255,.22)',sky:'rgba(166,210,255,.18)',light:'rgba(255,209,120,.22)',vegetation:'rgba(140,227,161,.20)',bubbles:'rgba(155,231,250,.20)',steam:'rgba(227,231,238,.20)',floating:'rgba(230,180,106,.20)'})[name];ctx.fill()}
  ctx.strokeStyle=colors[name];ctx.lineWidth=2;ctx.stroke();for(let i=0;i<points.length;i++){const xy=normalize(points[i][0],points[i][1]);ctx.beginPath();ctx.arc(xy.x,xy.y,5,0,Math.PI*2);ctx.fillStyle='#fff';ctx.fill();ctx.strokeStyle=colors[name];ctx.lineWidth=2;ctx.stroke();}ctx.restore();
 }
 for(const kind of ['river','waterfall']){for(const [x1,y1,x2,y2] of flowArrows[kind]){const p=normalize(x1,y1),q=normalize(x2,y2),theta=Math.atan2(q.y-p.y,q.x-p.x);ctx.save();ctx.strokeStyle=kind==='river'?'#00f0f4':'#ffffff';ctx.fillStyle=ctx.strokeStyle;ctx.lineWidth=4;ctx.beginPath();ctx.moveTo(p.x,p.y);ctx.lineTo(q.x,q.y);ctx.stroke();ctx.beginPath();ctx.moveTo(q.x,q.y);ctx.lineTo(q.x-Math.cos(theta-.55)*14,q.y-Math.sin(theta-.55)*14);ctx.lineTo(q.x-Math.cos(theta+.55)*14,q.y-Math.sin(theta+.55)*14);ctx.closePath();ctx.fill();ctx.restore();}}
 if(previewArrow){const [x1,y1,x2,y2]=previewArrow,p=normalize(x1,y1),q=normalize(x2,y2);ctx.strokeStyle='#ffdf68';ctx.lineWidth=4;ctx.beginPath();ctx.moveTo(p.x,p.y);ctx.lineTo(q.x,q.y);ctx.stroke()}
 for(const [yaw,pitch] of lamps)marker(yaw,pitch,'#ffca76','✦ Фонарь');
 marker(number('moonYaw'),number('moonPitch'),'#d5e5ff','☾ Луна');
 marker(number('sunYaw'),number('sunPitch'),'#ffd66a','☀ Солнце');


}
function apply(e){
 const p=read(e),kind=mode.value,[yaw,pitch]=names[kind]||[];if(yaw&&pitch){set(yaw,p.yaw);set(pitch,p.pitch)}

 draw();
}
const angle=v=>v*Math.PI/180;
canvas.addEventListener('pointerdown',e=>{if(mode.value==='polygon'||mode.value.startsWith('mask-')||mode.value==='lamp'){const points=current();if(points.length<(mode.value==='lamp'?20:80)){const p=read(e);points.push([Math.round(p.yaw*10)/10,Math.round(p.pitch*10)/10]);savePolygon();saveLayers();draw()}return}dragging=true;anchor=read(e);editingArrow=-1;editingEnd=-1;
if(mode.value.startsWith('direction-')){const kind=mode.value.slice(10),rect=canvas.getBoundingClientRect(),px=(e.clientX-rect.left)*canvas.width/rect.width,py=(e.clientY-rect.top)*canvas.height/rect.height;let best=16*16;flowArrows[kind].forEach((a,i)=>{for(let end=0;end<2;end++){const q=normalize(a[end*2],a[end*2+1]),d=(q.x-px)**2+(q.y-py)**2;if(d<best){best=d;editingArrow=i;editingEnd=end}}});}
canvas.setPointerCapture(e.pointerId);const [yaw,pitch]=names[mode.value]||[];if(yaw&&pitch){set(yaw,anchor.yaw);set(pitch,anchor.pitch)}draw()});
canvas.addEventListener('pointermove',e=>{if(dragging&&mode.value.startsWith('direction-')){const p=read(e);if(editingArrow>=0){const kind=mode.value.slice(10),a=flowArrows[kind][editingArrow];a[editingEnd*2]=Math.round(p.yaw*10)/10;a[editingEnd*2+1]=Math.round(p.pitch*10)/10;saveArrows()}else previewArrow=[anchor.yaw,anchor.pitch,p.yaw,p.pitch];draw()}else if(dragging&&names[mode.value])apply(e)});
const finish=()=>{if(dragging&&previewArrow&&mode.value.startsWith('direction-')){const kind=mode.value.slice(10),a=previewArrow;if(flowArrows[kind].length<40&&Math.hypot(a[2]-a[0],a[3]-a[1])>.5){flowArrows[kind].push(a.map(v=>Math.round(v*10)/10));saveArrows()}}previewArrow=null;editingArrow=-1;editingEnd=-1;dragging=false;anchor=null;draw()};canvas.addEventListener('pointerup',finish);canvas.addEventListener('pointercancel',finish);
form.addEventListener('input',e=>{if(['sunYaw','sunPitch','moonYaw','moonPitch','planetAtmosphereYaw','planetAtmospherePitch','planetAtmosphereRadius','planetAtmosphereThickness','planetAtmosphereType','planetAtmosphereOpacity','planetAtmosphereSurface','planetAtmosphereIntensity','planetAtmosphereGlow','planetAtmosphere','riverDirection','waterfallDirection'].includes(e.target.name))draw()});
document.getElementById('effect-map-file')?.addEventListener('change',e=>{const file=e.target.files?.[0];if(!file)return;const url=URL.createObjectURL(file);image.onload=()=>{loaded=true;draw();URL.revokeObjectURL(url)};image.src=url});
if(canvas.dataset.src){image.onload=()=>{loaded=true;draw()};image.onerror=()=>{hint.textContent='Предпросмотр недоступен: выберите изображение для отображения.'};image.src=canvas.dataset.src}
hint.textContent='Для сложного течения нарисуйте несколько стрелок в разных частях маски (до 40). Перетаскивайте круглые концы стрелок, чтобы исправить направление; Отмена удаляет последнюю стрелку, очистка — все стрелки выбранного эффекта. Выберите слой: контуры рисуются точками (от 3 вершин), фонари добавляются одиночными точками. Отмена и очистка работают с выбранным слоем.';
mode.addEventListener('change',draw);
const panel=document.getElementById('effect-map-panel'),full=document.getElementById('effect-map-fullscreen');
if(panel&&full){
 const expanded=()=>document.fullscreenElement===panel||panel.classList.contains('effect-map-expanded');
 const fit=()=>{
  const active=expanded();
  full.textContent=active?'⤢ Выйти из полноэкранного режима':'⛶ На весь экран';
  full.setAttribute('aria-pressed',String(active));
  if(!active){panel.style.removeProperty('--effect-map-fit');canvas.width=960;canvas.height=480;draw();return}
  const css=getComputedStyle(panel),children=Array.from(panel.children).filter(n=>n!==canvas&&getComputedStyle(n).display!=='none');
  const used=children.reduce((h,n)=>{const s=getComputedStyle(n);return h+n.getBoundingClientRect().height+(parseFloat(s.marginTop)||0)+(parseFloat(s.marginBottom)||0)},0);
  const height=Math.max(100,panel.clientHeight-used-(parseFloat(css.paddingTop)||0)-(parseFloat(css.paddingBottom)||0)-(parseFloat(css.rowGap)||0)*children.length-4);
  panel.style.setProperty('--effect-map-fit',Math.floor(height*2)+'px');
  const width=Math.max(960,Math.min(2560,Math.round(canvas.getBoundingClientRect().width*(window.devicePixelRatio||1)/2)*2));
  canvas.width=width;canvas.height=width/2;draw();
 };
 const close=async()=>{if(document.fullscreenElement===panel){try{await document.exitFullscreen()}catch(_){}}panel.classList.remove('effect-map-expanded');document.body.classList.remove('effect-map-lock');fit();full.focus()};
 full.addEventListener('click',async()=>{
  if(expanded()){await close();return}
  try{if(!panel.requestFullscreen)throw Error('Fullscreen unavailable');await panel.requestFullscreen()}
  catch(_){panel.classList.add('effect-map-expanded');document.body.classList.add('effect-map-lock')}
  fit();
 });
 document.addEventListener('fullscreenchange',fit);
 window.addEventListener('resize',()=>{if(expanded())fit()});
 document.addEventListener('keydown',e=>{if(e.key==='Escape'&&panel.classList.contains('effect-map-expanded')){e.preventDefault();close()}});
 mode.addEventListener('change',()=>{if(expanded())requestAnimationFrame(fit)});
}
draw();
})();