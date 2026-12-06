// The viewer creates soft, overlapping groups from one grayscale depth map.
// Keep the manual editor's layer selection and paint targets in that same space.
export function depthGroupCount(value) {
  return Math.max(2, Math.min(12, Math.round(Number(value) || 12)));
}

export function renderedDepth(raw, nonlinear = false, nonlinearStrength = 50) {
  const depth = Math.max(0, Math.min(1, raw));
  if (!nonlinear) return depth;
  const strength = Math.max(0, Math.min(100, Number(nonlinearStrength) || 0)) / 100;
  return depth * (1 - strength) + Math.pow(depth, 2.2) * strength;
}

// Thresholds are stored in raw grayscale units, not in the nonlinear display curve.
export function validThresholds(values,count){
 return Array.isArray(values)&&values.length===count-1&&values.every((v,i)=>Number.isInteger(v)&&v>=1&&v<=254&&(!i||v>values[i-1]));
}
export function buildThresholds(hist,count,separateSky=false){
 count=depthGroupCount(count);
 const result=[],start=separateSky?1:0;
 if(separateSky)result.push(1);
 const groups=count-start;
 let total=0;for(let i=start;i<256;i++)total+=Number(hist[i])||0;
 let cumulative=0,j=start;
 for(let k=1;k<groups;k++){
  const target=total*k/groups;
  while(j<255&&cumulative+(Number(hist[j])||0)<target){cumulative+=Number(hist[j])||0;j++;}
  const candidate=total?j+1:Math.round(start+(255-start)*k/groups);
  result.push(Math.max((result.at(-1)||0)+1,Math.min(254-(groups-1-k),candidate)));
 }
 return result;
}
export function bandBounds(count,thresholds,nonlinear=false,strength=50,sky=false){
 if(!validThresholds(thresholds,count))return Array.from({length:count},(_,i)=>({lo:i/count,hi:(i+1)/count,fade:.5/count,hardLo:false,hardHi:false}));
 const edges=[0,...thresholds.map(v=>renderedDepth((v-.5)/255,nonlinear,strength)),1];
 return Array.from({length:count},(_,i)=>{
  const lo=edges[i],hi=edges[i+1],fade=.5*Math.min(hi-lo,i?lo-edges[i-1]:hi-lo,i<count-1?edges[i+2]-hi:hi-lo);
  return {lo,hi,fade:Math.max(1e-7,fade),hardLo:sky&&i===1,hardHi:sky&&i===0};
 });
}
export function bandWeight(d,b){
 if(b.hardLo&&d<b.lo||b.hardHi&&d>=b.hi)return 0;
 if(d<b.lo)return Math.max(0,1-(b.lo-d)/b.fade);
 if(d>b.hi)return Math.max(0,1-(d-b.hi)/b.fade);
 return 1;
}
export function layerCoverage(raw, band, count, nonlinear = false, nonlinearStrength = 50, thresholds=null,sky=false) {
 return bandWeight(renderedDepth(raw,nonlinear,nonlinearStrength),bandBounds(count,thresholds,nonlinear,nonlinearStrength,sky)[band]);
}

// Invert the viewer's optional near-field depth curve so a painted layer lands
// at the requested group center even with nonlinear parallax enabled.
export function rawForRenderedDepth(target, nonlinear = false, nonlinearStrength = 50) {
  const value = Math.max(0, Math.min(1, target));
  if (!nonlinear || nonlinearStrength <= 0) return value;
  let lo = 0, hi = 1;
  for (let i = 0; i < 18; i++) {
    const mid = (lo + hi) / 2;
    if (renderedDepth(mid, nonlinear, nonlinearStrength) < value) lo = mid;
    else hi = mid;
  }
  return (lo + hi) / 2;
}

export function rawForLayer(band, count, nonlinear = false, nonlinearStrength = 50, thresholds=null, sky=false) {
  const b=bandBounds(count,thresholds,nonlinear,nonlinearStrength,sky)[band];
  if(validThresholds(thresholds,count)){const edges=[0,...thresholds,256];return Math.floor((edges[band]+edges[band+1]-1)/2)/255;}
  return rawForRenderedDepth((b.lo+b.hi)/2, nonlinear, nonlinearStrength);
}

// The saved format is still one map: removing a pixel from a group must move
// its depth just outside that group's coverage, into an adjacent depth range.
export function rawOutsideLayer(raw, band, count, nonlinear = false, nonlinearStrength = 50, thresholds=null,sky=false) {
  if (layerCoverage(raw, band, count, nonlinear, nonlinearStrength,thresholds,sky) === 0) return raw;
  const b=bandBounds(count,thresholds,nonlinear,nonlinearStrength,sky)[band];
  if(validThresholds(thresholds,count)){
    const candidates=Array.from({length:256},(_,v)=>v/255).filter(v=>bandWeight(renderedDepth(v,nonlinear,nonlinearStrength),b)===0);
    if(candidates.length)return candidates.reduce((a,c)=>Math.abs(a-raw)<=Math.abs(c-raw)?a:c);
  }
  const current = renderedDepth(raw, nonlinear, nonlinearStrength);
  const lower = b.lo-b.fade-.012;
  const upper = b.hi+b.fade+.012;
  const candidates = [lower, upper].filter(v => v >= 0 && v <= 1);
  if (!candidates.length) return raw;
  const closest = candidates.reduce((a, b) => Math.abs(a - current) <= Math.abs(b - current) ? a : b);
  return rawForRenderedDepth(closest, nonlinear, nonlinearStrength);
}

// A 360° panorama is 2:1. Fit it without distorting brush coordinates when
// the editor viewport switches between embedded and fullscreen dimensions.
export function fittedPanoramaSize(viewportWidth, viewportHeight) {
  const width = Math.max(1, Math.min(viewportWidth, viewportHeight * 2));
  return { width, height: width / 2 };
}

export function boundedPanOffsets(x, y, zoom, imageWidth, imageHeight, viewportWidth, viewportHeight) {
  const maxX = Math.max(0, (imageWidth * zoom - viewportWidth) / 2);
  const maxY = Math.max(0, (imageHeight * zoom - viewportHeight) / 2);
  return {
    x: maxX === 0 ? 0 : Math.max(-maxX, Math.min(maxX, x)),
    y: maxY === 0 ? 0 : Math.max(-maxY, Math.min(maxY, y))
  };
}
