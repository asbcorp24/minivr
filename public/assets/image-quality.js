export const imageQualityOptions=['auto','standard','high','maximum'];
export function imageQualityPolicy(mode='auto',mobile=false){
 const q=mode==='auto'?(mobile?'standard':'high'):mode;
 return ({standard:{dpr:1.5,maxWidth:4096,anisotropy:4,oversample:1},high:{dpr:2,maxWidth:8192,anisotropy:8,oversample:1.15},maximum:{dpr:3,maxWidth:16384,anisotropy:16,oversample:1.5}})[q]||{dpr:2,maxWidth:8192,anisotropy:8,oversample:1.15};
}
export function tileLevelIndex(levels,width,height,fov,aspect,policy){
 const v=Math.max(.01,Math.min(Math.PI-.01,fov*Math.PI/180));
 const h=2*Math.atan(Math.tan(v/2)*Math.max(.01,aspect));
 const required=Math.min(policy.maxWidth,Math.max(width*2*Math.PI/h,height*2*Math.PI/v)*policy.oversample);
 const index=levels.findIndex(l=>l.width>=required);
 return index<0?Math.max(0,levels.length-1):index;
}
export function configurePhotoTexture(texture,renderer,THREE,policy){
 texture.colorSpace=THREE.SRGBColorSpace;
 texture.magFilter=THREE.LinearFilter;
 texture.minFilter=THREE.LinearMipmapLinearFilter;
 texture.generateMipmaps=true;
 texture.anisotropy=Math.min(policy.anisotropy,renderer.capabilities.getMaxAnisotropy()||1);
 texture.needsUpdate=true;
 return texture;
}
// Keep low-resolution restored color and coverage, but sample the shared
// original photograph for visible areas. Works with existing water/wind/seam
// sample coordinates without allocating a high-resolution copy per band.
export function installSharedPhoto(material,photo,control){
 const previous=material.onBeforeCompile,key=material.customProgramCacheKey;
 material.onBeforeCompile=shader=>{
  previous?.(shader);
  shader.uniforms.minivrPhoto={value:photo};
  shader.uniforms.minivrPhotoControl={value:control};
  shader.fragmentShader=shader.fragmentShader.replace(/texture2D\(map\s*,/g,'minivrPhotoSample(');
  shader.fragmentShader=shader.fragmentShader.replace('#include <map_fragment>','#ifdef USE_MAP\n diffuseColor *= minivrPhotoSample(vMapUv);\n#endif');
  shader.fragmentShader=shader.fragmentShader.replace('#include <map_pars_fragment>',`#include <map_pars_fragment>
uniform sampler2D minivrPhoto;
uniform sampler2D minivrPhotoControl;
vec4 minivrPhotoSample(vec2 uv){
 vec4 restored=texture2D(map,uv);
 vec4 flags=texture2D(minivrPhotoControl,uv);
 vec3 original=texture2D(minivrPhoto,uv).rgb*pow(flags.g,2.2);
 return vec4(mix(original,restored.rgb,flags.r),restored.a);
}`);
 };
 material.customProgramCacheKey=()=> (key?.call(material)||'minivr')+'-shared-photo-v1';
}
