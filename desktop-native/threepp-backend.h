#pragma once
#include "threepp/threepp.hpp"
#include "threepp/textures/DataTexture.hpp"
#include "threepp/renderers/RenderTarget.hpp"
#include <QOpenGLFunctions_3_3_Core>
#include <QVector3D>
#include "layer-depth.h"
namespace MiniThree {
using namespace threepp;
static std::shared_ptr<DataTexture> texture(QImage im){
 im=im.convertToFormat(QImage::Format_RGBA8888);
 std::vector<unsigned char> bytes(size_t(im.width())*im.height()*4);
 for(int y=0;y<im.height();++y)std::copy_n(im.constScanLine(y),im.width()*4,bytes.data()+size_t(y)*im.width()*4);
 auto t=DataTexture::create(ImageData(std::move(bytes)),im.width(),im.height());
 t->flipY=false;t->wrapS=TextureWrapping::Repeat;t->minFilter=Filter::Linear;t->magFilter=Filter::Linear;t->colorSpace=SRGBColorSpace;return t;
}
static std::shared_ptr<Mesh> mesh(const QVector<float>& vertices,const QVector<quint32>& indices,QImage image,int order,bool transparent){
 std::vector<float> p,uv; p.reserve(vertices.size()/5*3);uv.reserve(vertices.size()/5*2);
 // Convert MiniVR +Z-forward convention to right-handed camera coordinates.
 for(qsizetype i=0;i<vertices.size();i+=5){p.insert(p.end(),{-vertices[i],vertices[i+1],-vertices[i+2]});uv.insert(uv.end(),{vertices[i+3],vertices[i+4]});}
 auto g=BufferGeometry::create();g->setAttribute("position",FloatBufferAttribute::create(std::move(p),3));g->setAttribute("uv",FloatBufferAttribute::create(std::move(uv),2));g->setIndex(std::vector<unsigned int>(indices.begin(),indices.end()));g->computeBoundingSphere();
 auto m=MeshBasicMaterial::create();m->map=texture(image);m->side=Side::Double;m->transparent=transparent;m->depthWrite=false;m->depthTest=false;m->alphaTest=transparent?.055f:0.f;
 auto obj=Mesh::create(g,m);obj->renderOrder=order;return obj;
}
static std::shared_ptr<Mesh> sphere(QImage image){
 QVector<float> v;QVector<quint32> ix;constexpr int nx=128,ny=64;for(int y=0;y<=ny;++y)for(int x=0;x<=nx;++x){float u=float(x)/nx,t=float(y)/ny,lon=(u-.5f)*6.28318530718f,lat=(.5f-t)*3.14159265359f;v<<80*std::sin(lon)*std::cos(lat)<<80*std::sin(lat)<<80*std::cos(lon)*std::cos(lat)<<u<<t;}
 for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){quint32 a=y*(nx+1)+x,b=a+nx+1;ix<<a<<b<<a+1<<a+1<<b<<b+1;}return mesh(v,ix,image,-20,false);
}

class Backend {
 std::unique_ptr<GLRenderer> renderer;
 std::unique_ptr<RenderTarget> target;
 Scene scene;
 PerspectiveCamera camera{75,1,.1f,150};
 std::shared_ptr<Mesh> flat;
 std::shared_ptr<Group> group=Group::create();
 GLuint readFbo=0;
public:
 Backend(){scene.add(group);}
 void initialize(int w,int h){renderer=std::make_unique<GLRenderer>(std::pair<int,int>{w,h});}
 void setImage(QImage im){if(flat){scene.remove(*flat);flat.reset();}if(!im.isNull()){flat=sphere(im);scene.add(flat);}}
 void setLayers(const LayerDepth::Prepared& p){scene.remove(*group);group=Group::create();scene.add(group);if(!p.layers.isEmpty()){group->add(sphere(p.backdrop));int order=0;for(auto &l:p.layers)group->add(mesh(l.vertices,p.indices,l.image,order++,true));}}
 bool hasLayers()const{return !group->children.empty();}
 bool draw(QOpenGLFunctions_3_3_Core& gl,GLuint destination,int w,int h,float yaw,float pitch,float fov,QVector3D shift,bool layered){
 if(!renderer||!flat||w<=0||h<=0)return false;
 renderer->resetState();
 if(!target||target->width!=unsigned(w)||target->height!=unsigned(h)){
 renderer->setRenderTarget(nullptr);target.reset();RenderTarget::Options opts;opts.encoding=SRGBColorSpace;opts.depthBuffer=false;target=RenderTarget::create(w,h,opts);target->displayTarget=true;renderer->setSize({w,h});}
 flat->visible=!layered;group->visible=layered;
 float a=yaw*.0174532925f,b=pitch*.0174532925f;
 camera.aspect=float(w)/h;camera.fov=fov;camera.updateProjectionMatrix();
 camera.position.set(-std::cos(a)*shift.x()-std::sin(a)*std::cos(b)*shift.z(),shift.y()+std::sin(b)*shift.z(),std::sin(a)*shift.x()-std::cos(a)*std::cos(b)*shift.z());
 camera.lookAt(Vector3(camera.position.x-std::sin(a)*std::cos(b),camera.position.y+std::sin(b),camera.position.z-std::cos(a)*std::cos(b)));
 renderer->setRenderTarget(target.get());renderer->render(scene,camera);
 auto id=renderer->getGlTextureId(*target->texture);if(!id){gl.glBindFramebuffer(GL_FRAMEBUFFER,destination);return false;}
 if(!readFbo)gl.glGenFramebuffers(1,&readFbo);
 gl.glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);gl.glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,*id,0);
 bool ok=gl.glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
 gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER,destination);gl.glDisable(GL_SCISSOR_TEST);if(ok)gl.glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
 gl.glBindFramebuffer(GL_FRAMEBUFFER,destination);return ok;
 }
 void dispose(QOpenGLFunctions_3_3_Core& gl){if(renderer){renderer->setRenderTarget(nullptr);target.reset();setImage({});setLayers({});renderer.reset();}if(readFbo){gl.glDeleteFramebuffers(1,&readFbo);readFbo=0;}}
};
}
