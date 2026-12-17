#include "panorama-shaders.h"
#include "frame-trace.h"
#include "card-ui.h"
#include "seam-motion.h"
#ifdef MINIVR_WITH_THREEPP
#include "threepp-backend.h"
#endif
#include <QtWidgets>
#include <QSignalBlocker>
#include "tile-stream.h"
#include "layer-depth.h"
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QOpenGLWidget>
#include <QSurfaceFormat>
#include <QImageReader>
#include <QElapsedTimer>
#include <QVector3D>
#include <QVector2D>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QtNetwork>
#include <QNetworkDiskCache>
#include <QStandardPaths>
#include <QSaveFile>
#include <QCryptographicHash>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QMediaDevices>
#include <QMediaRecorder>
#include <QMediaCaptureSession>
#include <QAudioInput>
#include <QMediaFormat>
#include <QAudioDevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <array>
#include <memory>
#include <functional>
#include <deque>

class InkOverlay final:public QWidget{
public:
 QJsonArray strokes;QJsonObject draft;float yaw=0,pitch=0,fov=75;
 explicit InkOverlay(QWidget *p):QWidget(p){setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_NoSystemBackground);setAttribute(Qt::WA_TranslucentBackground);}
 static QVector3D direction(QJsonArray a){float y=a.at(0).toDouble()*.01745329252f,p=a.at(1).toDouble()*.01745329252f;return {std::sin(y)*std::cos(p),std::sin(p),std::cos(y)*std::cos(p)};}
 QPointF project(QVector3D d,bool &ok)const{float y=yaw*.01745329252f,p=pitch*.01745329252f,cy=std::cos(y),sy=std::sin(y),cp=std::cos(p),sp=std::sin(p),x=cy*d.x()-sy*d.z(),z=sy*d.x()+cy*d.z(),v=cp*d.y()-sp*z;z=sp*d.y()+cp*z;ok=z>.02f;if(!ok)return {};float s=std::tan(fov*.00872664626f);return {width()*.5+x/z*height()*.5/s,height()*.5-v/z*height()*.5/s};}
 void paintEvent(QPaintEvent*)override{QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);auto all=strokes;if(!draft.isEmpty())all.append(draft);for(auto item:all){auto s=item.toObject();auto points=s["points"].toArray();QColor color(s["color"].toString());if(!color.isValid())continue;float size=qMax(1.,s["width"].toDouble()*height()/qMax(1.f,fov));painter.setPen(QPen(color,size,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));QVector3D prev;bool have=false;for(auto a:points){auto coords=a.toArray();if(coords.size()!=2)continue;auto d=direction(coords);bool ok=false;auto pos=project(d,ok);if(ok)painter.drawPoint(pos);if(have){float angle=std::acos(qBound(-1.f,QVector3D::dotProduct(prev,d),1.f));int n=qBound(1,int(std::ceil(angle/.01745329252f)),180);QPointF last;bool lastOk=false;for(int j=0;j<=n;++j){float t=float(j)/n;auto q=(prev*(1-t)+d*t).normalized();bool visible=false;auto point=project(q,visible);if(visible&&lastOk)painter.drawLine(last,point);last=point;lastOk=visible;}}prev=d;have=true;}}}
};
class Sphere final:public QOpenGLWidget,protected QOpenGLFunctions_3_3_Core {
 QOpenGLShaderProgram shader,layerShader;
 QString activeBackend="OpenGL";
 InkOverlay *ink=nullptr; bool brush=false,inking=false; QColor brushColor="#ff4040"; float brushWidth=.5f; QJsonArray inkPoints;
 FrameTrace trace;
#ifdef MINIVR_WITH_THREEPP
 std::unique_ptr<MiniThree::Backend> threeBackend;
 bool threeFailed=false;
 bool threeOwnsResources=false;
 bool preferThree=!qEnvironmentVariableIsSet("MINIVR_LEGACY_GL");
 void disableThree(QString reason){threeFailed=true;activeBackend="OpenGL";if(threeBackend){threeBackend->dispose(*this);threeBackend.reset();}if(layerDiagnostic)layerDiagnostic("ThreePP error: "+reason+". Restart with MINIVR_LEGACY_GL=1.");glBindFramebuffer(GL_FRAMEBUFFER,defaultFramebufferObject());}
#endif
 struct GpuLayer{GLuint vao=0,vbo=0;std::unique_ptr<QOpenGLTexture> image,mask;};
 std::vector<GpuLayer> gpuLayers;GLuint layerEbo=0;GLsizei layerIndexCount=0;
 std::unique_ptr<QOpenGLTexture> cleanBackdrop;
 QImage layerPhoto,layerDepth;QJsonObject layerEffects;
 LayerDepth::Prepared pendingLayers;bool layersChanged=false,layerReady=false,prepRunning=false,prepAgain=false;
 quint64 layerEpoch=0; QFutureWatcher<LayerDepth::Prepared> layerWatcher;
 void clearGpuLayers(){for(auto &l:gpuLayers){if(l.vbo)glDeleteBuffers(1,&l.vbo);if(l.vao)glDeleteVertexArrays(1,&l.vao);}gpuLayers.clear();if(layerEbo)glDeleteBuffers(1,&layerEbo);layerEbo=0;layerIndexCount=0;cleanBackdrop.reset();}
 void clearLayers(){seamPoints=SeamMotion::sphereSeam();++layerEpoch;layerPhoto={};layerDepth={};layerEffects={};pendingLayers={};layersChanged=true;prepAgain=false;update();}
 void scheduleLayers(){
  if(layerPhoto.isNull()||layerDepth.isNull()||strength<=0||projection!=360||stereo!=0||!layerEffects["parallaxEnabled"].toBool())return;
  if(prepRunning){prepAgain=true;return;}
  prepRunning=true;prepAgain=false;const auto epoch=layerEpoch;
  auto photo=layerPhoto,depth=layerDepth;auto fx=layerEffects;
  QString root=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);if(!root.isEmpty())root+="/prepared-layers";
  auto connection=std::make_shared<QMetaObject::Connection>();
  *connection=connect(&layerWatcher,&QFutureWatcher<LayerDepth::Prepared>::finished,this,[this,epoch,connection]{
   disconnect(*connection);prepRunning=false;auto result=layerWatcher.result();
   if(epoch==layerEpoch&&!result.layers.isEmpty()){if(layerDiagnostic)layerDiagnostic(QString("[%1] Подготовленные слои: %2").arg(result.cacheHit?"КЕШ":"РАСЧЁТ").arg(result.layers.size()));seamPoints=SeamMotion::sphereSeam();for(const auto &l:result.layers)for(qsizetype i=0;i+4<l.vertices.size();i+=5)if(l.vertices[i+3]<.00001f)seamPoints.append({l.vertices[i],l.vertices[i+1],l.vertices[i+2]});pendingLayers=std::move(result);layersChanged=true;update();}
   if(prepAgain)scheduleLayers();
  });
  layerWatcher.setFuture(QtConcurrent::run([photo,depth,fx,root]{return LayerDepth::cached(photo,depth,fx,root);}));
 }
 void uploadLayers(){
  clearGpuLayers();if(pendingLayers.layers.isEmpty())return;
  cleanBackdrop=makeTexture(pendingLayers.backdrop);
  glGenBuffers(1,&layerEbo);glBindBuffer(GL_ARRAY_BUFFER,layerEbo);glBufferData(GL_ARRAY_BUFFER,pendingLayers.indices.size()*sizeof(quint32),pendingLayers.indices.constData(),GL_STATIC_DRAW);glBindBuffer(GL_ARRAY_BUFFER,0);layerIndexCount=GLsizei(pendingLayers.indices.size());
  for(auto &l:pendingLayers.layers){GpuLayer g;g.image=makeTexture(l.image);g.mask=makeTexture(l.fillMask);if(!g.image||!g.mask){clearGpuLayers();return;}
   glGenVertexArrays(1,&g.vao);glGenBuffers(1,&g.vbo);glBindVertexArray(g.vao);glBindBuffer(GL_ARRAY_BUFFER,g.vbo);glBufferData(GL_ARRAY_BUFFER,l.vertices.size()*sizeof(float),l.vertices.constData(),GL_STATIC_DRAW);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,layerEbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,5*sizeof(float),nullptr);glEnableVertexAttribArray(1);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,5*sizeof(float),reinterpret_cast<void*>(3*sizeof(float)));glBindVertexArray(0);gpuLayers.push_back(std::move(g));
  }glBindBuffer(GL_ARRAY_BUFFER,0);
 }
 std::unique_ptr<QOpenGLTexture> texture;
 QImage pending; bool changed=false,ready=false;
 std::deque<TileStream::Patch> tilePatches; QImage legacyLookup; std::array<QPoint,64> legacySlots; TileStream::Level tileLevel; bool tilesChanged=false; std::unique_ptr<QOpenGLTexture> tileAtlas,tileLookup;
 std::unique_ptr<QOpenGLTexture> maps[3]; QImage mapImages[3]; bool mapAvailable[3]={false,false,false}; bool mapChanged[3]={false,false,false};
 std::array<float,12> depthLevels{};
 QTimer frameTimer; QElapsedTimer clock; QElapsedTimer fpsClock,animationClock,paintClock; qint64 paintNs=0; int paintCount=0; double cpuMs=0; float manualGain=1,rotationGain=1,windowStrength=0,autoAmplitude=0,autoSpeed=1; bool autoDepth=false,autoRotation=false; float rotationRate=0,autoPhase=0; bool hideSeam=false; int rotationDirection=1; QVector<QVector3D> seamPoints=SeamMotion::sphereSeam(); QVector2D pointer,pointerSmooth,windowOffset,windowVelocity; int frames=0; QString gpuInfo; double fps=0, frameMs=0; QVector3D shift,targetShift,shiftVelocity; float strength=0,nonlinear=0,water=0,foliage=0,waterSpeed=1,foliageSpeed=1; int depthMode=1; bool dragging=false;
 std::unique_ptr<QOpenGLTexture> makeTexture(QImage im){if(im.isNull())return {};GLint max=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max);if(im.width()>max||im.height()>max)im=im.scaled(max,max,Qt::KeepAspectRatio,Qt::SmoothTransformation);auto t=std::make_unique<QOpenGLTexture>(im.convertToFormat(QImage::Format_RGBA8888),QOpenGLTexture::DontGenerateMipMaps);t->setWrapMode(QOpenGLTexture::DirectionS,QOpenGLTexture::Repeat);t->setWrapMode(QOpenGLTexture::DirectionT,QOpenGLTexture::ClampToEdge);t->setMinMagFilters(QOpenGLTexture::Linear,QOpenGLTexture::Linear);return t;}
 void requestMotion(){if(!frameTimer.isActive()){animationClock.invalidate();frameTimer.start(16);}update();}
 bool motionActive()const{return remoteMoving||(autoRotation&&!locked&&!dragging)||particleCount>0||fog>0||cycle||(water>0&&mapAvailable[1])||(foliage>0&&mapAvailable[2])||(strength>0&&mapAvailable[0]&&depthMode!=0&&projection==360&&stereo==0&&(!locked&&!dragging)&&(pointer.lengthSquared()>0.000001f||pointerSmooth.lengthSquared()>0.000001f||windowOffset.lengthSquared()>0.000001f||windowVelocity.lengthSquared()>0.000001f||shift.lengthSquared()>0.000001f||windowStrength>0));}
 void animate(){if(motionActive())update();else{frameTimer.stop();animationClock.invalidate();}}
 SeamMotion::Result limitView(float y,float p){
  if(!hideSeam||projection!=360||stereo!=0)return {y,p,false};
  return SeamMotion::limit(yaw,pitch,y,p,[this](float a,float b){return SeamMotion::penetration(seamPoints,dragging?QVector3D{}:shift,a,b,fov,width(),height());});
 }
public:
 void clearRemoteView(){remoteMoving=false;remoteStamp.clear();locked=false;}
 void setRemoteView(QString stamp,float y,float p,float f){locked=true;if(stamp==remoteStamp)return;remoteStamp=stamp;remoteFrom={yaw,pitch,fov};remoteTo={yaw+float(std::remainder(double(y-yaw),360.)),p,f};remoteClock.start();remoteMoving=true;requestMotion();}
private:
 void advanceMotion(){
  if(remoteMoving){float t=qBound(0.f,float(remoteClock.elapsed())/350.f,1.f);float e=t*t*(3-2*t);auto v=remoteFrom+(remoteTo-remoteFrom)*e;yaw=v.x();pitch=v.y();fov=v.z();if(t>=1)remoteMoving=false;}
  float dt=animationClock.isValid()?qBound(0.f,float(animationClock.nsecsElapsed())/1e9f,.05f):1.f/60;
  animationClock.start();
  if(autoRotation&&!locked&&!dragging){auto next=limitView(yaw+rotationDirection*rotationRate*dt,pitch);yaw=std::remainder(next.yaw,360.f);pitch=next.pitch;if(next.blocked){rotationDirection=-rotationDirection;trace.event("seam_bounce",yaw);}}
  bool eligible=!locked&&!dragging&&depthMode!=0&&projection==360&&stereo==0&&mapAvailable[0]&&strength>0;
  if(!eligible){shift={};pointerSmooth={};windowOffset={};windowVelocity={};if(!motionActive()){frameTimer.stop();animationClock.invalidate();}return;}
  pointerSmooth+=(pointer-pointerSmooth)*(1-std::exp(-dt*7));
  QVector2D target(pointerSmooth.x()*(1-.24f*pointerSmooth.x()*pointerSmooth.x())*.9f,pointerSmooth.y()*(1-.24f*pointerSmooth.y()*pointerSmooth.y())*.54f);
  const float omega=10,decay=std::exp(-omega*dt);
  auto change=windowOffset-target,term=windowVelocity+omega*change;
  windowOffset=target+(change+term*dt)*decay;windowVelocity=(windowVelocity-omega*term*dt)*decay;
  float amount=strength*(1+windowStrength*.8f),sway=autoDepth&&autoRotation?amount*autoAmplitude*rotationGain:0;
  if(sway>0)autoPhase=std::fmod(autoPhase+dt*autoSpeed*.78539816339f,6.28318530718f);
  QVector3D desired(pointerSmooth.x()*amount*manualGain*.35f+std::sin(autoPhase)*sway*.85f+windowOffset.x()*manualGain,
  pointerSmooth.y()*amount*manualGain*.2f+std::sin(autoPhase*.65f+.4f)*sway*.18f+windowOffset.y()*manualGain,
  std::cos(autoPhase)*sway*.2f+windowStrength*amount*.12f*manualGain);
  shift=SeamMotion::smooth(shift,SeamMotion::world(desired,yaw),dt);
  if(!motionActive()){frameTimer.stop();animationClock.invalidate();}
 }

 GLuint vao=0; QPointF last;
 QOpenGLShaderProgram particleShader; bool particleReady=false; int particleKind=0,particleCount=0;float particleSpeed=1,particleWind=0,particleOpacity=.8f,fog=0,fogHeight=0,stars=0,dayPhase=.65f,dayCycleSeconds=180,beam=0;bool day=false,cycle=false;QVector3D sunDirection{0,0,1};
