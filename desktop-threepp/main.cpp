#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
#include "threepp/threepp.hpp"
#include "threepp/textures/DataTexture.hpp"
#include "../desktop-native/layer-depth.h"
#include <QApplication>
#include "launcher.h"
#include <QTextStream>
#include <limits>
#ifdef _WIN32
#include <windows.h>
#endif
#include <QImageReader>
#include <QFile>
#include <QElapsedTimer>
#include <iostream>
#include <cmath>
#include <algorithm>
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
int main(int argc,char**argv){
 QApplication app(argc,argv);app.setApplicationName("MiniVRThreePP");QImageReader::setAllocationLimit(512);QCoreApplication::addLibraryPath(QCoreApplication::applicationDirPath());
 QStringList supported;for(auto f:QImageReader::supportedImageFormats())supported<<QString::fromLatin1(f);std::cout<<"Image formats: "<<supported.join(", ").toStdString()<<std::endl;
 if(app.arguments().contains("--check-image-formats")){QImage source(8,8,QImage::Format_RGB32);source.fill(Qt::red);QByteArray bytes;QBuffer buf(&bytes);buf.open(QIODevice::WriteOnly);if(!source.save(&buf,"WEBP")){std::cerr<<"WebP encoder unavailable"<<std::endl;return 2;}buf.close();if(QImage::fromData(bytes,"WEBP").size()!=source.size()){std::cerr<<"WebP decode test failed"<<std::endl;return 3;}std::cout<<"WebP encode/decode OK"<<std::endl;return 0;}
 if(!supported.contains("webp"))std::cerr<<"WARNING: WebP plugin missing; rebuild with Qt Image Formats installed."<<std::endl;auto args=app.arguments();LaunchScene selected;if(args.size()<2){selected=selectScene();if(selected.photo.isEmpty())return 0;args<<selected.photo;if(!selected.depth.isEmpty())args<<selected.depth;}
 if(args.size()<2){std::cerr<<"Usage: MiniVRThreePP panorama.jpg [depth.png] [effects.json] [--uncapped]\n";return 2;}
 auto readImage=[](const QString &path,int limit)->QImage{
 QImageReader reader(path);reader.setDecideFormatFromContent(true);auto size=reader.size();
 std::cout<<"Image: "<<path.toStdString()<<" | format="<<reader.format().toStdString()<<" | "<<size.width()<<" x "<<size.height()<<std::endl;
 if(size.isValid()&&(size.width()>limit||size.height()>limit)){size.scale(limit,limit,Qt::KeepAspectRatio);reader.setScaledSize(size);}
 auto im=reader.read();
 if(im.isNull()){QStringList formats;for(auto f:QImageReader::supportedImageFormats())formats<<QString::fromLatin1(f);QFile probe(path);if(probe.open(QIODevice::ReadOnly)){auto header=probe.read(16);std::cerr<<"File header: "<<header.toHex(' ').toStdString()<<std::endl;if(header.startsWith("RIFF")&&header.mid(8,4)=="WEBP")std::cerr<<"Detected WebP file; check qwebp.dll and Qt plugin dependencies."<<std::endl;}std::cerr<<"Decode failed: "<<reader.errorString().toStdString()<<" | supported: "<<formats.join(", ").toStdString()<<std::endl;return {};}
 std::cout<<"Decoded: "<<im.width()<<" x "<<im.height()<<std::endl;
 return im;
 };
 auto photo=readImage(args[1],8192);
 if(photo.isNull()){QMessageBox::critical(nullptr,"MiniVR ThreePP","Не удалось декодировать панораму. Подробности в консоли.");return 2;}
 if(photo.width()!=2*photo.height()){
 double ratio=double(photo.width())/photo.height();
 if(std::abs(ratio-2.)>.10&&QMessageBox::question(nullptr,"MiniVR ThreePP",QString("Размер %1 x %2 не соответствует 2:1. Растянуть изображение до 2:1? Это не преобразование цилиндрической проекции.").arg(photo.width()).arg(photo.height()))!=QMessageBox::Yes)return 0;
 int w=std::min(8192,photo.width());w=std::max(2,w-w%2);photo=photo.scaled(w,w/2,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
 std::cout<<"Normalized panorama: "<<photo.width()<<" x "<<photo.height()<<std::endl;
 }
 QImage depth;if(args.size()>2&&!args[2].startsWith("--")){depth=readImage(args[2],4096);if(depth.isNull())std::cerr<<"Depth unavailable; using single sphere"<<std::endl;else if(depth.width()!=2*depth.height()){int w=std::max(2,depth.width()-depth.width()%2);depth=depth.scaled(w,w/2,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);std::cout<<"Normalized depth: "<<depth.width()<<" x "<<depth.height()<<std::endl;}}QJsonObject fx{{"parallaxEnabled",true},{"parallaxStrength",75},{"parallaxGroups",12}};
 if(!selected.effects.isEmpty())fx=selected.effects;
 if(args.size()>3&&!args[3].startsWith("--")){QFile f(args[3]);if(f.open(QIODevice::ReadOnly))fx=QJsonDocument::fromJson(f.readAll()).object();}
 LayerDepth::Prepared prepared;if(!depth.isNull()&&depth.width()==2*depth.height()){
 auto root=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);prepared=LayerDepth::cached(photo,depth,fx,root.isEmpty()?QString():root+"/threepp-layers");
 std::cout<<(prepared.cacheHit?"CACHE":"BUILD")<<" layers="<<prepared.layers.size()<<std::endl;}
 Canvas canvas(Canvas::Parameters{}.title("MiniVR ThreePP benchmark").size({1280,720}).vsync(!args.contains("--uncapped")));
 GLRenderer renderer(canvas);Scene scene;PerspectiveCamera camera(75,canvas.aspect(),.1f,150.f);
 auto flat=sphere(photo);scene.add(flat);
 auto group=Group::create();scene.add(group);
 if(!prepared.layers.isEmpty()){group->add(sphere(prepared.backdrop));int order=0;for(auto &l:prepared.layers)group->add(mesh(l.vertices,prepared.indices,l.image,order++,true));}
 bool hasLayers=!prepared.layers.isEmpty(),layered=hasLayers,drag=false,autoRotate=false;bool benchmark=false;int stage=0;double benchElapsed=0,benchMin=1e9,benchMax=0,benchTotal=0;int benchFrames=0;QString report;float yaw=0,pitch=0,fov=75;Vector2 last,ptr;float sx=0,sy=0;prepared={};
 auto applyMode=[&]{flat->visible=!layered;group->visible=layered;};applyMode();
 canvas.onMouseDown([&](int button,Vector2 p){if(button==0){drag=true;last=p;sx=sy=0;}});
 canvas.onMouseUp([&](int button,Vector2){if(button==0)drag=false;});
 canvas.onMouseMove([&](Vector2 p){if(drag&&!benchmark){yaw-=(p.x-last.x)*.18f;pitch=std::clamp(pitch+(p.y-last.y)*.18f,-85.f,85.f);last=p;}auto s=canvas.size();ptr.set(std::clamp(2*p.x/std::max(1,s.width())-1,-1.f,1.f),std::clamp(1-2*p.y/std::max(1,s.height()),-1.f,1.f));});
 canvas.onMouseWheel([&](Vector2 p){if(benchmark)return;fov=std::clamp(fov-p.y*5,30.f,95.f);camera.fov=fov;camera.updateProjectionMatrix();});
 canvas.onKeyPressed([&](KeyEvent e){if(e.key==Key::B&&!benchmark){benchmark=true;stage=0;benchElapsed=benchTotal=0;benchFrames=0;benchMin=1e9;benchMax=0;report.clear();layered=false;applyMode();yaw=0;pitch=0;fov=75;camera.fov=fov;camera.updateProjectionMatrix();sx=sy=0;}if(benchmark)return;if(e.key==Key::SPACE&&hasLayers){layered=!layered;applyMode();}if(e.key==Key::R)autoRotate=!autoRotate;});
 canvas.onWindowResize([&](WindowSize s){camera.aspect=s.aspect();camera.updateProjectionMatrix();renderer.setSize(s);});
 QElapsedTimer timer,frame;timer.start();frame.start();int frames=0;
 float strength=std::clamp(LayerDepth::number(fx,"parallaxStrength",75),0.f,100.f)/100;
 float gain=std::clamp(LayerDepth::number(fx,"parallaxMotionStrength",100),0.f,200.f)/100;
 std::cout<<"SPACE: toggle layers, R: automatic rotation, drag: look, wheel: zoom, ESC: exit\n";
 canvas.animate([&]{
 float rawDt=std::max(.0001f,float(frame.nsecsElapsed())/1e9f);frame.restart();float dt=std::clamp(rawDt,.001f,.05f);if(benchmark){benchElapsed+=rawDt;yaw=std::fmod(float(std::max(0.,benchElapsed-2)*30),360.f);}else if(autoRotate&&!drag)yaw+=15*dt;
 float a=yaw*.0174532925f,b=pitch*.0174532925f;
 float tx=benchmark||drag||!layered?0:(ptr.x*(1-.24f*ptr.x*ptr.x)*.9f+ptr.x*strength*.35f)*gain;
 float ty=benchmark||drag||!layered?0:(ptr.y*(1-.24f*ptr.y*ptr.y)*.54f+ptr.y*strength*.2f)*gain;
 float k=1-std::exp(-8*dt);sx+=(tx-sx)*k;sy+=(ty-sy)*k;if(drag||benchmark)sx=sy=0;
 camera.position.set(-std::cos(a)*sx,sy,std::sin(a)*sx);
 camera.lookAt(Vector3(camera.position.x-std::sin(a)*std::cos(b),camera.position.y+std::sin(b),camera.position.z-std::cos(a)*std::cos(b)));
 renderer.render(scene,camera);++frames;
 if(benchmark&&benchElapsed>2){benchTotal+=rawDt;++benchFrames;benchMin=std::min(benchMin,1./rawDt);benchMax=std::max(benchMax,1./rawDt);
 if(benchElapsed>=14){report+=QString("%1 | %2 x %3 | min %4 | avg %5 | max %6 FPS\n").arg(layered?"LAYERS":"SPHERE").arg(canvas.size().width()).arg(canvas.size().height()).arg(benchMin,0,'f',1).arg(benchFrames/benchTotal,0,'f',1).arg(benchMax,0,'f',1);if(stage==0&&hasLayers){stage=1;layered=true;applyMode();benchElapsed=benchTotal=0;benchFrames=0;benchMin=1e9;benchMax=0;}else{benchmark=false;QString path=QDir::current().filePath("threepp-benchmark.txt");QFile file(path);if(file.open(QIODevice::WriteOnly|QIODevice::Text)){file.write(report.toUtf8());file.close();}std::cout<<report.toStdString()<<"Report: "<<path.toStdString()<<std::endl;}}}
 if(timer.elapsed()>=1000){double elapsed=timer.restart();auto title=QString("MiniVR ThreePP | %1 | %2 FPS | %3 ms | B: benchmark | Space: layers").arg(layered?"LAYERS":"SPHERE").arg(frames*1000./elapsed,0,'f',1).arg(elapsed/frames,0,'f',1);if(benchmark)title+=" | TEST";std::cout<<title.toStdString()<<std::endl;
#ifdef _WIN32
 if(auto hwnd=GetActiveWindow())SetWindowTextW(hwnd,reinterpret_cast<LPCWSTR>(title.utf16()));
#endif
 frames=0;}
 });return 0;
}
