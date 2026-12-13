#pragma once
#include "threepp/threepp.hpp"
#include "threepp/textures/DataTexture.hpp"
#include "threepp/materials/RawShaderMaterial.hpp"
#include "threepp/renderers/RenderTarget.hpp"
#include "panorama-shaders.h"
#include <QOpenGLFunctions_3_3_Core>
#include <QVector3D>
#include <QImage>
#include <array>
#include <cstring>
#include "layer-depth.h"
#include "tile-stream.h"
#include <deque>
namespace MiniThree {
using namespace threepp;
struct Frame {
 float yaw=0,pitch=0,fov=75,strength=0,nonlinear=0,phase=0,water=0,foliage=0,waterSpeed=1,foliageSpeed=1;
 float fog=0,fogHeight=0,stars=0,dayPhase=0,beam=0,particleSpeed=1,particleWind=0,particleOpacity=1;
 int projection=360,stereo=0,depthMode=0,day=0,particleKind=0,particleCount=0,tileW=0,tileH=0;
 QVector3D shift,sun;
 std::array<float,12> depthLevels{};
 bool layered=false;
};
static std::shared_ptr<DataTexture> texture(QImage im,bool nearest=false){
 if(im.isNull()){im=QImage(1,1,QImage::Format_RGBA8888);im.fill(Qt::transparent);}
 im=im.convertToFormat(QImage::Format_RGBA8888);
 std::vector<unsigned char> bytes(size_t(im.width())*im.height()*4);
 for(int y=0;y<im.height();++y)std::copy_n(im.constScanLine(y),im.width()*4,bytes.data()+size_t(y)*im.width()*4);
 auto t=DataTexture::create(ImageData(std::move(bytes)),im.width(),im.height());
 t->flipY=false;t->wrapS=TextureWrapping::Repeat;t->wrapT=TextureWrapping::ClampToEdge;t->minFilter=t->magFilter=nearest?Filter::Nearest:Filter::Linear;t->colorSpace=ColorSpace::NoColorSpace;return t;
}
static std::shared_ptr<RawShaderMaterial> material(const char* v,const char* f,bool transparent){
 auto m=RawShaderMaterial::create();m->vertexShader=v;m->fragmentShader=f;m->side=Side::Double;m->transparent=transparent;m->depthWrite=false;m->depthTest=false;return m;
}
template<class T> static void uniform(RawShaderMaterial& m,const char* name,T value){m.uniforms[name].setValue(UniformValue(value));}
static Vector3 vec(QVector3D v){return {v.x(),v.y(),v.z()};}
class Backend {
 std::unique_ptr<GLRenderer> renderer;
 std::unique_ptr<RenderTarget> target;
 Scene scene;
 PerspectiveCamera camera{75,1,.1f,150};
 std::shared_ptr<Mesh> flat;
 std::shared_ptr<RawShaderMaterial> baseMat,particleMat;
 std::shared_ptr<Points> particles;
 std::shared_ptr<Group> group=Group::create();
 struct Layer {std::shared_ptr<RawShaderMaterial> mat;std::shared_ptr<DataTexture> image,mask;};
 std::vector<Layer> layers;
 std::shared_ptr<DataTexture> photo,backdrop,dummy,atlas,lookup;
 std::array<std::shared_ptr<DataTexture>,3> maps;
 QImage tileTable;
 std::array<QPoint,64> tileSlots;
 std::deque<TileStream::Patch> tileQueue;
 bool atlasAllocated=false,hasPhoto=false;
 LayerDepth::Prepared layerQueue;
 int nextLayer=0;
 bool layerBuilding=false;
 double tileUploadMs=0,layerUploadMs=0;
 int uploadedTiles=0;
 bool preferLayerNext=false;
 GLuint readFbo=0;
 void common(RawShaderMaterial& m,const Frame& f,int w,int h){
  uniform(m,"yaw",f.yaw*.0174532925f);uniform(m,"pitch",f.pitch*.0174532925f);uniform(m,"scale",std::tan(f.fov*.00872664625f));uniform(m,"aspect",float(w)/h);uniform(m,"shift",vec(f.shift));uniform(m,"phase",f.phase);
  uniform(m,"waterAmount",f.water);uniform(m,"foliageAmount",f.foliage);uniform(m,"waterSpeed",f.waterSpeed);uniform(m,"foliageSpeed",f.foliageSpeed);
  uniform(m,"fogAmount",f.fog);uniform(m,"fogHeight",f.fogHeight);uniform(m,"starAmount",f.stars);uniform(m,"dayEnabled",f.day);uniform(m,"dayPhase",f.dayPhase);uniform(m,"beamAmount",f.beam);uniform(m,"sunDirection",vec(f.sun));
  uniform(m,"waterMap",static_cast<Texture*>(maps[1]?maps[1].get():dummy.get()));uniform(m,"foliageMap",static_cast<Texture*>(maps[2]?maps[2].get():dummy.get()));
  uniform(m,"hasWater",int(maps[1]&&f.water>0&&f.projection==360&&f.stereo==0));uniform(m,"hasFoliage",int(maps[2]&&f.foliage>0&&f.projection==360&&f.stereo==0));
  uniform(m,"tileAtlas",static_cast<Texture*>(atlas?atlas.get():dummy.get()));uniform(m,"tileLookup",static_cast<Texture*>(lookup?lookup.get():dummy.get()));uniform(m,"tileDimensions",Vector2(float(f.tileW),float(f.tileH)));uniform(m,"hasTiles",int(atlas&&lookup&&atlasAllocated&&f.tileW>0&&f.tileH>0));
  m.uniformsNeedUpdate=true;
 }
 void uploadTiles(QOpenGLFunctions_3_3_Core& gl){
  QElapsedTimer t;t.start();uploadedTiles=0;
  if(!atlas||!lookup||tileTable.isNull()||tileQueue.empty()){tileUploadMs=0;return;}
  auto aid=renderer->getGlTextureId(*atlas),lid=renderer->getGlTextureId(*lookup);
  if(!aid||!lid){tileUploadMs=0;return;} // renderer creates texture objects on first use
  gl.glActiveTexture(GL_TEXTURE0);gl.glPixelStorei(GL_UNPACK_ALIGNMENT,1);
  gl.glBindTexture(GL_TEXTURE_2D,*aid);
  if(!atlasAllocated){gl.glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,4096,4096,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);atlasAllocated=true;}
  while(!tileQueue.empty()&&uploadedTiles<2&&(uploadedTiles==0||t.nsecsElapsed()<2000000)){
   auto p=std::move(tileQueue.front());tileQueue.pop_front();
   if(p.slot<0||p.slot>=64||!tileTable.rect().contains(p.x,p.y)||p.image.isNull())continue;
   auto prev=tileSlots[p.slot];if(tileTable.rect().contains(prev))tileTable.setPixelColor(prev,Qt::transparent);
   auto im=p.image.convertToFormat(QImage::Format_RGBA8888);
   gl.glTexSubImage2D(GL_TEXTURE_2D,0,(p.slot%8)*512,(p.slot/8)*512,im.width(),im.height(),GL_RGBA,GL_UNSIGNED_BYTE,im.constBits());
   tileSlots[p.slot]=QPoint(p.x,p.y);tileTable.setPixelColor(p.x,p.y,QColor(p.slot%8,p.slot/8,0,255));++uploadedTiles;
  }
  gl.glBindTexture(GL_TEXTURE_2D,*lid);gl.glTexSubImage2D(GL_TEXTURE_2D,0,0,0,tileTable.width(),tileTable.height(),GL_RGBA,GL_UNSIGNED_BYTE,tileTable.constBits());gl.glBindTexture(GL_TEXTURE_2D,0);
  tileUploadMs=t.nsecsElapsed()/1e6;
 }

public:
 Backend(){scene.add(group);}
 void initialize(int w,int h){
  renderer=std::make_unique<GLRenderer>(std::pair<int,int>{w,h});dummy=texture({});
  baseMat=material(MiniShaders::baseVertex,MiniShaders::baseFragment,false);
  auto g=BufferGeometry::create();g->setAttribute("position",FloatBufferAttribute::create(std::vector<float>(9,0),3));
  flat=Mesh::create(g,baseMat);flat->frustumCulled=false;flat->renderOrder=-100;scene.add(flat);
  particleMat=material(MiniShaders::particleVertex,MiniShaders::particleFragment,true);
  auto pg=BufferGeometry::create();pg->setAttribute("position",FloatBufferAttribute::create(std::vector<float>(2400,0),3));pg->setDrawRange(0,0);
  particles=Points::create(pg,particleMat);particles->frustumCulled=false;particles->renderOrder=100;scene.add(particles);
 }
 void setImage(QImage im){hasPhoto=!im.isNull();photo=hasPhoto?texture(im):nullptr;}
 void setMap(int i,QImage im){if(i>=0&&i<3)maps[i]=im.isNull()?nullptr:texture(im);}
 void resetTiles(TileStream::Level l){
  tileQueue.clear();tileSlots.fill(QPoint(-1,-1));lookup.reset();tileTable={};
  if(l.cols>0&&l.rows>0){tileTable=QImage(l.cols,l.rows,QImage::Format_RGBA8888);tileTable.fill(Qt::transparent);if(!atlas){atlas=texture({});atlasAllocated=false;}lookup=texture(tileTable,true);}
  else{atlas.reset();atlasAllocated=false;}
 }
 void pushTile(TileStream::Patch p){for(auto it=tileQueue.begin();it!=tileQueue.end();++it)if(it->slot==p.slot){tileQueue.erase(it);break;}tileQueue.push_back(std::move(p));}
 bool hasImage()const{return hasPhoto;}
 bool workPending()const{return !tileQueue.empty()||layerBuilding;}
 double lastTileMs()const{return tileUploadMs;}
 double lastLayerMs()const{return layerUploadMs;}
 int lastTileCount()const{return uploadedTiles;}
 int layerCount()const{return int(layers.size());}
 void setLayers(LayerDepth::Prepared p){
  scene.remove(*group);group=Group::create();scene.add(group);layers.clear();backdrop.reset();
  layerQueue=std::move(p);nextLayer=0;layerBuilding=!layerQueue.layers.isEmpty();
 }
 void stageLayer(){
  if(!layerBuilding)return;
  if(nextLayer==0)backdrop=texture(layerQueue.backdrop);
  auto &l=layerQueue.layers[nextLayer];
  auto g=BufferGeometry::create();std::vector<float> pos,uv;pos.reserve(l.vertices.size()/5*3);uv.reserve(l.vertices.size()/5*2);
  for(qsizetype i=0;i<l.vertices.size();i+=5){pos.insert(pos.end(),{l.vertices[i],l.vertices[i+1],l.vertices[i+2]});uv.insert(uv.end(),{l.vertices[i+3],l.vertices[i+4]});}
  g->setAttribute("position",FloatBufferAttribute::create(std::move(pos),3));g->setAttribute("texCoord",FloatBufferAttribute::create(std::move(uv),2));
  g->setIndex(std::vector<unsigned int>(layerQueue.indices.begin(),layerQueue.indices.end()));
  auto m=material(MiniShaders::layerVertex,MiniShaders::layerFragment,true);auto obj=Mesh::create(g,m);obj->frustumCulled=false;obj->renderOrder=nextLayer;group->add(obj);layers.push_back({m,texture(l.image),texture(l.fillMask)});
  ++nextLayer;if(nextLayer>=layerQueue.layers.size()){layerBuilding=false;layerQueue={};}
 }
 bool hasLayers()const{return !layers.empty()&&backdrop;}
 bool draw(QOpenGLFunctions_3_3_Core& gl,GLuint destination,int w,int h,const Frame& f){
  if(!renderer||!hasPhoto||w<=0||h<=0)return false;
  bool layerTurn=layerBuilding&&(tileQueue.empty()||preferLayerNext);
  preferLayerNext=layerBuilding&&!layerTurn;
  if(layerTurn){uploadedTiles=0;tileUploadMs=0;}else uploadTiles(gl);
  QElapsedTimer layerClock;layerClock.start();if(layerTurn)stageLayer();layerUploadMs=layerClock.nsecsElapsed()/1e6;renderer->resetState();
  if(!target||target->width!=unsigned(w)||target->height!=unsigned(h)){
   renderer->setRenderTarget(nullptr);target.reset();RenderTarget::Options opts;opts.encoding=ColorSpace::NoColorSpace;opts.depthBuffer=false;target=RenderTarget::create(w,h,opts);renderer->setSize({w,h});}
  bool layered=f.layered&&hasLayers();group->visible=layered;
  common(*baseMat,f,w,h);uniform(*baseMat,"photo",static_cast<Texture*>(layered?backdrop.get():photo.get()));uniform(*baseMat,"layerBackdrop",int(layered));uniform(*baseMat,"projection",f.projection);uniform(*baseMat,"stereo",f.stereo);
  uniform(*baseMat,"depthMap",static_cast<Texture*>(maps[0]?maps[0].get():dummy.get()));uniform(*baseMat,"hasDepth",int(maps[0]&&f.strength>0&&f.projection==360&&f.stereo==0));uniform(*baseMat,"depthMode",f.depthMode);uniform(*baseMat,"strength",f.strength);uniform(*baseMat,"nonlinear",f.nonlinear);uniform(*baseMat,"depthLevels",std::vector<float>(f.depthLevels.begin(),f.depthLevels.end()));
  if(layered){uniform(*baseMat,"hasTiles",0);for(auto &l:layers){common(*l.mat,f,w,h);uniform(*l.mat,"photo",static_cast<Texture*>(photo.get()));uniform(*l.mat,"layerImage",static_cast<Texture*>(l.image.get()));uniform(*l.mat,"fillMask",static_cast<Texture*>(l.mask.get()));}}
  particles->visible=f.particleCount>0&&f.projection==360&&f.stereo==0;particles->geometry()->setDrawRange(0,std::min(800,f.particleCount));
  if(particles->visible){common(*particleMat,f,w,h);uniform(*particleMat,"kind",f.particleKind);uniform(*particleMat,"speed",f.particleSpeed);uniform(*particleMat,"wind",f.particleWind);uniform(*particleMat,"opacity",f.particleOpacity);uniform(*particleMat,"pixels",float(h)/600.f);}
  gl.glEnable(GL_PROGRAM_POINT_SIZE);renderer->setRenderTarget(target.get());renderer->render(scene,camera);
  auto id=renderer->getGlTextureId(*target->texture);if(!id){gl.glBindFramebuffer(GL_FRAMEBUFFER,destination);return false;}
  if(!readFbo)gl.glGenFramebuffers(1,&readFbo);
  gl.glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);gl.glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,*id,0);
  bool ok=gl.glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
  gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER,destination);gl.glDisable(GL_SCISSOR_TEST);if(ok)gl.glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
  gl.glBindFramebuffer(GL_FRAMEBUFFER,destination);return ok;
 }
 void dispose(QOpenGLFunctions_3_3_Core& gl){if(renderer){renderer->setRenderTarget(nullptr);target.reset();setImage({});setLayers({});if(flat)scene.remove(*flat);flat.reset();if(particles)scene.remove(*particles);particles.reset();baseMat.reset();particleMat.reset();atlas.reset();lookup.reset();dummy.reset();for(auto &m:maps)m.reset();renderer.reset();}if(readFbo){gl.glDeleteFramebuffers(1,&readFbo);readFbo=0;}}
};
}