public:
 std::function<void(QString)> layerDiagnostic;
 float yaw=0,pitch=0,fov=75; int projection=360,stereo=0; bool locked=false;
 QString remoteStamp; QVector3D remoteFrom,remoteTo; QElapsedTimer remoteClock; bool remoteMoving=false;
 std::function<void(QJsonObject)> inkFinished;
 void configureInk(bool enabled,QColor color,float width){brush=enabled;brushColor=color;brushWidth=width;if(!brush){inking=false;inkPoints={};ink->draft={};ink->update();}setCursor(brush?Qt::CrossCursor:Qt::ArrowCursor);}
 void setInk(QJsonArray strokes){if(ink->strokes!=strokes){ink->strokes=strokes;ink->update();}}
 QJsonArray inkPoint(QPointF pos){float s=std::tan(fov*.00872664626f),y=yaw*.01745329252f,p=pitch*.01745329252f;QVector3D d(float((pos.x()-width()*.5)*2/qMax(1,height()))*s,float((height()*.5-pos.y())*2/qMax(1,height()))*s,1);float cp=std::cos(p),sp=std::sin(p),cy=std::cos(y),sy=std::sin(y);d={d.x(),cp*d.y()+sp*d.z(),-sp*d.y()+cp*d.z()};d={cy*d.x()+sy*d.z(),d.y(),-sy*d.x()+cy*d.z()};d.normalize();return {std::atan2(d.x(),d.z())*57.295779513,std::asin(qBound(-1.f,d.y(),1.f))*57.295779513};}
 void appendInk(QPointF pos){if(inkPoints.size()>=400)return;inkPoints.append(inkPoint(pos));ink->draft={{"color",brushColor.name()},{"width",brushWidth},{"points",inkPoints}};ink->update();}
 explicit Sphere(QWidget *p=nullptr):QOpenGLWidget(p){ink=new InkOverlay(this);ink->show();setMinimumSize(400,300);setMouseTracking(true);clock.start();fpsClock.start();trace.open();frameTimer.setTimerType(Qt::PreciseTimer);connect(this,&QOpenGLWidget::frameSwapped,this,[this]{++frames;trace.swap();if(frameTimer.isActive()&&motionActive())update();});connect(&frameTimer,&QTimer::timeout,this,[this]{animate();});}
 ~Sphere(){if(context()){makeCurrent();trace.dispose(*this);
#ifdef MINIVR_WITH_THREEPP
 if(threeBackend){threeBackend->dispose(*this);threeBackend.reset();}
#endif
 clearGpuLayers();texture.reset();tileAtlas.reset();tileLookup.reset();for(auto &m:maps)m.reset();if(vao)glDeleteVertexArrays(1,&vao);doneCurrent();}}
 void resetTiles(TileStream::Level l={}){tilePatches.clear();tileLevel=l;tilesChanged=true;update();}
 void pushTile(TileStream::Patch p){for(auto it=tilePatches.begin();it!=tilePatches.end();++it)if(it->slot==p.slot){tilePatches.erase(it);break;}tilePatches.push_back(std::move(p));update();}
 bool hasLayerPhoto()const{return !layerPhoto.isNull();}
 void baseImage(QImage im){pending=std::move(im);changed=true;update();}
 void image(QImage im){if(im.isNull())clearLayers();else{layerPhoto=im;scheduleLayers();}baseImage(std::move(im));}
 void computeDepthLevels(const QImage &im){
  std::array<int,256> histogram{};auto gray=im.convertToFormat(QImage::Format_Grayscale8);int total=0;
  for(int y=0;y<gray.height();y+=2){const auto *line=gray.constScanLine(y);for(int x=0;x<gray.width();x+=2){++histogram[line[x]];++total;}}
  int bin=0,sum=histogram[0];for(int i=0;i<12;i++){int target=int((i+.5)*total/12.0);while(bin<255&&sum<target)sum+=histogram[++bin];depthLevels[i]=total?bin/255.f:i/11.f;}
 }
 void effectMap(int i,QImage im){if(i<0||i>2)return;if(i==0&&!im.isNull()&&im.width()!=2*im.height())im={};if(im.width()>2048)im=im.scaledToWidth(2048,Qt::SmoothTransformation);if(i==0){computeDepthLevels(im);layerDepth=im;scheduleLayers();}mapAvailable[i]=!im.isNull();mapImages[i]=std::move(im);mapChanged[i]=true;if(!mapImages[i].isNull())requestMotion();else update();}
 void setAutoRotation(bool on,float speed=0){autoRotation=on&&speed>0;rotationRate=speed;if(autoRotation)requestMotion();}
 void resetEffects(){setInk({});inking=false;inkPoints={};ink->draft={};ink->update();remoteMoving=false;remoteStamp.clear();clearLayers();for(int i=0;i<3;i++)effectMap(i,{});strength=water=foliage=fog=stars=beam=0;autoDepth=false;autoRotation=false;autoPhase=0;hideSeam=false;rotationDirection=1;pointer={};pointerSmooth={};windowOffset={};windowVelocity={};animationClock.invalidate();particleCount=particleKind=0;day=cycle=false;shift=targetShift=shiftVelocity={};dragging=false;frameTimer.stop();update();}
 void effects(QJsonObject fx){layerEffects=fx;hideSeam=fx["hideSeamDuringRotation"].toBool();auto n=[&](const char*k,double d){auto v=fx.value(k);return v.isString()?v.toString().toDouble():v.toDouble(d);};strength=fx["parallaxEnabled"].toBool()?qBound(0.,n("parallaxStrength",0),100.)/100.:0;
 manualGain=qBound(0.,n("parallaxMotionStrength",100),200.)/100.;rotationGain=qBound(0.,n("parallaxRotationStrength",100),200.)/100.;windowStrength=fx["parallaxDepthWindow"].toBool()?qBound(0.,n("parallaxDepthWindowStrength",50),100.)/100.:0;autoDepth=strength>0&&fx["rotation"].toBool()&&fx["parallaxAuto"].toBool(true);autoAmplitude=qBound(0.,n("parallaxAutoAmplitude",35),100.)/100.;autoSpeed=qBound(.1,n("parallaxAutoSpeed",.6),3.);nonlinear=fx["parallaxNonlinear"].toBool()?qBound(0.,n("parallaxNonlinearStrength",50),100.)/100.:0;water=fx["parallaxWaterMotion"].toBool()?qBound(0.,n("parallaxWaterStrength",45),100.)/100.:0;foliage=fx["parallaxMicroMotion"].toBool()?qBound(0.,n("parallaxMicroMotionStrength",60),100.)/100.:0;waterSpeed=qBound(.1,n("parallaxWaterSpeed",1),5.);foliageSpeed=qBound(.1,n("parallaxMicroMotionSpeed",1),5.);QStringList kinds={"none","rain","snow","leaves","insects","dust","birds","bubbles"};particleKind=int(qMax<qsizetype>(0,kinds.indexOf(fx["particles"].toString())));if(!particleKind&&fx["fireflies"].toBool())particleKind=4;double density=qBound(0.,n("density",0),100.);if(particleKind==4&&fx["fireflies"].toBool())density=qMax(density,qBound(0.,n("fireflyDensity",40),100.));particleCount=particleKind?int(density*(particleKind==1?8:particleKind==6?.4:4)):0;
 particleSpeed=qBound(.1,n("speed",1),4.);particleWind=qBound(-8.,n("wind",0),8.);particleOpacity=qBound(0.,n("opacity",80),100.)/100.;
 fog=fx["fog"].toBool()?qBound(0.,n("fogDensity",40),100.)/100.:0;fogHeight=qBound(-10.,n("fogHeight",0),10.);
 stars=fx["stars"].toBool()?qBound(0.,n("starDensity",55),100.)/100.:0;
 day=fx["timeOfDay"].toBool();cycle=day&&fx["dayCycle"].toBool();dayPhase=qBound(0.,n("dayPhase",65),100.)/100.;dayCycleSeconds=qBound(30.,n("dayCycleSeconds",180),3600.);
 beam=fx["lightBeams"].toBool()?qBound(0.,n("beamIntensity",40),100.)/100.:0;float sy=n("sunYaw",0)*.0174532925f,sp=n("sunPitch",35)*.0174532925f;sunDirection=QVector3D(std::sin(sy)*std::cos(sp),std::sin(sp),std::cos(sy)*std::cos(sp));
 scheduleLayers();clock.restart();requestMotion();}
 void setDepthMode(int m){depthMode=m;requestMotion();}
 int layerCount()const{
#ifdef MINIVR_WITH_THREEPP
 if(threeBackend)return threeBackend->layerCount();
#endif
 return int(gpuLayers.size());}
 bool interacting()const{return dragging;}
 QString tracePath()const{return trace.path;}
 void traceEvent(const char* name,double ms){trace.event(name,ms);}
 QString diagnostics(){const auto elapsed=fpsClock.restart();if(elapsed>0){fps=frames*1000.0/elapsed;frameMs=frames?double(elapsed)/frames:0;}frames=0;if(paintCount)cpuMs=double(paintNs)/paintCount/1e6;paintCount=0;paintNs=0;return activeBackend+" | "+gpuInfo+QString(" | FPS: %1 | Интервал: %2 мс | CPU submit: %3 мс").arg(fps,0,'f',1).arg(frameMs,0,'f',1).arg(cpuMs,0,'f',2);}
protected:
 void initializeGL() override{
  initializeOpenGLFunctions();trace.init(*this);
  auto glText=[this](GLenum key){auto p=glGetString(key);return p?QString::fromLatin1(reinterpret_cast<const char*>(p)):QString("Unknown");};
  gpuInfo=QString("%1 | %2 | OpenGL %3").arg(glText(GL_VENDOR),glText(GL_RENDERER),glText(GL_VERSION));
  ready=shader.addShaderFromSourceCode(QOpenGLShader::Vertex,MiniShaders::baseVertex) &&
  shader.addShaderFromSourceCode(QOpenGLShader::Fragment,MiniShaders::baseFragment) && shader.link();
  particleReady=particleShader.addShaderFromSourceCode(QOpenGLShader::Vertex,MiniShaders::particleVertex)&&particleShader.addShaderFromSourceCode(QOpenGLShader::Fragment,MiniShaders::particleFragment)&&particleShader.link();
  layerReady=layerShader.addShaderFromSourceCode(QOpenGLShader::Vertex,MiniShaders::layerVertex) && layerShader.addShaderFromSourceCode(QOpenGLShader::Fragment,MiniShaders::layerFragment)&&layerShader.link();
  if(!layerReady&&layerDiagnostic)layerDiagnostic("Ошибка шейдера слоёв: "+layerShader.log());
  glGenVertexArrays(1,&vao);
 }
 void paintGL() override{
  advanceMotion();ink->setGeometry(rect());if(ink->yaw!=yaw||ink->pitch!=pitch||ink->fov!=fov){ink->yaw=yaw;ink->pitch=pitch;ink->fov=fov;if(!ink->strokes.isEmpty()||inking)ink->update();}
  trace.begin(*this,int(changed)|int(tilesChanged||!tilePatches.empty())*2|int(layersChanged)*4|int(mapChanged[0]||mapChanged[1]||mapChanged[2])*8);
  struct TraceScope{std::function<void()> finish;~TraceScope(){finish();}} traceScope{[this]{trace.end(*this,activeBackend,yaw,pitch,qRound(width()*devicePixelRatioF()),qRound(height()*devicePixelRatioF()),layerCount(),dragging);}};
  QElapsedTimer stage;stage.start();
  paintClock.start();struct PaintScope{QElapsedTimer &clock;qint64 &ns;int &count;~PaintScope(){ns+=clock.nsecsElapsed();++count;}} measure{paintClock,paintNs,paintCount};
  glClearColor(.025f,.04f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);
  if(!ready){QPainter p(this);p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,"OpenGL shader initialization failed");return;}
