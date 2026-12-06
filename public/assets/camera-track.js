export function cameraFrames(raw){
 let rows;try{rows=typeof raw==='string'?JSON.parse(raw):raw}catch{return []}
 if(!Array.isArray(rows))return [];
 return rows.filter(p=>p&&['time','yaw','pitch','fov'].every(k=>typeof p[k]==='number'&&Number.isFinite(p[k]))&&p.time>=0&&p.yaw>=-180&&p.yaw<=180&&p.pitch>=-85&&p.pitch<=85&&p.fov>=30&&p.fov<=95).sort((a,b)=>a.time-b.time);
}
export function sampleCamera(frames,time,initial){
 if(!frames.length||!Number.isFinite(time)||time<0)return null;
 let a={...initial,time:0},b=frames[0];
 for(const frame of frames){if(frame.time>time){b=frame;break}a=frame;b=frame}
 if(b.time<=a.time)return {...a};
 let t=Math.max(0,Math.min(1,(time-a.time)/(b.time-a.time)));t=t*t*(3-2*t);
 const delta=((b.yaw-a.yaw+540)%360)-180;
 return {yaw:((a.yaw+delta*t+540)%360)-180,pitch:a.pitch+(b.pitch-a.pitch)*t,fov:a.fov+(b.fov-a.fov)*t};
}