#ifdef MINIVR_WITH_THREEPP
  if(preferThree&&!threeFailed&&!threeBackend){try{threeBackend=std::make_unique<MiniThree::Backend>();threeBackend->initialize(qMax(1,width()),qMax(1,height()));threeOwnsResources=true;}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
  if(changed){
#ifdef MINIVR_WITH_THREEPP
   if(threeBackend){try{threeBackend->setImage(pending);}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
   #ifdef MINIVR_WITH_THREEPP
   if(!threeOwnsResources)
#endif
   texture=makeTexture(pending);pending={};changed=false;
  }
  for(int i=0;i<3;i++)if(mapChanged[i]){
#ifdef MINIVR_WITH_THREEPP
   if(threeBackend){try{threeBackend->setMap(i,mapImages[i]);}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
   #ifdef MINIVR_WITH_THREEPP
   if(!threeOwnsResources)
#endif
   maps[i]=makeTexture(mapImages[i]);mapImages[i]={};mapChanged[i]=false;}
  trace.uploadMs=stage.nsecsElapsed()/1e6;stage.restart();
  if(tilesChanged){
#ifdef MINIVR_WITH_THREEPP
   if(threeBackend)threeBackend->resetTiles(tileLevel);
   if(!threeOwnsResources)
#endif
   {
    tileAtlas.reset();tileLookup.reset();legacyLookup={};legacySlots.fill(QPoint(-1,-1));
    if(tileLevel.cols>0&&tileLevel.rows>0){
     legacyLookup=QImage(tileLevel.cols,tileLevel.rows,QImage::Format_RGBA8888);legacyLookup.fill(Qt::transparent);
     tileLookup=makeTexture(legacyLookup);tileLookup->setMinMagFilters(QOpenGLTexture::Nearest,QOpenGLTexture::Nearest);
     tileAtlas=std::make_unique<QOpenGLTexture>(QOpenGLTexture::Target2D);tileAtlas->setSize(4096,4096);tileAtlas->setFormat(QOpenGLTexture::RGBA8_UNorm);tileAtlas->allocateStorage(QOpenGLTexture::RGBA,QOpenGLTexture::UInt8);tileAtlas->setMinMagFilters(QOpenGLTexture::Linear,QOpenGLTexture::Linear);tileAtlas->setWrapMode(QOpenGLTexture::ClampToEdge);
    }
   }
   tilesChanged=false;
  }
#ifdef MINIVR_WITH_THREEPP
  if(threeBackend){while(!tilePatches.empty()){threeBackend->pushTile(std::move(tilePatches.front()));tilePatches.pop_front();}}
  else if(!threeOwnsResources)
#endif
  if(tileAtlas&&tileLookup&&!tilePatches.empty()){
   QElapsedTimer budget;budget.start();int count=0;tileAtlas->bind(4);
   while(!tilePatches.empty()&&count<2&&(count==0||budget.nsecsElapsed()<2000000)){
    auto p=std::move(tilePatches.front());tilePatches.pop_front();if(p.slot<0||p.slot>=64||!legacyLookup.rect().contains(p.x,p.y)||p.image.isNull())continue;
    auto prev=legacySlots[p.slot];if(legacyLookup.rect().contains(prev))legacyLookup.setPixelColor(prev,Qt::transparent);
    auto im=p.image.convertToFormat(QImage::Format_RGBA8888);glTexSubImage2D(GL_TEXTURE_2D,0,p.slot%8*512,p.slot/8*512,im.width(),im.height(),GL_RGBA,GL_UNSIGNED_BYTE,im.constBits());
    legacySlots[p.slot]=QPoint(p.x,p.y);legacyLookup.setPixelColor(p.x,p.y,QColor(p.slot%8,p.slot/8,0,255));++count;
   }
   tileAtlas->release(4);tileLookup->bind(5);glTexSubImage2D(GL_TEXTURE_2D,0,0,0,legacyLookup.width(),legacyLookup.height(),GL_RGBA,GL_UNSIGNED_BYTE,legacyLookup.constBits());tileLookup->release(5);
   if(!tilePatches.empty())update();
  }
  trace.tileMs=stage.nsecsElapsed()/1e6;stage.restart();
  if(layersChanged){
#ifdef MINIVR_WITH_THREEPP
   if(threeBackend){try{threeBackend->setLayers(pendingLayers);}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
   #ifdef MINIVR_WITH_THREEPP
   if(!threeOwnsResources)
#endif
   if(layerReady)uploadLayers();pendingLayers={};layersChanged=false;
  }
  trace.layerMs=stage.nsecsElapsed()/1e6;stage.restart();
  bool layered=layerReady&&depthMode==1&&strength>0&&projection==360&&stereo==0&&!gpuLayers.empty()&&cleanBackdrop;
  activeBackend="OpenGL";
#ifdef MINIVR_WITH_THREEPP
  if(threeBackend){
   if(!threeBackend->hasImage()){activeBackend="ThreePP";return;}
   layered=depthMode==1&&strength>0&&projection==360&&stereo==0;
   MiniThree::Frame f;f.yaw=yaw;f.pitch=pitch;f.fov=fov;f.phase=float(clock.elapsed())/1000.f;f.projection=projection;f.stereo=stereo;f.depthMode=depthMode;f.strength=strength;f.nonlinear=nonlinear;f.depthLevels=depthLevels;f.layered=layered;
   f.shift=locked||dragging?QVector3D{}:shift;
   f.water=water;f.foliage=foliage;f.waterSpeed=waterSpeed;f.foliageSpeed=foliageSpeed;f.fog=fog;f.fogHeight=fogHeight;f.stars=stars;f.day=int(day);f.dayPhase=cycle?std::fmod(dayPhase+f.phase/dayCycleSeconds,1.f):dayPhase;f.beam=beam;f.sun=sunDirection;
   f.particleKind=particleKind;f.particleCount=particleCount;f.particleSpeed=particleSpeed;f.particleWind=particleWind;f.particleOpacity=particleOpacity;f.tileW=tileLevel.w;f.tileH=tileLevel.h;
   try{if(threeBackend->draw(*this,defaultFramebufferObject(),qRound(width()*devicePixelRatioF()),qRound(height()*devicePixelRatioF()),f)){activeBackend="ThreePP";trace.tileMs+=threeBackend->lastTileMs();trace.layerMs+=threeBackend->lastLayerMs();trace.renderMs=qMax(0.,stage.nsecsElapsed()/1e6-threeBackend->lastTileMs()-threeBackend->lastLayerMs()); if(threeBackend->lastTileCount())trace.event("gpu_tile_upload",threeBackend->lastTileMs());if(threeBackend->lastLayerMs()>0.1)trace.event("gpu_layer_stage",threeBackend->lastLayerMs());if(threeBackend->workPending())update();return;}disableThree("framebuffer presentation failed");}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}
  }
#endif
  if(!texture){
#ifdef MINIVR_WITH_THREEPP
   if(threeFailed&&threeOwnsResources){activeBackend="ThreePP error";QPainter p(this);p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,"ThreePP error. Restart with MINIVR_LEGACY_GL=1.");}
#endif
   return;
  }
  glBindFramebuffer(GL_FRAMEBUFFER,defaultFramebufferObject());glViewport(0,0,qRound(width()*devicePixelRatioF()),qRound(height()*devicePixelRatioF()));glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
  auto *baseTexture=layered?cleanBackdrop.get():texture.get();
  shader.bind();baseTexture->bind(0);shader.setUniformValue("layerBackdrop",int(layered));shader.setUniformValue("photo",0);shader.setUniformValue("yaw",yaw*.0174532925f);shader.setUniformValue("pitch",pitch*.0174532925f);shader.setUniformValue("scale",std::tan(fov*.00872664625f));shader.setUniformValue("aspect",float(width())/qMax(1,height()));shader.setUniformValue("projection",projection);shader.setUniformValue("stereo",stereo);
  shader.setUniformValueArray("depthLevels",depthLevels.data(),12,1);shader.setUniformValue("depthMode",depthMode);shader.setUniformValue("strength",strength);shader.setUniformValue("nonlinear",nonlinear);
  float time=float(clock.elapsed())/1000.f;shader.setUniformValue("phase",time);
  QVector3D cameraShift=locked||dragging?QVector3D{}:shift;shader.setUniformValue("shift",cameraShift);
  shader.setUniformValue("fogAmount",fog);shader.setUniformValue("fogHeight",fogHeight);shader.setUniformValue("starAmount",stars);shader.setUniformValue("dayEnabled",int(day));shader.setUniformValue("dayPhase",cycle?std::fmod(dayPhase+time/dayCycleSeconds,1.f):dayPhase);shader.setUniformValue("beamAmount",beam);shader.setUniformValue("sunDirection",sunDirection);shader.setUniformValue("waterAmount",water);shader.setUniformValue("foliageAmount",foliage);shader.setUniformValue("waterSpeed",waterSpeed);shader.setUniformValue("foliageSpeed",foliageSpeed);
  const char* names[]={"depthMap","waterMap","foliageMap"};const char* flags[]={"hasDepth","hasWater","hasFoliage"};
  for(int i=0;i<3;i++){shader.setUniformValue(names[i],i+1);bool enabled=maps[i]&&projection==360&&stereo==0&&(i==0?strength>0:i==1?water>0:foliage>0);shader.setUniformValue(flags[i],int(enabled));if(maps[i])maps[i]->bind(i+1);}
  shader.setUniformValue("hasTiles",int(!layered&&bool(tileAtlas)&&bool(tileLookup)&&tileAtlas->width()==4096));shader.setUniformValue("tileAtlas",4);shader.setUniformValue("tileLookup",5);shader.setUniformValue("tileDimensions",QVector2D(tileLevel.w,tileLevel.h));if(tileAtlas)tileAtlas->bind(4);if(tileLookup)tileLookup->bind(5);
  glBindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);glBindVertexArray(0);for(int i=0;i<3;i++)if(maps[i])maps[i]->release(i+1);if(tileAtlas)tileAtlas->release(4);if(tileLookup)tileLookup->release(5);baseTexture->release(0);shader.release();
  if(layered){
   glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
   layerShader.bind();texture->bind(0);layerShader.setUniformValue("photo",0);layerShader.setUniformValue("layerImage",6);layerShader.setUniformValue("fillMask",7);
   layerShader.setUniformValue("yaw",yaw*.0174532925f);layerShader.setUniformValue("pitch",pitch*.0174532925f);layerShader.setUniformValue("scale",std::tan(fov*.00872664625f));layerShader.setUniformValue("aspect",float(width())/qMax(1,height()));layerShader.setUniformValue("shift",cameraShift);
   layerShader.setUniformValue("phase",time);layerShader.setUniformValue("dayEnabled",int(day));layerShader.setUniformValue("dayPhase",cycle?std::fmod(dayPhase+time/dayCycleSeconds,1.f):dayPhase);layerShader.setUniformValue("fogAmount",fog);layerShader.setUniformValue("fogHeight",fogHeight);layerShader.setUniformValue("beamAmount",beam);layerShader.setUniformValue("sunDirection",sunDirection);
   layerShader.setUniformValue("waterAmount",water);layerShader.setUniformValue("foliageAmount",foliage);layerShader.setUniformValue("waterSpeed",waterSpeed);layerShader.setUniformValue("foliageSpeed",foliageSpeed);layerShader.setUniformValue("waterMap",2);layerShader.setUniformValue("foliageMap",3);layerShader.setUniformValue("hasWater",int(bool(maps[1])&&water>0));layerShader.setUniformValue("hasFoliage",int(bool(maps[2])&&foliage>0));if(maps[1])maps[1]->bind(2);if(maps[2])maps[2]->bind(3);
   layerShader.setUniformValue("hasTiles",int(bool(tileAtlas)&&bool(tileLookup)&&tileAtlas->width()==4096));layerShader.setUniformValue("tileAtlas",4);layerShader.setUniformValue("tileLookup",5);layerShader.setUniformValue("tileDimensions",QVector2D(tileLevel.w,tileLevel.h));if(tileAtlas)tileAtlas->bind(4);if(tileLookup)tileLookup->bind(5);
   for(auto &l:gpuLayers){l.image->bind(6);l.mask->bind(7);glBindVertexArray(l.vao);glDrawElements(GL_TRIANGLES,layerIndexCount,GL_UNSIGNED_INT,nullptr);l.mask->release(7);l.image->release(6);}
   glBindVertexArray(0);if(maps[1])maps[1]->release(2);if(maps[2])maps[2]->release(3);if(tileAtlas)tileAtlas->release(4);if(tileLookup)tileLookup->release(5);texture->release(0);layerShader.release();glDisable(GL_BLEND);
  }
  if(particleReady&&particleCount>0&&projection==360&&stereo==0){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glEnable(GL_PROGRAM_POINT_SIZE);particleShader.bind();particleShader.setUniformValue("yaw",yaw*.0174532925f);particleShader.setUniformValue("pitch",pitch*.0174532925f);particleShader.setUniformValue("scale",std::tan(fov*.00872664625f));particleShader.setUniformValue("aspect",float(width())/qMax(1,height()));particleShader.setUniformValue("phase",time);particleShader.setUniformValue("speed",particleSpeed);particleShader.setUniformValue("wind",particleWind);particleShader.setUniformValue("opacity",particleOpacity);particleShader.setUniformValue("pixels",float(height()*devicePixelRatioF())/600.f);particleShader.setUniformValue("kind",particleKind);glBindVertexArray(vao);glDrawArrays(GL_POINTS,0,particleCount);glBindVertexArray(0);particleShader.release();glDisable(GL_PROGRAM_POINT_SIZE);glDisable(GL_BLEND);}
  trace.renderMs=stage.nsecsElapsed()/1e6;
 }
 void mousePressEvent(QMouseEvent*e)override{if(brush&&e->button()==Qt::LeftButton){inking=true;inkPoints={};appendInk(e->position());return;}last=e->position();dragging=!locked&&e->button()==Qt::LeftButton;if(dragging){shift={};pointerSmooth={};windowOffset={};windowVelocity={};update();}}
 void mouseMoveEvent(QMouseEvent*e)override{if(inking){appendInk(e->position());return;}trace.mouse();if(locked)return;
  auto pos=e->position();pointer=QVector2D(qBound(-1.f,float(2*pos.x()/qMax(1,width())-1),1.f),qBound(-1.f,float(1-2*pos.y()/qMax(1,height())),1.f));
  if(dragging&&(e->buttons()&Qt::LeftButton)){auto d=pos-last;auto next=limitView(yaw-float(d.x())*.12f,qBound(-85.f,pitch+float(d.y())*.12f,85.f));yaw=std::remainder(next.yaw,360.f);pitch=next.pitch;if(next.blocked)trace.event("seam_drag_block",yaw);update();}
  else if(depthMode&&strength>0&&projection==360&&stereo==0)requestMotion();
  last=pos;
 }
 void leaveEvent(QEvent*e)override{pointer={};if(strength>0)requestMotion();QOpenGLWidget::leaveEvent(e);}
 void mouseReleaseEvent(QMouseEvent*)override{if(inking){inking=false;auto stroke=ink->draft;ink->draft={};ink->update();if(inkFinished)inkFinished(stroke);return;}dragging=false;if(strength>0||autoRotation)requestMotion();}
 void wheelEvent(QWheelEvent*e)override{if(!locked){fov=qBound(30.f,fov-e->angleDelta().y()/120.f*5,95.f);update();}}
};

class Window final:public QMainWindow{
 struct DecodedImage{QImage image;QString info,error;double ms=0;};
 static DecodedImage decodeImage(QByteArray bytes,bool ok,int limit){
  QElapsedTimer t;t.start();DecodedImage d;if(!ok){d.error="сетевой запрос не выполнен";return d;}
  QBuffer buffer(&bytes);buffer.open(QIODevice::ReadOnly);QImageReader reader(&buffer);reader.setDecideFormatFromContent(true);auto size=reader.size();d.info=QString("Декодер: %1; размер %2 x %3").arg(QString::fromLatin1(reader.format())).arg(size.width()).arg(size.height());
  if(size.isValid()&&(size.width()>limit||size.height()>limit)){size.scale(limit,limit,Qt::KeepAspectRatio);reader.setScaledSize(size);}
  d.image=reader.read();d.error=reader.errorString();if(!d.image.isNull())d.image=d.image.convertToFormat(QImage::Format_RGBA8888);d.ms=t.nsecsElapsed()/1e6;return d;
 }
 QNetworkAccessManager net;
 QNetworkDiskCache *diskCache=nullptr; QString mediaCacheDir; quint64 mediaSerial=0,guideSerial=0; 
 void setupCache(){
  auto root=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);if(root.isEmpty())return;
  QDir().mkpath(root);mediaCacheDir=root+"/media";QDir().mkpath(mediaCacheDir);
  diskCache=new QNetworkDiskCache(&net);diskCache->setCacheDirectory(root+"/http");QSettings settings;diskCache->setMaximumCacheSize(settings.value("cache/httpBytes",qint64(8)*1024*1024*1024).toLongLong());net.setCache(diskCache);
 }
 void cacheSettings(){
  if(!diskCache)return;QDialog dlg(this);dlg.setWindowTitle("Кеш MiniVR");auto *l=new QVBoxLayout(&dlg);
  qint64 mediaBytes=0;for(auto f:QDir(mediaCacheDir).entryInfoList(QDir::Files))mediaBytes+=f.size();
  l->addWidget(new QLabel(QString("HTTP: %1 МБ | Аудио: %2 МБ").arg(diskCache->cacheSize()/1048576).arg(mediaBytes/1048576)));
  auto *path=new QLineEdit(diskCache->cacheDirectory());path->setReadOnly(true);l->addWidget(path);
  auto *limit=new QSpinBox;limit->setRange(1,128);limit->setSuffix(" ГБ HTTP");limit->setValue(int(diskCache->maximumCacheSize()/1073741824));l->addWidget(limit);
  connect(limit,&QSpinBox::valueChanged,&dlg,[this](int n){auto bytes=qint64(n)*1073741824;diskCache->setMaximumCacheSize(bytes);QSettings().setValue("cache/httpBytes",bytes);});
  auto *clear=new QPushButton("Очистить HTTP-кеш, слои и неиспользуемое аудио");l->addWidget(clear);connect(clear,&QPushButton::clicked,&dlg,[this,&dlg]{diskCache->clear();auto root=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);if(!root.isEmpty())QDir(root+"/prepared-layers").removeRecursively();for(auto f:QDir(mediaCacheDir).entryInfoList(QDir::Files)){auto p=f.absoluteFilePath();if(audio.source().toLocalFile()!=p&&music.source().toLocalFile()!=p)QFile::remove(p);}dlg.accept();});dlg.exec();
 }
 void cachedAudio(QUrl u,std::function<void(QUrl)> done){
  if(mediaCacheDir.isEmpty()||!mediaAllowed(u)){done(u);return;}
  auto key=QString::fromLatin1(QCryptographicHash::hash(u.toEncoded(),QCryptographicHash::Sha256).toHex());
  auto suffix=QFileInfo(u.path()).suffix().toLower();if(!QStringList{"mp3","wav","ogg","opus","m4a","aac","flac","webm"}.contains(suffix))suffix="audio";
  auto file=mediaCacheDir+"/"+key+"."+suffix;
  if(QFileInfo(file).size()>0){log(QString("[КЕШ] Аудио | %1 | %2 bytes").arg(safeUrl(u)).arg(QFileInfo(file).size()));done(QUrl::fromLocalFile(file));return;}
  QNetworkRequest req(u);req.setTransferTimeout(120000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);req.setAttribute(QNetworkRequest::CacheSaveControlAttribute,false);
  auto *r=net.get(req);auto out=std::make_shared<QSaveFile>(file);bool opened=out->open(QIODevice::WriteOnly);auto ok=std::make_shared<bool>(opened);auto size=std::make_shared<qint64>(0);
  auto consume=[r,out,ok,size]{auto b=r->readAll();*size+=b.size();if(*size>256LL*1024*1024||!*ok||out->write(b)!=b.size()){*ok=false;r->abort();}};
  connect(r,&QNetworkReply::readyRead,this,consume);
  connect(r,&QNetworkReply::finished,this,[this,r,out,ok,size,consume,file,u,done]{if(r->bytesAvailable())consume();bool valid=*ok&&*size>0&&r->error()==QNetworkReply::NoError&&r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200;if(valid)valid=out->commit();else out->cancelWriting();logReply(r,*size);if(!valid)log("[САЙТ] Аудио: прямое воспроизведение без локального файла");r->deleteLater();done(valid?QUrl::fromLocalFile(file):u);});
 }

 QDialog *journal=nullptr; QPlainTextEdit *journalText=nullptr;
 void log(QString message){if(journalText)journalText->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss.zzz ")+message);}
 QString safeUrl(QUrl u){u.setUserInfo(QString());u.setFragment(QString());u.setQuery(QString());return u.toString();}
 void logReply(QNetworkReply *r,qsizetype bytes){log(QString("[%6] HTTP %1 | %2 | %3 bytes | %4 | %5").arg(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()).arg(safeUrl(r->url())).arg(bytes).arg(r->header(QNetworkRequest::ContentTypeHeader).toString()).arg(r->error()==QNetworkReply::NoError?QString("OK"):r->errorString()).arg(r->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool()?"КЕШ":"САЙТ"));}
 void createJournal(){journal=new QDialog(this);journal->setWindowTitle("MiniVR — журнал диагностики");journal->resize(1000,540);auto *l=new QVBoxLayout(journal);journalText=new QPlainTextEdit;journalText->setReadOnly(true);journalText->setMaximumBlockCount(3000);l->addWidget(journalText);auto *row=new QHBoxLayout;l->addLayout(row);auto *copy=new QPushButton("Копировать всё");auto *save=new QPushButton("Сохранить TXT");auto *clear=new QPushButton("Очистить");row->addWidget(copy);row->addWidget(save);row->addWidget(clear);connect(copy,&QPushButton::clicked,this,[this]{QApplication::clipboard()->setText(journalText->toPlainText());});connect(clear,&QPushButton::clicked,journalText,&QPlainTextEdit::clear);connect(save,&QPushButton::clicked,this,[this]{auto p=QFileDialog::getSaveFileName(journal,"Сохранить журнал","minivr-log.txt","Text (*.txt)");if(p.isEmpty())return;QFile f(p);if(!f.open(QIODevice::WriteOnly)||f.write(journalText->toPlainText().toUtf8())<0)QMessageBox::warning(journal,"Журнал","Не удалось сохранить файл");});}
 TileStream tiles{net}; QTimer tileTick;
 QUrl base{"https://vr.specdpo.ru"};
 Sphere *sphere; QListWidget *catalog,*tourList,*sceneList; QTabWidget *library; QLineEdit *search; QComboBox *tourCategoryFilter=nullptr; QLabel *sceneTitle,*musicTitle; QPushButton *guideButton,*musicButton,*autoButton; QSlider *guideSeek; QAudioOutput musicOutput; QMediaPlayer music; QJsonArray tracks; int trackIndex=-1; bool musicLoading=false,musicWanted=false,musicRetried=false; QUrl musicRemote; bool guideEnabled=true,autoTour=false; QJsonObject activeScene; QJsonArray cameraKeys; QTimer cameraTick; struct CameraFrame{double time,yaw,pitch,fov;}; QList<CameraFrame> cameraTrack; CameraFrame lastCamera{}; bool cameraApplied=false;
 void prepareCamera(QJsonObject p){
  cameraTrack.clear();cameraApplied=false;
  for(auto v:p["camera_keyframes"].toArray()){auto o=v.toObject();if(!o["time"].isDouble()||!o["yaw"].isDouble()||!o["pitch"].isDouble()||!o["fov"].isDouble())continue;CameraFrame f{o["time"].toDouble(),o["yaw"].toDouble(),o["pitch"].toDouble(),o["fov"].toDouble()};if(f.time>=0&&f.time<=86400&&std::abs(f.yaw)<=180&&std::abs(f.pitch)<=85&&f.fov>=30&&f.fov<=95)cameraTrack.append(f);}
  std::stable_sort(cameraTrack.begin(),cameraTrack.end(),[](auto a,auto b){return a.time<b.time;});
  if(!cameraTrack.isEmpty()&&cameraTrack.first().time>0)cameraTrack.prepend({0,real(p["start_yaw"]),real(p["start_pitch"]),qBound(30.,real(p["start_fov"],75),95.)});
 }
 static double angleDelta(double a,double b){return std::remainder(b-a,360.);}
 void updateCamera(){
  if(cameraTrack.isEmpty()||audio.playbackState()!=QMediaPlayer::PlayingState||!guideEnabled||output.isMuted()||sphere->locked){cameraApplied=false;return;}
  double t=audio.position()/1000.;CameraFrame a=cameraTrack.first(),b=a;
  for(auto f:cameraTrack){b=f;if(f.time>t)break;a=f;}
  double u=b.time>a.time?qBound(0.,(t-a.time)/(b.time-a.time),1.):0.;u=u*u*(3-2*u);
  CameraFrame next{t,a.yaw+angleDelta(a.yaw,b.yaw)*u,a.pitch+(b.pitch-a.pitch)*u,a.fov+(b.fov-a.fov)*u};
  if(!cameraApplied){lastCamera=next;cameraApplied=true;return;}
  sphere->yaw=std::remainder(sphere->yaw+angleDelta(lastCamera.yaw,next.yaw),360.);sphere->pitch=qBound(-85.f,float(sphere->pitch+next.pitch-lastCamera.pitch),85.f);sphere->fov=qBound(30.f,float(sphere->fov+next.fov-lastCamera.fov),95.f);lastCamera=next;sphere->update();
 } int catalogueGeneration=0; QQueue<QPair<QString,QUrl>> previewQueue; int previewActive=0; QComboBox *groups,*tours; QLabel *status;
 QWidget *teacher,*mediaPanel=nullptr,*musicPanel=nullptr; DrawerStage *stage=nullptr; QPushButton *sceneDrawerButton=nullptr; QLabel *tourHeading=nullptr; QString tourTitle; int sceneCardGeneration=0; QCheckBox *followView=nullptr,*classAudio=nullptr,*classHide=nullptr,*classCardboard=nullptr; QLabel *classClock=nullptr; QPushButton *membersButton=nullptr; QDialog *membersDialog=nullptr; QTreeWidget *membersTree=nullptr; QLabel *membersSummary=nullptr; QJsonArray memberRows; bool membersAvailable=false; QPushButton *voiceButton=nullptr; QMediaCaptureSession capture; QAudioInput microphone; QMediaRecorder recorder; QTimer recordLimit; QTemporaryDir voiceDir; QString recordLesson,recordFile; int recordGroup=0; bool recording=false,voiceUploading=false; QMediaPlayer voicePlayer; QAudioOutput voiceOutput; QQueue<int> voiceQueue; QSet<int> voiceSeen; QString voiceLesson; QTemporaryFile *voiceFile=nullptr; bool voiceBusy=false; quint64 voiceEpoch=0; QCheckBox *brushToggle=nullptr; QColor inkColor="#ff4040"; QDoubleSpinBox *inkWidth=nullptr; QTimer followTick; QJsonObject lastSentView; QString loadedLessonTour; QJsonArray lessonDetails; bool remoteHidden=false; QTimer poll,advance,gpuTick; QLabel *gpuLabel=nullptr; QList<QWidget*> hiddenForFullscreen; bool immersive=false,wasMaximized=false;
 void toggleImmersive(){
  if(immersive){immersive=false;for(auto *w:hiddenForFullscreen)w->show();hiddenForFullscreen.clear();if(wasMaximized)showMaximized();else showNormal();return;}
  immersive=true;wasMaximized=isMaximized();if(stage)stage->closeDrawers();hiddenForFullscreen.clear();
  for(auto *w:centralWidget()->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly)){if(w!=stage&&w->isVisible()){hiddenForFullscreen.append(w);w->hide();}}
  for(auto *w:findChildren<QToolBar*>())if(w->isVisible()){hiddenForFullscreen.append(w);w->hide();}
  if(statusBar()->isVisible()){hiddenForFullscreen.append(statusBar());statusBar()->hide();}
  showFullScreen();sphere->setFocus();
 } QMediaPlayer audio; QAudioOutput output;
 QJsonArray scenes; QJsonObject lesson; QString csrf,role,mode="viewer",currentKey; int generation=0,index=0,group=0; bool polling=false,commanding=false; quint64 commandEpoch=0; QQueue<QPair<QString,QJsonObject>> teacherCommands;
 QJsonArray tourCatalog; bool authenticating=false; double rotationSpeed=1;
 static int number(QJsonValue v){return v.isString()?v.toString().toInt():v.toInt();}
 static double real(QJsonValue v,double def=0){return v.isString()?v.toString().toDouble():v.toDouble(def);}
 QUrl url(QString path){return base.resolved(QUrl(path));}
 void request(QString path,std::function<void(QJsonObject)> done,QJsonObject body={},bool post=false){
  QNetworkRequest req(url(path));req.setTransferTimeout(30000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
  req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");if(!csrf.isEmpty())req.setRawHeader("X-CSRF-Token",csrf.toUtf8());
  bool publicRead=!post&&path.startsWith("/api/mobile.php?");req.setAttribute(QNetworkRequest::CacheSaveControlAttribute,publicRead);req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,publicRead?QNetworkRequest::PreferNetwork:QNetworkRequest::AlwaysNetwork);
  auto *r=post?net.post(req,QJsonDocument(body).toJson(QJsonDocument::Compact)):net.get(req);
  connect(r,&QNetworkReply::finished,this,[this,r,done]{auto bytes=r->readAll();if(!r->url().path().endsWith("/group-lesson.php")||r->error()!=QNetworkReply::NoError)logReply(r,bytes.size());auto doc=QJsonDocument::fromJson(bytes);auto obj=doc.object();bool ok=r->error()==QNetworkReply::NoError&&doc.isObject();if(!ok){status->setText(obj.value("error").toString(r->errorString()));obj={};}r->deleteLater();done(obj);});
 }
 bool mediaAllowed(QUrl u){return u.scheme()=="https"&&u.host()==base.host()&&u.port(443)==base.port(443)&&u.userInfo().isEmpty();}
 void previews(){while(previewActive<4&&!previewQueue.isEmpty()){auto entry=previewQueue.dequeue();int g=catalogueGeneration;QNetworkRequest req(entry.second);req.setTransferTimeout(15000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);auto *r=net.get(req);++previewActive;connect(r,&QNetworkReply::finished,this,[this,r,g,entry]{--previewActive;logReply(r,r->bytesAvailable());if(g==catalogueGeneration&&r->error()==QNetworkReply::NoError&&r->bytesAvailable()<8388608){QImage im;im.loadFromData(r->readAll());if(!im.isNull())for(auto *list:{catalog,tourList})for(int i=0;i<list->count();i++){auto *item=list->item(i);if(item->data(Qt::UserRole+2).toString()==entry.first)item->setIcon(QPixmap::fromImage(im.scaled(180,102,Qt::KeepAspectRatio,Qt::SmoothTransformation)));}}r->deleteLater();previews();});}}
 void filterCatalog(){auto q=search->text();int category=tourCategoryFilter?tourCategoryFilter->currentData().toInt():-2;for(auto *list:{catalog,tourList})for(int i=0;i<list->count();i++){auto *item=list->item(i);bool visible=item->text().contains(q,Qt::CaseInsensitive);if(list==tourList&&category!=-2)visible=visible&&item->data(Qt::UserRole+3).toInt()==category;item->setHidden(!visible);}}
 void loadMusic(){musicTitle->setText("Загрузка списка музыки…");request("/api/mobile.php?action=music",[this](QJsonObject o){tracks=o["tracks"].toArray();log(QString("Музыка: загружено треков %1").arg(tracks.size()));musicTitle->setText(tracks.isEmpty()?"Нет музыки — нажмите для повтора":"Выберите воспроизведение");if(musicWanted&&!tracks.isEmpty())playMusic(0);});}
 void playMusic(int i){
  musicWanted=true;if(tracks.isEmpty()){loadMusic();return;}
  int count=int(tracks.size());i=(i%count+count)%count;auto t=tracks.at(i).toObject();auto path=t["file_path"].toString();auto u=url(path);
  if(path.isEmpty()||!mediaAllowed(u)){musicTitle->setText("Недопустимый адрес музыки");log("Недопустимый адрес музыки: "+safeUrl(u));return;}
  trackIndex=i;musicRemote=u;musicRetried=false;musicLoading=true;musicTitle->setText("Загрузка: "+t["title"].toString());auto serial=++mediaSerial;music.stop();musicButton->setText("Отмена");
  cachedAudio(u,[this,serial](QUrl local){if(serial!=mediaSerial)return;musicLoading=false;log("Музыка: источник "+safeUrl(local));music.setSource(local);if(musicWanted)music.play();});
 }
 void showDescription(){QString description=activeScene["description"].toString();QDialog dialog(this);dialog.setWindowTitle(activeScene["title"].toString());dialog.resize(720,480);auto *layout=new QVBoxLayout(&dialog);auto *text=new QTextBrowser; text->setOpenLinks(false);text->setPlainText(description.isEmpty()?"Описание отсутствует":description);layout->addWidget(text);dialog.exec();}
 void sceneNavigation(bool rebuild=false){
  QSignalBlocker b(sceneList);
  bool available=(mode=="viewer"||role=="teacher")&&!scenes.isEmpty();sceneDrawerButton->setEnabled(available);
  sceneDrawerButton->setText(available?QString("Сцены  %1/%2").arg(index+1).arg(scenes.size()):"Сцены");
  if(!available){++sceneCardGeneration;sceneList->clear();stage->showScenes(false);return;}
  tourHeading->setText(tourTitle.isEmpty()?"Панорамы экскурсии":tourTitle);
  if(rebuild||sceneList->count()!=scenes.size()){
   int g=++sceneCardGeneration;sceneList->clear();
   for(int i=0;i<scenes.size();++i){auto p=scenes.at(i).toObject();auto *item=new QListWidgetItem(QString("%1. %2").arg(i+1).arg(p["title"].toString()),sceneList);item->setToolTip(p["title"].toString());auto path=p["preview"].toString();auto u=url(path);if(path.isEmpty()||!mediaAllowed(u))continue;
    QNetworkRequest req(u);req.setTransferTimeout(15000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);auto *reply=net.get(req);
    connect(reply,&QNetworkReply::finished,this,[this,reply,g,i]{auto bytes=reply->readAll();bool ok=reply->error()==QNetworkReply::NoError;reply->deleteLater();if(g!=sceneCardGeneration||!ok||bytes.size()>8388608)return;auto *watch=new QFutureWatcher<DecodedImage>(this);connect(watch,&QFutureWatcher<DecodedImage>::finished,this,[this,watch,g,i]{auto d=watch->result();watch->deleteLater();if(g==sceneCardGeneration&&i<sceneList->count()&&!d.image.isNull())sceneList->item(i)->setIcon(QPixmap::fromImage(d.image));});watch->setFuture(QtConcurrent::run([bytes=std::move(bytes)]{return decodeImage(bytes,true,320);}));});
   }
  }
  if(sceneList->currentRow()!=index)sceneList->setCurrentRow(index);if(sceneList->currentItem())sceneList->scrollToItem(sceneList->currentItem(),QAbstractItemView::EnsureVisible);
 }
 void loadCatalog(){
  request("/api/mobile.php?action=catalog",[this](QJsonObject o){
   if(o.isEmpty())return;++catalogueGeneration;previewQueue.clear();catalog->clear();tourList->clear();tours->clear();tourCatalog=o.value("tours").toArray();
   if(tourCategoryFilter){QSignalBlocker blocker(tourCategoryFilter);tourCategoryFilter->clear();tourCategoryFilter->addItem("Все направления",-2);for(auto category:o.value("categories").toArray()){auto row=category.toObject();tourCategoryFilter->addItem(row["title"].toString(),number(row["id"]));}tourCategoryFilter->addItem("Без направления",-1);}
   for(auto type:{"panoramas","tours"})for(auto v:o.value(type).toArray()){auto p=v.toObject();bool tour=QString(type)=="tours";auto *item=new QListWidgetItem(p["title"].toString(),tour?tourList:catalog);QString key=QString(type)+":"+QString::number(number(p["id"]));item->setData(Qt::UserRole+2,key);item->setSizeHint(QSize(190,145));auto path=p[tour?"cover":"preview"].toString();auto u=url(path);if(!path.isEmpty()&&mediaAllowed(u))previewQueue.enqueue({key,u});item->setData(Qt::UserRole,number(p["id"]));item->setData(Qt::UserRole+1,tour);if(tour){item->setData(Qt::UserRole+3,p["category_id"].isNull()?-1:number(p["category_id"]));tours->addItem(p["title"].toString(),number(p["id"]));}}
   filterCatalog();previews();status->setText("Каталог загружен");
  });
 }
 void showScene(QJsonObject p,QString key){
  if(key==currentKey)return;currentKey=key;int g=++generation;
  sphere->image(QImage());sphere->resetEffects();tiles.reset();sphere->resetTiles();++guideSerial;audio.stop();audio.setSource(QUrl());activeScene=p;sceneTitle->setText(p["title"].toString());cameraKeys=p["camera_keyframes"].toArray();prepareCamera(p);guideButton->setEnabled(false);guideSeek->setValue(0);
  sphere->yaw=real(p["start_yaw"]);sphere->pitch=real(p["start_pitch"]);sphere->fov=qBound(30.,real(p["start_fov"],75),95.);
  sphere->projection=p["projection"].toString()=="180"?180:360;auto st=p["stereo"].toString();sphere->stereo=st=="sbs"?1:st=="tb"?2:0;
  log("Сцена: "+p["title"].toString());auto u=url(p["image"].toString());if(p["image"].toString().isEmpty()||u.scheme()!="https"||u.host()!=base.host()||u.port(443)!=base.port(443)){log("Недопустимый адрес изображения: "+safeUrl(u));status->setText("Недопустимый адрес изображения");return;}
  auto original=[this,u,g,p]{
  log("Загрузка оригинала: "+safeUrl(u));
  QNetworkRequest req(u);req.setTransferTimeout(120000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
  auto *r=net.get(req);connect(r,&QNetworkReply::finished,this,[this,r,g,p]{auto bytes=r->readAll();bool ok=r->error()==QNetworkReply::NoError;logReply(r,bytes.size());r->deleteLater();if(g!=generation)return;auto *watch=new QFutureWatcher<DecodedImage>(this);
   connect(watch,&QFutureWatcher<DecodedImage>::finished,this,[this,watch,g,p]{auto result=watch->result();watch->deleteLater();if(g!=generation)return;sphere->traceEvent("photo_decode_worker",result.ms);log(result.info);if(result.image.isNull()){log("Ошибка изображения: "+result.error);status->setText("Ошибка загрузки панорамы — откройте Журнал");}else{log(QString("Изображение готово: %1 x %2").arg(result.image.width()).arg(result.image.height()));status->setText(p["title"].toString());}sphere->image(result.image);});
   watch->setFuture(QtConcurrent::run([bytes=std::move(bytes),ok]{return decodeImage(bytes,ok,8192);}));
  });
  };
  auto manifest=url(p["tiles_manifest"].toString());
  if(sphere->projection==360&&sphere->stereo==0&&!p["tiles_manifest"].toString().isEmpty()&&manifest.scheme()=="https"&&manifest.host()==base.host()&&manifest.port(443)==base.port(443)){
   tiles.baseReady=[this,g,p](QImage im){if(g!=generation)return;log("Базовый уровень тайлов загружен");if(!p["effects"].toObject()["parallaxEnabled"].toBool()||!sphere->hasLayerPhoto())sphere->baseImage(im);status->setText(p["title"].toString());};
   tiles.levelChanged=[this,g](TileStream::Level level){if(g==generation)sphere->resetTiles(level);};
   tiles.patchReady=[this,g](TileStream::Patch p){if(g==generation)sphere->pushTile(std::move(p));};
   tiles.failed=[this,g,original]{if(g==generation){log("Ошибка тайлов, переход к оригиналу");sphere->resetTiles();original();}};
   log("Манифест тайлов: "+safeUrl(manifest));tiles.open(manifest);if(p["effects"].toObject()["parallaxEnabled"].toBool())original();
  }else original();
  auto a=url(p["scene_audio"].toString());if(!p["scene_audio"].toString().isEmpty()&&a.scheme()=="https"&&a.host()==base.host()){auto serial=++guideSerial;cachedAudio(a,[this,serial,g](QUrl local){if(serial!=guideSerial||g!=generation)return;audio.setSource(local);guideButton->setEnabled(true);if(guideEnabled&&(mode=="viewer"||lesson["audio"].toBool(true)))audio.play();});}
  auto fx=p["effects"].toObject();sphere->effects(fx);
  if(sphere->projection==360&&sphere->stereo==0){
   const char* keys[]={"parallaxDepth","parallaxWaterMask","parallaxFoliageMask"};
   for(int i=0;i<3;i++){auto path=fx[keys[i]].toString();if(path.isEmpty())continue;auto asset=url(path);if(asset.scheme()!="https"||asset.host()!=base.host()||asset.port(443)!=base.port(443))continue;
    QNetworkRequest mr(asset);mr.setTransferTimeout(30000);mr.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply=net.get(mr);connect(reply,&QNetworkReply::finished,this,[this,reply,g,i]{auto bytes=reply->readAll();logReply(reply,bytes.size());bool ok=reply->error()==QNetworkReply::NoError;reply->deleteLater();if(g!=generation)return;auto *watch=new QFutureWatcher<DecodedImage>(this);connect(watch,&QFutureWatcher<DecodedImage>::finished,this,[this,watch,g,i]{auto d=watch->result();watch->deleteLater();if(g!=generation)return;sphere->traceEvent("map_decode_worker",d.ms);sphere->effectMap(i,d.image);});watch->setFuture(QtConcurrent::run([bytes=std::move(bytes),ok]{return decodeImage(bytes,ok&&bytes.size()<33554432,2048);}));});
   }
  }
  rotationSpeed=qBound(0.,real(fx["rotationSpeed"],1),10.);sphere->setAutoRotation(mode=="viewer"&&fx["rotation"].toBool(),float(rotationSpeed));
 }
 void freeScene(int i){if(i<0||i>=scenes.size())return;index=i;sceneNavigation();auto p=scenes.at(i).toObject();showScene(p,QString("free:%1:%2").arg(generation).arg(i));advance.stop();int sec=number(p["duration_seconds"]);if(autoTour&&sec>0&&i+1<scenes.size())advance.start(qBound(1,sec,86400)*1000);}
 void openItem(QListWidgetItem *it){
  if(!it)return;if(role=="teacher"){if(!group){status->setText("Сначала выберите группу");return;}if(it->data(Qt::UserRole+1).toBool()){cmd("assign",{{"tour",it->data(Qt::UserRole).toInt()}});stage->showCatalog(false);}return;}if(mode!="viewer")return;int id=it->data(Qt::UserRole).toInt();bool t=it->data(Qt::UserRole+1).toBool();int g=++generation;advance.stop();
  request(QString("/api/mobile.php?action=%1&id=%2").arg(t?"tour":"panorama").arg(id),[this,g,t](QJsonObject o){if(g!=generation||o.isEmpty())return;if(t){scenes=o["scenes"].toArray();tourTitle=o["tour"].toObject()["title"].toString();int start=number(o["tour"].toObject()["start_scene_id"]);int i=0;for(int j=0;j<scenes.size();j++)if(number(scenes.at(j).toObject()["id"])==start)i=j;index=i;sceneNavigation(true);stage->showScenes(!scenes.isEmpty());freeScene(i);}else{scenes={};tourTitle.clear();sceneNavigation();stage->showCatalog(false);showScene(o["panorama"].toObject(),QString("p:%1").arg(g));}});
 }
 void stopVoice(bool send=true){if(!recording)return;recording=false;recordLimit.stop();if(!send)recordLesson.clear();recorder.stop();voiceButton->setText("🎙 Голос");}
 void startVoice(){
  if(recording){stopVoice();return;}if(recorder.recorderState()!=QMediaRecorder::StoppedState||voiceUploading||role!="teacher"||!group||!(lesson["status"]=="running"||lesson["status"]=="paused")){status->setText("Сначала запустите экскурсию");return;}
  if(QMediaDevices::defaultAudioInput().isNull()||!voiceDir.isValid()){status->setText("Микрофон недоступен");return;}
  QMediaFormat chosen;bool found=false;QString suffix;
  for(auto format:{QMediaFormat::Ogg,QMediaFormat::WebM,QMediaFormat::Mpeg4Audio,QMediaFormat::MPEG4}){
   QMediaFormat candidate(format);auto codecs=candidate.supportedAudioCodecs(QMediaFormat::Encode);
   if(codecs.contains(QMediaFormat::AudioCodec::Opus))candidate.setAudioCodec(QMediaFormat::AudioCodec::Opus);else if(codecs.contains(QMediaFormat::AudioCodec::AAC))candidate.setAudioCodec(QMediaFormat::AudioCodec::AAC);else if(codecs.contains(QMediaFormat::AudioCodec::Vorbis))candidate.setAudioCodec(QMediaFormat::AudioCodec::Vorbis);else continue;
   if(!candidate.isSupported(QMediaFormat::Encode))continue;chosen=candidate;suffix=format==QMediaFormat::Ogg?"ogg":format==QMediaFormat::WebM?"webm":"m4a";found=true;break;
  }
  if(!found){status->setText("Нет совместимого кодека записи Ogg/WebM/MP4");return;}
  microphone.setDevice(QMediaDevices::defaultAudioInput());recorder.setMediaFormat(chosen);recorder.setAudioChannelCount(1);recorder.setAudioBitRate(32000);recordFile=voiceDir.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces)+"."+suffix);recorder.setOutputLocation(QUrl::fromLocalFile(recordFile));recordLesson=lesson["lesson"].toString();recordGroup=group;recording=true;voiceButton->setText("■ Отправить");recorder.record();recordLimit.start(60000);
 }
 void finishVoice(){
  if(recording){recording=false;recordLimit.stop();voiceButton->setText("🎙 Голос");}
  auto path=recorder.actualLocation().toLocalFile();if(path.isEmpty())path=recordFile;
  if(recordLesson.isEmpty()||recordGroup!=group||recordLesson!=lesson["lesson"].toString()){QFile::remove(path);return;}
  auto lessonId=recordLesson;recordLesson.clear();QFile f(path);if(!f.open(QIODevice::ReadOnly)){status->setText("Запись недоступна");return;}auto bytes=f.read(1048577);f.close();QFile::remove(path);if(bytes.size()<12||bytes.size()>1048576){status->setText("Голос: запись пуста или больше 1 МБ");return;}
  QUrl u=url("/api/classroom-voice.php");QUrlQuery q;q.addQueryItem("group",QString::number(group));q.addQueryItem("lesson",lessonId);u.setQuery(q);QNetworkRequest req(u);req.setTransferTimeout(30000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);req.setRawHeader("X-CSRF-Token",csrf.toUtf8());req.setHeader(QNetworkRequest::ContentTypeHeader,"application/octet-stream");voiceUploading=true;voiceButton->setEnabled(false);auto *reply=net.post(req,bytes);connect(reply,&QNetworkReply::finished,this,[this,reply]{auto data=QJsonDocument::fromJson(reply->readAll()).object();bool ok=reply->error()==QNetworkReply::NoError;logReply(reply,0);reply->deleteLater();voiceUploading=false;voiceButton->setEnabled(true);status->setText(ok?"Голос отправлен":data.value("error").toString("Ошибка отправки голоса"));});
 }
 void clearVoice(){++voiceEpoch;voiceQueue.clear();voiceSeen.clear();voiceLesson.clear();voiceBusy=false;output.setVolume(1.f);voicePlayer.stop();voicePlayer.setSource({});if(voiceFile){delete voiceFile;voiceFile=nullptr;}stopVoice(false);}
 void pumpVoice(){
  if(voiceBusy||voiceQueue.isEmpty()||role!="student")return;voiceBusy=true;int id=voiceQueue.dequeue(),gid=group;auto epoch=voiceEpoch;
  QNetworkRequest req(url(QString("/api/classroom-voice.php?group=%1&id=%2").arg(gid).arg(id)));req.setTransferTimeout(15000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);auto *reply=net.get(req);
  connect(reply,&QNetworkReply::finished,this,[this,reply,epoch]{auto bytes=reply->readAll();auto mime=reply->header(QNetworkRequest::ContentTypeHeader).toString();bool ok=reply->error()==QNetworkReply::NoError;reply->deleteLater();if(epoch!=voiceEpoch)return;if(!ok||bytes.size()>1048576||bytes.isEmpty()){voiceBusy=false;pumpVoice();return;}QString ext=mime.contains("ogg")?"ogg":mime.contains("mp4")?"m4a":"webm";voiceFile=new QTemporaryFile(QDir::tempPath()+"/minivr-voice-XXXXXX."+ext,this);if(!voiceFile->open()||voiceFile->write(bytes)!=bytes.size()){delete voiceFile;voiceFile=nullptr;voiceBusy=false;pumpVoice();return;}voiceFile->close();voicePlayer.setSource(QUrl::fromLocalFile(voiceFile->fileName()));voicePlayer.play();});
 }
 void endVoice(){voicePlayer.setSource({});if(voiceFile){delete voiceFile;voiceFile=nullptr;}voiceBusy=false;output.setVolume(1.f);pumpVoice();}
 void receiveVoice(QJsonObject response){if(role!="student")return;auto s=response["state"].toObject();auto key=s["lesson"].toString();if(key.isEmpty()||!(s["status"]=="running"||s["status"]=="paused")){if(!voiceLesson.isEmpty())clearVoice();return;}if(key!=voiceLesson){clearVoice();voiceLesson=key;}for(auto item:response["voice"].toArray()){auto v=item.toObject();int id=number(v["id"]);if(!voiceSeen.contains(id)){voiceSeen.insert(id);if(real(response["now"])-real(v["created"])<=120000)voiceQueue.enqueue(id);}}pumpVoice();}
 void sendView(bool force=false){
  if(role!="teacher"||!group||commanding)return;
  auto list=lesson["scenes"].toArray();int i=number(lesson["index"]);if(i<0||i>=list.size())return;
  int sid=number(list.at(i).toObject()["id"]);if(currentKey!=QString("lesson:%1:%2").arg(lesson["lesson"].toString()).arg(sid)||number(activeScene["id"])!=sid)return;
  QJsonObject v{{"scene",sid},{"yaw",sphere->yaw},{"pitch",sphere->pitch},{"fov",sphere->fov}};
  if(!force&&number(lastSentView["scene"])==sid&&std::abs(angleDelta(real(lastSentView["yaw"]),sphere->yaw))+std::abs(real(lastSentView["pitch"])-sphere->pitch)+std::abs(real(lastSentView["fov"])-sphere->fov)<.8)return;
  lastSentView=v;cmd("view",v);
 }
 void editDurations(){
  if(role!="teacher"||lesson["scenes"].toArray().isEmpty())return;auto lessonId=lesson["lesson"].toString();int gid=group;
  QDialog dlg(this);dlg.setWindowTitle("Время показа панорам");dlg.resize(560,520);auto *layout=new QVBoxLayout(&dlg);layout->addWidget(new QLabel("0 секунд — ручное переключение"));auto *scroll=new QScrollArea;scroll->setWidgetResizable(true);auto *body=new QWidget;auto *form=new QFormLayout(body);QList<QSpinBox*> fields;
  for(auto v:lesson["scenes"].toArray()){auto p=v.toObject();auto *spin=new QSpinBox;spin->setRange(0,3600);spin->setSuffix(" с");spin->setValue(number(p["duration"]));form->addRow(p["title"].toString(),spin);fields.append(spin);}
  scroll->setWidget(body);layout->addWidget(scroll);auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);layout->addWidget(buttons);connect(buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
  if(dlg.exec()==QDialog::Accepted&&group==gid&&lesson["lesson"].toString()==lessonId){QJsonArray values;for(auto *f:fields)values.append(f->value());cmd("durations",{{"durations",values}});}
 }
 void applyLesson(QJsonObject s){
  if(recording&&(recordLesson!=s["lesson"].toString()||!(s["status"]=="running"||s["status"]=="paused")))stopVoice(false);lesson=s;auto list=s["scenes"].toArray();int i=number(s["index"]);auto state=s["status"].toString();
  const QHash<QString,QString> labels{{"ready","Готово к запуску"},{"running","Экскурсия идёт"},{"paused","Пауза"},{"finished","Завершена"}};
  status->setText(labels.value(state,"Ожидание экскурсии"));
  if(role=="teacher"){for(auto pair:{qMakePair(classAudio,QString("audio")),qMakePair(classHide,QString("hide")),qMakePair(classCardboard,QString("cardboard"))}){QSignalBlocker b(pair.first);pair.first->setChecked(s[pair.second].toBool(pair.second=="audio"));pair.first->setEnabled(!s.isEmpty());}classClock->setText(state=="running"&&real(s["deadline"])>0?QString("%1 с").arg(qMax(0,int((real(s["deadline"])-QDateTime::currentMSecsSinceEpoch()+999)/1000))):state=="paused"?QString("%1 с").arg(int(real(s["remaining"])/1000)):"—");}
  if(role=="student"){if(s["cardboard"].toBool())status->setText("Запрошен Cardboard — используйте мобильный VR-клиент");bool hide=s["hide"].toBool()&&(state=="running"||state=="paused");if(hide!=remoteHidden){remoteHidden=hide;if(hide&&!immersive)toggleImmersive();else if(!hide&&immersive)toggleImmersive();}}
  if(i<0||i>=list.size()||(role=="student"&&state!="running"&&state!="paused")){if(!currentKey.isEmpty()){currentKey.clear();++generation;sphere->image({});sphere->resetEffects();audio.stop();}sphere->clearRemoteView();if(role=="teacher"){scenes={};sceneNavigation();}return;}
  auto scene=list.at(i).toObject();int tid=number(s["tour"]),sid=number(scene["id"]);QString tourKey=s["lesson"].toString()+":"+QString::number(tid),key=QString("lesson:%1:%2").arg(s["lesson"].toString()).arg(sid);
  if(role=="teacher"&&loadedLessonTour==tourKey){for(int j=0;j<scenes.size();++j)if(number(scenes.at(j).toObject()["id"])==sid){index=j;break;}sceneNavigation();}
  if(key!=currentKey){currentKey=key;int g=++generation;
   auto applyDetails=[this,g,key,sid,tourKey](QJsonArray details,QString title){if(g!=generation)return;loadedLessonTour=tourKey;lessonDetails=details;if(role=="teacher"){bool rebuild=scenes!=details;scenes=details;tourTitle=title;for(int j=0;j<scenes.size();++j)if(number(scenes.at(j).toObject()["id"])==sid){index=j;break;}sceneNavigation(rebuild);if(rebuild)stage->showScenes(true);}for(auto v:details)if(number(v.toObject()["id"])==sid){currentKey.clear();showScene(v.toObject(),key);return;}currentKey.clear();};
   if(loadedLessonTour==tourKey&&!lessonDetails.isEmpty())applyDetails(lessonDetails,tourTitle);
   else request(QString("/api/mobile.php?action=tour&id=%1").arg(tid),[this,g,applyDetails](QJsonObject o){if(g!=generation)return;if(o.isEmpty()){currentKey.clear();return;}applyDetails(o["scenes"].toArray(),o["tour"].toObject()["title"].toString());});
  }
  auto view=s["view"].toObject();sphere->locked=role=="student"&&!view.isEmpty();if(!sphere->locked)sphere->clearRemoteView();if(sphere->locked){sphere->setRemoteView(view["stamp"].toString(),real(view["yaw"]),real(view["pitch"]),real(view["fov"],75));}
  auto inkState=s["ink"].toObject();sphere->setInk(inkState[QString::number(sid)].toArray());output.setMuted(!s["audio"].toBool(true));
 }
 void refreshMembers(QJsonObject response){
  if(role!="teacher")return;
  membersAvailable=response["members"].isArray()&&!response["presence_unavailable"].toBool();memberRows=membersAvailable?response["members"].toArray():QJsonArray{};
  int online=0;for(auto v:memberRows)if(v.toObject()["online"].toBool())++online;
  QString summary=membersAvailable?QString("Учащиеся %1/%2").arg(online).arg(memberRows.size()):"Учащиеся —";
  membersButton->setText(summary);membersButton->setToolTip(membersAvailable?"Подключены к учебной экскурсии за последние 20 секунд":"Нет данных о подключении");
  if(!membersDialog)return;membersSummary->setText(group?membersAvailable?summary+" · "+groups->currentText():"Статус подключения недоступен":"Выберите учебную группу");
  membersTree->setUpdatesEnabled(false);
  QHash<int,QTreeWidgetItem*> existing;for(int i=0;i<membersTree->topLevelItemCount();++i){auto *item=membersTree->topLevelItem(i);existing.insert(item->data(0,Qt::UserRole).toInt(),item);}
  for(auto v:memberRows){auto m=v.toObject();int id=number(m["id"]);auto *item=existing.take(id);if(!item){item=new QTreeWidgetItem(membersTree);item->setData(0,Qt::UserRole,id);}bool on=m["online"].toBool();item->setText(0,m["display_name"].toString());item->setText(1,on?"● Подключён":"○ Не подключён");item->setForeground(1,QBrush(QColor(on?"#55dfc7":"#9aadb9")));item->setText(2,m["last_seen"].isNull()?"Не входил":QDateTime::fromMSecsSinceEpoch(qint64(real(m["last_seen"]))).toLocalTime().toString("dd.MM HH:mm:ss"));}
  for(auto *item:existing)delete item;membersTree->setUpdatesEnabled(true);
 }
 void openMembers(){
  if(role!="teacher")return;
  if(!membersDialog){membersDialog=new QDialog(this);membersDialog->setWindowTitle("Учащиеся группы");membersDialog->resize(650,480);auto *layout=new QVBoxLayout(membersDialog);membersSummary=new QLabel;membersSummary->setStyleSheet("font-size:17px;font-weight:600");layout->addWidget(membersSummary);membersTree=new QTreeWidget;membersTree->setHeaderLabels({"Учащийся","Подключение","Последняя активность"});membersTree->setRootIsDecorated(false);membersTree->setAlternatingRowColors(true);membersTree->header()->setSectionResizeMode(0,QHeaderView::Stretch);membersTree->header()->setSectionResizeMode(1,QHeaderView::ResizeToContents);membersTree->header()->setSectionResizeMode(2,QHeaderView::ResizeToContents);layout->addWidget(membersTree);auto *note=new QLabel("Подключён — клиент обращался к серверу экскурсии в последние 20 секунд. Это не подтверждает, что учащийся смотрит панораму.");note->setWordWrap(true);layout->addWidget(note);auto *close=new QPushButton("Закрыть");layout->addWidget(close,0,Qt::AlignRight);connect(close,&QPushButton::clicked,membersDialog,&QDialog::hide);}
  QJsonObject data;if(membersAvailable)data["members"]=memberRows;refreshMembers(data);membersDialog->show();membersDialog->raise();membersDialog->activateWindow();
 }
 void tick(){if(!group||polling||commanding)return;polling=true;int gid=group;auto epoch=commandEpoch;request(QString("/api/group-lesson.php?group=%1").arg(gid),[this,gid,epoch](QJsonObject o){polling=false;if(group==gid&&!commanding&&epoch==commandEpoch){if(!o.isEmpty()){applyLesson(o["state"].toObject());receiveVoice(o);refreshMembers(o);}else if(role=="student"){sphere->clearRemoteView();clearVoice();output.setMuted(true);}else refreshMembers({});}});}
 void cmd(QString action,QJsonObject extra={}){
  if(role!="teacher"||!group)return;if(commanding){if(action!="view"&&teacherCommands.size()<32)teacherCommands.enqueue({action,extra});return;}commanding=true;++commandEpoch;extra["action"]=action;extra["lesson"]=lesson["lesson"];int gid=group;
  request(QString("/api/group-lesson.php?group=%1").arg(gid),[this,gid,action](QJsonObject o){commanding=false;if(group==gid&&!o.isEmpty()){applyLesson(o["state"].toObject());refreshMembers(o);}else if(action=="view")lastSentView={};if(group==gid&&!teacherCommands.isEmpty()){auto next=teacherCommands.dequeue();cmd(next.first,next.second);}},extra,true);
 }
 void selectMode(QString m){
  if(authenticating)return;
  if(!role.isEmpty()){status->setText("Сначала выйдите из учётной записи");return;}
  mode=m;if(membersDialog)membersDialog->hide();memberRows={};membersAvailable=false;teacherCommands.clear();clearVoice();{QSignalBlocker b(brushToggle);brushToggle->setChecked(false);}sphere->configureInk(false,inkColor,.5f);if(remoteHidden&&immersive)toggleImmersive();++commandEpoch;followTick.stop();{QSignalBlocker b(followView);followView->setChecked(false);}lastSentView={};loadedLessonTour.clear();lessonDetails={};remoteHidden=false;library->setTabEnabled(library->indexOf(catalog),true);teacher->setVisible(false);groups->clear();group=0;poll.stop();advance.stop();sphere->setAutoRotation(false);audio.stop();currentKey.clear();++generation;sphere->image({});sphere->resetEffects();sphere->locked=false;output.setMuted(false);
  stage->closeDrawers();scenes={};tourTitle.clear();sceneNavigation();groups->setVisible(m!="viewer");activeScene={};sceneTitle->clear();guideButton->setEnabled(false);if(m=="viewer"){stage->showCatalog(true);loadCatalog();return;}
  bool ok=false;QString login=QInputDialog::getText(this,"MiniVR","Логин",QLineEdit::Normal,{},&ok);if(!ok){selectMode("viewer");return;}
  QString password=QInputDialog::getText(this,"MiniVR","Пароль",QLineEdit::Password,{},&ok);if(!ok){selectMode("viewer");return;}
  authenticating=true;request("/api/desktop-session.php?action=login",[this,m](QJsonObject o){authenticating=false;if(o.isEmpty()){selectMode("viewer");return;}role=o["role"].toString();csrf=o["csrf"].toString();groups->addItem("Выберите группу",0);for(auto v:o["groups"].toArray()){auto g=v.toObject();groups->addItem(g["name"].toString(),number(g["id"]));}teacher->setVisible(role=="teacher");if(role=="teacher"){library->setCurrentWidget(tourList);library->setTabEnabled(library->indexOf(catalog),false);stage->showCatalog(true);followTick.start(450);}status->setText(o["name"].toString());poll.start(750);},{{"username",login},{"password",password},{"role",m}},true);
 }
public:
 Window(){
  setupCache();createJournal();tiles.diagnostic=[this](QString msg){log(msg);};tiles.performance=[this](const char* event,double ms){sphere->traceEvent(event,ms);};setWindowTitle("MiniVR Desktop");resize(1400,850);auto *bar=addToolBar("MiniVR");bar->setMovable(false);bar->setFloatable(false);bar->setIconSize(QSize(20,20));bar->setContentsMargins(8,4,8,4);
  auto *browse=new QPushButton("☰  Каталог");browse->setToolTip("Панорамы и экскурсии");bar->addWidget(browse);
  auto *brand=new QLabel("MiniVR");brand->setObjectName("brand");bar->addWidget(brand);
  sceneTitle=new QLabel("Выберите экскурсию или панораму");sceneTitle->setObjectName("sceneTitle");sceneTitle->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);sceneTitle->setMinimumWidth(80);bar->addWidget(sceneTitle);
  auto action=[this,bar](QString title,auto fn){auto *a=bar->addAction(title);connect(a,&QAction::triggered,this,fn);return a;};
  auto *prevScene=action("‹",[this]{if(mode=="viewer")freeScene(index-1);else cmd("scene",{{"index",number(lesson["index"])-1}});});prevScene->setToolTip("Предыдущая панорама");
  sceneDrawerButton=new QPushButton("Сцены");sceneDrawerButton->setEnabled(false);bar->addWidget(sceneDrawerButton);
  auto *nextScene=action("›",[this]{if(mode=="viewer")freeScene(index+1);else cmd("scene",{{"index",number(lesson["index"])+1}});});nextScene->setToolTip("Следующая панорама");
  auto *mediaToggle=action("♫",[this]{musicPanel->setVisible(!musicPanel->isVisible());});mediaToggle->setToolTip("Музыкальный плеер");
  auto *guideToggle=action("◉",[this]{mediaPanel->setVisible(!mediaPanel->isVisible());});guideToggle->setToolTip("Аудиогид и автоматическая экскурсия");
  auto *description=action("ⓘ",[this]{showDescription();});description->setToolTip("Описание панорамы");
  auto *full=action("⛶",[this]{toggleImmersive();});full->setToolTip("Полный экран (F11)");
  auto *settings=new QToolButton;settings->setText("⚙");settings->setToolTip("Настройки и учётная запись");settings->setPopupMode(QToolButton::InstantPopup);auto *menu=new QMenu(settings);settings->setMenu(menu);bar->addWidget(settings);
  auto setting=[this,menu](QString title,auto fn){auto *a=menu->addAction(title);connect(a,&QAction::triggered,this,fn);return a;};
  auto *depth=menu->addMenu("Режим глубины");auto *depthGroup=new QActionGroup(this);depthGroup->setExclusive(true);int dm=0;for(auto title:{"3D выключено","Сферические слои","Ray Marching"}){auto *a=depth->addAction(title);a->setCheckable(true);a->setChecked(dm==1);depthGroup->addAction(a);connect(a,&QAction::triggered,this,[this,dm]{sphere->setDepthMode(dm);});++dm;}
  setting("Кеш",[this]{cacheSettings();});setting("Журнал",[this]{journal->show();journal->raise();journal->activateWindow();});menu->addSeparator();setting("Просмотр",[this]{selectMode("viewer");});setting("Преподаватель",[this]{selectMode("teacher");});setting("Ученик",[this]{selectMode("student");});setting("Выйти",[this]{if(role.isEmpty()){selectMode("viewer");return;}request("/api/desktop-session.php?action=logout",[this](QJsonObject o){if(o["ok"].toBool()){role.clear();csrf.clear();selectMode("viewer");}}, {},true);});
  auto *fullKey=new QShortcut(QKeySequence(Qt::Key_F11),this);connect(fullKey,&QShortcut::activated,this,[this]{toggleImmersive();});auto *escapeKey=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(escapeKey,&QShortcut::activated,this,[this]{if(immersive)toggleImmersive();else stage->closeDrawers();});
  groups=new QComboBox;bar->addWidget(groups);groups->hide();connect(groups,&QComboBox::currentIndexChanged,this,[this]{++commandEpoch;teacherCommands.clear();clearVoice();group=groups->currentData().toInt();memberRows={};membersAvailable=false;refreshMembers({});lesson={};loadedLessonTour.clear();lessonDetails={};lastSentView={};scenes={};sceneNavigation();currentKey.clear();++generation;audio.stop();sphere->image({});sphere->resetEffects();tick();});
  auto *root=new QWidget;auto *right=new QVBoxLayout(root);right->setContentsMargins(0,0,0,0);right->setSpacing(0);
  auto *catalogDrawer=new QFrame;catalogDrawer->setObjectName("drawer");auto *left=new QVBoxLayout(catalogDrawer);left->setContentsMargins(12,12,12,12);left->setSpacing(8);auto *heading=new QHBoxLayout;auto *headingText=new QLabel("Коллекция MiniVR");headingText->setObjectName("drawerTitle");heading->addWidget(headingText,1);auto *closeCatalog=new QPushButton("×");heading->addWidget(closeCatalog);left->addLayout(heading);
  search=new QLineEdit;search->setPlaceholderText("Поиск панорам и экскурсий");left->addWidget(search);tourCategoryFilter=new QComboBox;tourCategoryFilter->addItem("Все направления",-2);left->addWidget(tourCategoryFilter);library=new QTabWidget;catalog=new QListWidget;tourList=new QListWidget;for(auto *list:{catalog,tourList})configureCards(list);library->addTab(tourList,"Экскурсии");library->addTab(catalog,"Панорамы");left->addWidget(library,1);
  auto *sceneDrawer=new QFrame;sceneDrawer->setObjectName("drawer");auto *sceneLayout=new QVBoxLayout(sceneDrawer);sceneLayout->setContentsMargins(10,8,10,8);sceneLayout->setSpacing(4);auto *sceneHeader=new QHBoxLayout;tourHeading=new QLabel("Панорамы экскурсии");tourHeading->setObjectName("drawerTitle");sceneHeader->addWidget(tourHeading,1);auto *closeScenes=new QPushButton("×");sceneHeader->addWidget(closeScenes);sceneLayout->addLayout(sceneHeader);sceneList=new QListWidget;configureCards(sceneList,true);sceneLayout->addWidget(sceneList,1);
  connect(search,&QLineEdit::textChanged,this,[this]{filterCatalog();});connect(tourCategoryFilter,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{filterCatalog();});connect(library,&QTabWidget::currentChanged,this,[this](int index){tourCategoryFilter->setVisible(library->widget(index)==tourList);});connect(tourList,&QListWidget::itemClicked,this,[this](auto *i){openItem(i);});connect(sceneList,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){if(mode=="viewer"&&sceneList->row(item)!=index)freeScene(sceneList->row(item));else if(role=="teacher"){int sid=number(scenes.at(sceneList->row(item)).toObject()["id"]);auto list=lesson["scenes"].toArray();for(int j=0;j<list.size();++j)if(number(list.at(j).toObject()["id"])==sid){cmd("scene",{{"index",j}});break;}}});
  teacher=new QWidget;auto *teacherLayout=new QVBoxLayout(teacher);teacherLayout->setContentsMargins(8,4,8,4);teacherLayout->setSpacing(3);auto *controls=new QHBoxLayout;teacherLayout->addLayout(controls);tours=new QComboBox;tours->hide();controls->addWidget(tours);
  auto button=[this,controls](QString title,auto fn){auto *b=new QPushButton(title);controls->addWidget(b);connect(b,&QPushButton::clicked,this,fn);return b;};
  button("☰ Экскурсия",[this]{stage->showCatalog(!stage->catalogOpen());});button("▶",[this]{cmd("start");})->setToolTip("Начать или продолжить");button("Ⅱ",[this]{cmd("pause");})->setToolTip("Пауза");button("■",[this]{cmd("stop");})->setToolTip("Остановить");button("Время",[this]{editDurations();});classClock=new QLabel("—");controls->addWidget(classClock);membersButton=button("Учащиеся —",[this]{openMembers();});controls->addStretch();
  button("◎ Взгляд",[this]{sendView(true);});followView=new QCheckBox("Связь");controls->addWidget(followView);connect(followView,&QCheckBox::toggled,this,[this](bool on){lastSentView={};if(on)sendView(true);else cmd("release");});button("Свободно",[this]{QSignalBlocker b(followView);followView->setChecked(false);cmd("release");});
  auto *options=new QHBoxLayout;teacherLayout->addLayout(options);classAudio=new QCheckBox("Аудиогид группы");classHide=new QCheckBox("Скрыть меню учащихся");classCardboard=new QCheckBox("Cardboard учащихся");for(auto pair:{qMakePair(classAudio,QString("audio")),qMakePair(classHide,QString("hide")),qMakePair(classCardboard,QString("cardboard"))}){options->addWidget(pair.first);connect(pair.first,&QCheckBox::toggled,this,[this,key=pair.second](bool on){cmd(key,{{"value",on}});});}brushToggle=new QCheckBox("Кисть");options->addWidget(brushToggle);inkWidth=new QDoubleSpinBox;inkWidth->setRange(.1,3);inkWidth->setSingleStep(.1);inkWidth->setValue(.5);options->addWidget(inkWidth);auto *color=new QPushButton("Цвет");options->addWidget(color);auto configure=[this]{sphere->configureInk(role=="teacher"&&brushToggle->isChecked(),inkColor,float(inkWidth->value()));};connect(brushToggle,&QCheckBox::toggled,this,[configure]{configure();});connect(inkWidth,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[configure]{configure();});connect(color,&QPushButton::clicked,this,[this,configure]{auto c=QColorDialog::getColor(inkColor,this);if(c.isValid()){inkColor=c;configure();}});for(auto action:{QString("ink-undo"),QString("ink-clear")}){auto *b=new QPushButton(action=="ink-undo"?"↶":"Очистить");options->addWidget(b);connect(b,&QPushButton::clicked,this,[this,action]{auto list=lesson["scenes"].toArray();int i=number(lesson["index"]);if(i>=0&&i<list.size())cmd(action,{{"scene",number(list.at(i).toObject()["id"])}});});}voiceButton=new QPushButton("🎙 Голос");options->addWidget(voiceButton);connect(voiceButton,&QPushButton::clicked,this,[this]{startVoice();});options->addStretch();connect(&followTick,&QTimer::timeout,this,[this]{if(followView->isChecked())sendView();});teacher->hide();right->addWidget(teacher);
  sphere=new Sphere;sphere->inkFinished=[this](QJsonObject stroke){auto list=lesson["scenes"].toArray();int i=number(lesson["index"]);if(role=="teacher"&&i>=0&&i<list.size()&&number(activeScene["id"])==number(list.at(i).toObject()["id"]))cmd("ink",{{"scene",number(activeScene["id"])},{"stroke",stroke}});};sphere->layerDiagnostic=[this](QString msg){log(msg);};stage=new DrawerStage;stage->install(sphere,catalogDrawer,sceneDrawer);right->addWidget(stage,1);
  connect(browse,&QPushButton::clicked,this,[this]{if(mode=="viewer"||role=="teacher")stage->showCatalog(!stage->catalogOpen());else status->setText("Каталог доступен в режиме просмотра");});connect(sceneDrawerButton,&QPushButton::clicked,this,[this]{stage->showScenes(!stage->scenesOpen());});connect(closeCatalog,&QPushButton::clicked,this,[this]{stage->showCatalog(false);});connect(closeScenes,&QPushButton::clicked,this,[this]{stage->showScenes(false);});
  mediaPanel=new QWidget;mediaPanel->setObjectName("mediaPanel");auto *media=new QHBoxLayout(mediaPanel);right->addWidget(mediaPanel);mediaPanel->hide();auto *desc=new QPushButton("Описание");media->addWidget(desc);connect(desc,&QPushButton::clicked,this,[this]{showDescription();});autoButton=new QPushButton("Авто: выкл");autoButton->setCheckable(true);media->addWidget(autoButton);connect(autoButton,&QPushButton::toggled,this,[this](bool on){autoTour=on;autoButton->setText(on?"Авто: вкл":"Авто: выкл");advance.stop();if(on&&mode=="viewer"&&index>=0&&index+1<scenes.size()){int sec=number(scenes.at(index).toObject()["duration_seconds"]);if(sec>0)advance.start(qBound(1,sec,86400)*1000);}});
  guideButton=new QPushButton("Аудиогид");guideButton->setEnabled(false);media->addWidget(guideButton);connect(guideButton,&QPushButton::clicked,this,[this]{if(audio.playbackState()==QMediaPlayer::PlayingState){guideEnabled=false;audio.pause();}else{guideEnabled=true;if(mode=="viewer"||lesson["audio"].toBool(true))audio.play();}});guideSeek=new QSlider(Qt::Horizontal);guideSeek->setRange(0,0);media->addWidget(guideSeek,1);connect(guideSeek,&QSlider::sliderMoved,this,[this](int p){audio.setPosition(qint64(p)*1000);});connect(&audio,&QMediaPlayer::durationChanged,this,[this](qint64 d){guideSeek->setRange(0,int(d/1000));});connect(&audio,&QMediaPlayer::positionChanged,this,[this](qint64 p){if(!guideSeek->isSliderDown())guideSeek->setValue(int(p/1000));});connect(&audio,&QMediaPlayer::playbackStateChanged,this,[this](auto state){guideButton->setText(state==QMediaPlayer::PlayingState?"Пауза аудиогида":"Аудиогид");});
  musicPanel=new QWidget;musicPanel->setObjectName("mediaPanel");auto *musicRow=new QHBoxLayout(musicPanel);right->addWidget(musicPanel);musicPanel->hide();auto *prev=new QPushButton("◀");musicButton=new QPushButton("Музыка ▶");auto *next=new QPushButton("▶▶");musicTitle=new QLabel("Музыка");auto *volume=new QSlider(Qt::Horizontal);volume->setRange(0,100);volume->setValue(35);volume->setMaximumWidth(110);musicRow->addWidget(prev);musicRow->addWidget(musicButton);musicRow->addWidget(next);musicRow->addWidget(musicTitle,1);musicRow->addWidget(new QLabel("Громкость"));musicRow->addWidget(volume);
  music.setAudioOutput(&musicOutput);musicOutput.setDevice(QMediaDevices::defaultAudioOutput());musicOutput.setMuted(false);musicOutput.setVolume(.35f);log("Музыка: аудиовыход "+musicOutput.device().description());connect(volume,&QSlider::valueChanged,this,[this](int v){musicOutput.setVolume(v/100.f);});connect(prev,&QPushButton::clicked,this,[this]{playMusic(trackIndex<0?0:trackIndex-1);});connect(next,&QPushButton::clicked,this,[this]{playMusic(trackIndex+1);});connect(musicButton,&QPushButton::clicked,this,[this]{if(musicLoading){++mediaSerial;musicLoading=false;musicWanted=false;musicButton->setText("Музыка ▶");musicTitle->setText("Загрузка отменена");return;}if(music.playbackState()==QMediaPlayer::PlayingState){musicWanted=false;music.pause();}else{musicWanted=true;if(trackIndex<0||music.source().isEmpty()||music.mediaStatus()==QMediaPlayer::InvalidMedia)playMusic(qMax(0,trackIndex));else music.play();}});connect(&music,&QMediaPlayer::playbackStateChanged,this,[this](auto state){if(!musicLoading)musicButton->setText(state==QMediaPlayer::PlayingState?"Музыка II":"Музыка ▶");log(QString("Музыка: playbackState=%1").arg(int(state)));if(state==QMediaPlayer::PlayingState&&trackIndex>=0&&trackIndex<tracks.size()){auto t=tracks.at(trackIndex).toObject();musicTitle->setText(t["title"].toString()+" — "+t["artist"].toString());}});connect(&music,&QMediaPlayer::mediaStatusChanged,this,[this](auto state){log(QString("Музыка: mediaStatus=%1, duration=%2").arg(int(state)).arg(music.duration()));if(state==QMediaPlayer::EndOfMedia&&musicWanted)playMusic(trackIndex+1);});connect(&music,&QMediaPlayer::errorOccurred,this,[this](auto,QString message){log("Музыка: "+message);if(musicLoading)return;auto source=music.source();if(!musicRetried&&musicWanted&&source.isLocalFile()&&mediaAllowed(musicRemote)){musicRetried=true;auto serial=mediaSerial;QTimer::singleShot(0,this,[this,source,serial]{if(serial!=mediaSerial||!musicWanted)return;music.stop();music.setSource({});QFile::remove(source.toLocalFile());log("Музыка: повтор напрямую с сайта");music.setSource(musicRemote);music.play();});return;}musicWanted=false;musicTitle->setText("Ошибка музыки: "+message);musicButton->setText("Музыка ▶");});connect(&audio,&QMediaPlayer::errorOccurred,this,[this](auto,QString message){log("Аудиогид: "+message);});
  setStyleSheet(R"QSS(
 QWidget{background:#101c28;color:#eaf3f8;font-family:"Segoe UI";font-size:13px;}
 QMainWindow{background:#0b141e;} QToolBar{background:#142431;border:0;spacing:6px;padding:7px;}
 QLabel#brand{font-size:20px;font-weight:700;color:#55dfc7;padding:0 12px;}
 QLabel#sceneTitle{font-size:15px;font-weight:600;padding:0 8px;}
 QLabel#drawerTitle{font-size:17px;font-weight:600;color:#eaf3f8;}
 QFrame#drawer{background:#142431;border:1px solid #344b5a;border-radius:14px;}
 QFrame#drawer QWidget{background:transparent;} QWidget#mediaPanel{background:#142431;}
 QPushButton,QToolButton,QComboBox,QLineEdit{background:#203747;border:1px solid #314b5c;border-radius:8px;padding:7px 10px;color:#eaf3f8;}
 QPushButton:hover,QToolButton:hover{background:#305164;border-color:#60b7b3;}
 QPushButton:checked{background:#48cdb7;color:#102c2b;} QPushButton:disabled,QToolButton:disabled{color:#647d8a;}
 QMenu{background:#203747;border:1px solid #3d586a;padding:5px;} QMenu::item{padding:8px 22px;} QMenu::item:selected{background:#31566a;}
 QListWidget{background:transparent;border:0;outline:0;} QListWidget::item{background:transparent;}
 QTabWidget::pane{border:0;} QTabBar::tab{background:#203747;border-radius:7px;padding:9px 16px;margin-right:4px;} QTabBar::tab:selected{background:#30665f;color:#fff;}
 QScrollBar:vertical{background:#142431;width:8px;} QScrollBar:horizontal{background:#142431;height:8px;} QScrollBar::handle{background:#456477;border-radius:4px;} QScrollBar::add-line,QScrollBar::sub-line{height:0;width:0;}
 QStatusBar{background:#142431;color:#8faab9;} QSlider::groove:horizontal{height:4px;background:#345363;} QSlider::handle:horizontal{background:#55dfc7;width:12px;margin:-4px 0;border-radius:6px;}
 )QSS");setCentralWidget(root);status=new QLabel;statusBar()->addWidget(status,1);gpuLabel=new QLabel;statusBar()->addPermanentWidget(gpuLabel);connect(&gpuTick,&QTimer::timeout,this,[this]{gpuLabel->setText(sphere->diagnostics());});gpuTick.start(1000);stage->showCatalog(true);
  capture.setAudioInput(&microphone);capture.setRecorder(&recorder);recordLimit.setSingleShot(true);connect(&recordLimit,&QTimer::timeout,this,[this]{stopVoice();});connect(&recorder,&QMediaRecorder::recorderStateChanged,this,[this](auto state){if(state==QMediaRecorder::StoppedState)finishVoice();});connect(&recorder,&QMediaRecorder::errorOccurred,this,[this](auto,QString message){recordLesson.clear();stopVoice(false);log("Микрофон: "+message);status->setText(message);});voicePlayer.setAudioOutput(&voiceOutput);voiceOutput.setVolume(1.f);connect(&voicePlayer,&QMediaPlayer::playbackStateChanged,this,[this](auto state){if(state==QMediaPlayer::PlayingState)output.setVolume(.25f);});connect(&voicePlayer,&QMediaPlayer::mediaStatusChanged,this,[this](auto state){if(state==QMediaPlayer::EndOfMedia)QTimer::singleShot(0,this,[this,epoch=voiceEpoch]{if(epoch==voiceEpoch&&voiceBusy)endVoice();});});connect(&voicePlayer,&QMediaPlayer::errorOccurred,this,[this](auto,QString message){log("Голос: "+message);QTimer::singleShot(0,this,[this,epoch=voiceEpoch]{if(epoch==voiceEpoch&&voiceBusy)endVoice();});});audio.setAudioOutput(&output);connect(&cameraTick,&QTimer::timeout,this,[this]{updateCamera();});cameraTick.start(30);advance.setSingleShot(true);connect(&advance,&QTimer::timeout,this,[this]{freeScene(index+1);});connect(&poll,&QTimer::timeout,this,[this]{tick();});connect(catalog,&QListWidget::itemClicked,this,[this](auto *i){openItem(i);});
  connect(&tileTick,&QTimer::timeout,this,[this]{QElapsedTimer t;t.start();tiles.view(sphere->yaw,sphere->pitch,sphere->fov,sphere->width(),sphere->height());sphere->traceEvent("tile_tick",t.nsecsElapsed()/1e6);});tileTick.start(100);
  connect(&net,&QNetworkAccessManager::sslErrors,this,[this](QNetworkReply *r,const QList<QSslError>& errors){for(const auto &e:errors)log("TLS "+safeUrl(r->url())+": "+e.errorString());});
  log("MiniVR Desktop запущен");if(!sphere->tracePath().isEmpty())log("Frame trace: "+sphere->tracePath());QStringList formats;for(const auto &f:QImageReader::supportedImageFormats())formats<<QString::fromLatin1(f);log("Доступные форматы: "+formats.join(", "));if(!formats.contains("webp"))log("ВНИМАНИЕ: отсутствует декодер WebP (Qt Image Formats / imageformats/qwebp.dll)");loadCatalog();loadMusic();
 }
};
int main(int argc,char**argv){QSurfaceFormat format;format.setVersion(3,3);format.setProfile(QSurfaceFormat::CoreProfile);QSurfaceFormat::setDefaultFormat(format);QApplication app(argc,argv);QImageReader::setAllocationLimit(512);app.setApplicationName("MiniVR");if(app.arguments().contains("--check-image-formats")){QImage source(8,8,QImage::Format_RGB32);source.fill(Qt::red);QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);if(!source.save(&buffer,"WEBP"))return 2;buffer.close();QImage decoded=QImage::fromData(bytes,"WEBP");return decoded.size()==source.size()?0:3;}Window window;window.show();return app.exec();}
