#ifdef MINIVR_WITH_THREEPP
#include "threepp-backend.h"
#endif
#include <QtWidgets>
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
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <array>
#include <memory>
#include <functional>

class Sphere final:public QOpenGLWidget,protected QOpenGLFunctions_3_3_Core {
 QOpenGLShaderProgram shader,layerShader;
 QString activeBackend="OpenGL";
#ifdef MINIVR_WITH_THREEPP
 std::unique_ptr<MiniThree::Backend> threeBackend;
 bool threeFailed=false;
 bool preferThree=!qEnvironmentVariableIsSet("MINIVR_LEGACY_GL");
 void disableThree(QString reason){threeFailed=true;activeBackend="OpenGL";if(threeBackend){threeBackend->dispose(*this);threeBackend.reset();}if(layerDiagnostic)layerDiagnostic("ThreePP fallback: "+reason);glBindFramebuffer(GL_FRAMEBUFFER,defaultFramebufferObject());}
#endif
 struct GpuLayer{GLuint vao=0,vbo=0;std::unique_ptr<QOpenGLTexture> image,mask;};
 std::vector<GpuLayer> gpuLayers;GLuint layerEbo=0;GLsizei layerIndexCount=0;
 std::unique_ptr<QOpenGLTexture> cleanBackdrop;
 QImage layerPhoto,layerDepth;QJsonObject layerEffects;
 LayerDepth::Prepared pendingLayers;bool layersChanged=false,layerReady=false,prepRunning=false,prepAgain=false;
 quint64 layerEpoch=0; QFutureWatcher<LayerDepth::Prepared> layerWatcher;
 void clearGpuLayers(){for(auto &l:gpuLayers){if(l.vbo)glDeleteBuffers(1,&l.vbo);if(l.vao)glDeleteVertexArrays(1,&l.vao);}gpuLayers.clear();if(layerEbo)glDeleteBuffers(1,&layerEbo);layerEbo=0;layerIndexCount=0;cleanBackdrop.reset();}
 void clearLayers(){++layerEpoch;layerPhoto={};layerDepth={};layerEffects={};pendingLayers={};layersChanged=true;prepAgain=false;update();}
 void scheduleLayers(){
  if(layerPhoto.isNull()||layerDepth.isNull()||strength<=0||projection!=360||stereo!=0||!layerEffects["parallaxEnabled"].toBool())return;
  if(prepRunning){prepAgain=true;return;}
  prepRunning=true;prepAgain=false;const auto epoch=layerEpoch;
  auto photo=layerPhoto,depth=layerDepth;auto fx=layerEffects;
  QString root=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);if(!root.isEmpty())root+="/prepared-layers";
  auto connection=std::make_shared<QMetaObject::Connection>();
  *connection=connect(&layerWatcher,&QFutureWatcher<LayerDepth::Prepared>::finished,this,[this,epoch,connection]{
   disconnect(*connection);prepRunning=false;auto result=layerWatcher.result();
   if(epoch==layerEpoch&&!result.layers.isEmpty()){if(layerDiagnostic)layerDiagnostic(QString("[%1] Подготовленные слои: %2").arg(result.cacheHit?"КЕШ":"РАСЧЁТ").arg(result.layers.size()));pendingLayers=std::move(result);layersChanged=true;update();}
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
 QImage pendingAtlas,pendingLookup,lastTileLookup,lastTileAtlas; bool fullTileUpload=true; TileStream::Level tileLevel; bool tilesChanged=false; std::unique_ptr<QOpenGLTexture> tileAtlas,tileLookup;
 std::unique_ptr<QOpenGLTexture> maps[3]; QImage mapImages[3]; bool mapChanged[3]={false,false,false};
 std::array<float,12> depthLevels{};
 QTimer frameTimer; QElapsedTimer clock; QElapsedTimer fpsClock,animationClock,paintClock; qint64 paintNs=0; int paintCount=0; double cpuMs=0; float manualGain=1,rotationGain=1,windowStrength=0,autoAmplitude=0,autoSpeed=1; bool autoDepth=false; int frames=0; QString gpuInfo; double fps=0, frameMs=0; QVector3D shift,targetShift,shiftVelocity; float strength=0,nonlinear=0,water=0,foliage=0,waterSpeed=1,foliageSpeed=1; int depthMode=1; bool dragging=false;
 std::unique_ptr<QOpenGLTexture> makeTexture(QImage im){if(im.isNull())return {};GLint max=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max);if(im.width()>max||im.height()>max)im=im.scaled(max,max,Qt::KeepAspectRatio,Qt::SmoothTransformation);auto t=std::make_unique<QOpenGLTexture>(im.convertToFormat(QImage::Format_RGBA8888),QOpenGLTexture::DontGenerateMipMaps);t->setWrapMode(QOpenGLTexture::DirectionS,QOpenGLTexture::Repeat);t->setWrapMode(QOpenGLTexture::DirectionT,QOpenGLTexture::ClampToEdge);t->setMinMagFilters(QOpenGLTexture::Linear,QOpenGLTexture::Linear);return t;}
 void animate(){const float dt=animationClock.isValid()?qBound(.001f,float(animationClock.restart())/1000.f,.05f):.016f,omega=10.f,decay=std::exp(-omega*dt);if(!animationClock.isValid())animationClock.start();auto change=shift-targetShift;auto term=shiftVelocity+change*omega;shift=targetShift+(change+term*dt)*decay;shiftVelocity=(shiftVelocity-term*(omega*dt))*decay;if((shift-targetShift).lengthSquared()<.000001f&&shiftVelocity.lengthSquared()<.000001f){shift=targetShift;shiftVelocity={};}if(autoDepth||particleCount>0||fog>0||cycle||(water>0&&maps[1])||(foliage>0&&maps[2])||(shift-targetShift).lengthSquared()>0||shiftVelocity.lengthSquared()>0)update();else{update();frameTimer.stop();}}
 GLuint vao=0; QPointF last;
 QOpenGLShaderProgram particleShader; bool particleReady=false; int particleKind=0,particleCount=0;float particleSpeed=1,particleWind=0,particleOpacity=.8f,fog=0,fogHeight=0,stars=0,dayPhase=.65f,dayCycleSeconds=180,beam=0;bool day=false,cycle=false;QVector3D sunDirection{0,0,1};
public:
 std::function<void(QString)> layerDiagnostic;
 float yaw=0,pitch=0,fov=75; int projection=360,stereo=0; bool locked=false;
 explicit Sphere(QWidget *p=nullptr):QOpenGLWidget(p){setMinimumSize(400,300);setMouseTracking(true);clock.start();fpsClock.start();frameTimer.setTimerType(Qt::PreciseTimer);connect(this,&QOpenGLWidget::frameSwapped,this,[this]{++frames;});connect(&frameTimer,&QTimer::timeout,this,[this]{animate();});}
 ~Sphere(){if(context()){makeCurrent();
#ifdef MINIVR_WITH_THREEPP
 if(threeBackend){threeBackend->dispose(*this);threeBackend.reset();}
#endif
 clearGpuLayers();texture.reset();tileAtlas.reset();tileLookup.reset();for(auto &m:maps)m.reset();if(vao)glDeleteVertexArrays(1,&vao);doneCurrent();}}
 void tiles(QImage atlas,QImage lookup,TileStream::Level l={}){if(l.id!=tileLevel.id||lookup.isNull()||lastTileLookup.size()!=lookup.size())fullTileUpload=true;pendingAtlas=std::move(atlas);pendingLookup=std::move(lookup);tileLevel=l;tilesChanged=true;update();}
 void baseImage(QImage im){pending=std::move(im);changed=true;update();}
 void image(QImage im){if(im.isNull())clearLayers();else{layerPhoto=im;scheduleLayers();}baseImage(std::move(im));}
 void computeDepthLevels(const QImage &im){
  std::array<int,256> histogram{};auto gray=im.convertToFormat(QImage::Format_Grayscale8);int total=0;
  for(int y=0;y<gray.height();y+=2){const auto *line=gray.constScanLine(y);for(int x=0;x<gray.width();x+=2){++histogram[line[x]];++total;}}
  int bin=0,sum=histogram[0];for(int i=0;i<12;i++){int target=int((i+.5)*total/12.0);while(bin<255&&sum<target)sum+=histogram[++bin];depthLevels[i]=total?bin/255.f:i/11.f;}
 }
 void effectMap(int i,QImage im){if(i<0||i>2)return;if(i==0&&!im.isNull()&&im.width()!=2*im.height())im={};if(im.width()>2048)im=im.scaledToWidth(2048,Qt::SmoothTransformation);if(i==0){computeDepthLevels(im);layerDepth=im;scheduleLayers();}mapImages[i]=std::move(im);mapChanged[i]=true;if(!mapImages[i].isNull()&&i>0)frameTimer.start(16);update();}
 void resetEffects(){clearLayers();for(int i=0;i<3;i++)effectMap(i,{});strength=water=foliage=fog=stars=beam=0;autoDepth=false;animationClock.invalidate();particleCount=particleKind=0;day=cycle=false;shift=targetShift=shiftVelocity={};dragging=false;frameTimer.stop();update();}
 void effects(QJsonObject fx){layerEffects=fx;auto n=[&](const char*k,double d){auto v=fx.value(k);return v.isString()?v.toString().toDouble():v.toDouble(d);};strength=fx["parallaxEnabled"].toBool()?qBound(0.,n("parallaxStrength",0),100.)/100.:0;
 manualGain=qBound(0.,n("parallaxMotionStrength",100),200.)/100.;rotationGain=qBound(0.,n("parallaxRotationStrength",100),200.)/100.;windowStrength=fx["parallaxDepthWindow"].toBool()?qBound(0.,n("parallaxDepthWindowStrength",50),100.)/100.:0;autoDepth=strength>0&&fx["parallaxAuto"].toBool();autoAmplitude=qBound(0.,n("parallaxAutoAmplitude",30),100.)/100.;autoSpeed=qBound(.1,n("parallaxAutoSpeed",1),10.);nonlinear=fx["parallaxNonlinear"].toBool()?qBound(0.,n("parallaxNonlinearStrength",50),100.)/100.:0;water=fx["parallaxWaterMotion"].toBool()?qBound(0.,n("parallaxWaterStrength",45),100.)/100.:0;foliage=fx["parallaxMicroMotion"].toBool()?qBound(0.,n("parallaxMicroMotionStrength",60),100.)/100.:0;waterSpeed=qBound(.1,n("parallaxWaterSpeed",1),5.);foliageSpeed=qBound(.1,n("parallaxMicroMotionSpeed",1),5.);QStringList kinds={"none","rain","snow","leaves","insects","dust","birds","bubbles"};particleKind=int(qMax<qsizetype>(0,kinds.indexOf(fx["particles"].toString())));if(!particleKind&&fx["fireflies"].toBool())particleKind=4;double density=qBound(0.,n("density",0),100.);if(particleKind==4&&fx["fireflies"].toBool())density=qMax(density,qBound(0.,n("fireflyDensity",40),100.));particleCount=particleKind?int(density*(particleKind==1?8:particleKind==6?.4:4)):0;
 particleSpeed=qBound(.1,n("speed",1),4.);particleWind=qBound(-8.,n("wind",0),8.);particleOpacity=qBound(0.,n("opacity",80),100.)/100.;
 fog=fx["fog"].toBool()?qBound(0.,n("fogDensity",40),100.)/100.:0;fogHeight=qBound(-10.,n("fogHeight",0),10.);
 stars=fx["stars"].toBool()?qBound(0.,n("starDensity",55),100.)/100.:0;
 day=fx["timeOfDay"].toBool();cycle=day&&fx["dayCycle"].toBool();dayPhase=qBound(0.,n("dayPhase",65),100.)/100.;dayCycleSeconds=qBound(30.,n("dayCycleSeconds",180),3600.);
 beam=fx["lightBeams"].toBool()?qBound(0.,n("beamIntensity",40),100.)/100.:0;float sy=n("sunYaw",0)*.0174532925f,sp=n("sunPitch",35)*.0174532925f;sunDirection=QVector3D(std::sin(sy)*std::cos(sp),std::sin(sp),std::cos(sy)*std::cos(sp));
 scheduleLayers();clock.restart();if(autoDepth||water>0||foliage>0||particleCount||fog>0||cycle)frameTimer.start(16);update();}
 void setDepthMode(int m){depthMode=m;update();}
 bool interacting()const{return dragging;}
 QString diagnostics(){const auto elapsed=fpsClock.restart();if(elapsed>0){fps=frames*1000.0/elapsed;frameMs=frames?double(elapsed)/frames:0;}frames=0;if(paintCount)cpuMs=double(paintNs)/paintCount/1e6;paintCount=0;paintNs=0;return activeBackend+" | "+gpuInfo+QString(" | FPS: %1 | Интервал: %2 мс | CPU submit: %3 мс").arg(fps,0,'f',1).arg(frameMs,0,'f',1).arg(cpuMs,0,'f',2);}
protected:
 void initializeGL() override{
  initializeOpenGLFunctions();
  auto glText=[this](GLenum key){auto p=glGetString(key);return p?QString::fromLatin1(reinterpret_cast<const char*>(p)):QString("Unknown");};
  gpuInfo=QString("%1 | %2 | OpenGL %3").arg(glText(GL_VENDOR),glText(GL_RENDERER),glText(GL_VERSION));
  ready=shader.addShaderFromSourceCode(QOpenGLShader::Vertex,R"(#version 330 core
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID==1)?3.0:-1.0,(gl_VertexID==2)?3.0:-1.0);uv=p;gl_Position=vec4(p,0,1);})") &&
  shader.addShaderFromSourceCode(QOpenGLShader::Fragment,R"(#version 330 core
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
})") && shader.link();
  particleReady=particleShader.addShaderFromSourceCode(QOpenGLShader::Vertex,R"(#version 330 core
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
})")&&particleShader.addShaderFromSourceCode(QOpenGLShader::Fragment,R"(#version 330 core
in float alpha;in float seed;out vec4 color;uniform int kind;uniform float opacity,phase;
void main(){vec2 p=gl_PointCoord*2.0-1.0;float r=length(p);float a=1.0-smoothstep(.2,1.0,r);vec3 c=vec3(.9,.95,1);
 if(kind==1){a=(1.0-smoothstep(.035,.16,abs(p.x+p.y*.16)))*(1.0-smoothstep(.5,1.0,abs(p.y)));c=vec3(.74,.85,.97);}
 if(kind==3){a=1.0-smoothstep(.65,.95,length(vec2(p.x*1.65,p.y)));c=mix(vec3(.45,.21,.06),vec3(.95,.65,.18),seed);}
 if(kind==4){c=vec3(1,.83,.32);a*=.5+.5*sin(phase*3.0+seed*40.0);}
 if(kind==5)c=vec3(.85,.76,.58);
 if(kind==6){a=(1.0-smoothstep(.04,.19,abs(p.y-abs(p.x)*(.3+.24*sin(phase*6.0+seed*12.0)))))*(1.0-smoothstep(.6,1.0,abs(p.x)));c=vec3(.12,.15,.18);}
 if(kind==7){a=smoothstep(.55,.78,r)*(1.0-smoothstep(.86,1.0,r));c=vec3(.75,.91,.98);}
 color=vec4(c,a*alpha*opacity);}
)")&&particleShader.link();
  layerReady=layerShader.addShaderFromSourceCode(QOpenGLShader::Vertex,R"(#version 330 core
layout(location=0)in vec3 pos;layout(location=1)in vec2 texCoord;
out vec2 layerUv;out vec3 worldDir;
uniform float yaw,pitch,scale,aspect;uniform vec3 shift;
void main(){float cy=cos(yaw),sy=sin(yaw),c=cos(pitch),s=sin(pitch);
 vec3 origin=vec3(cy*shift.x,shift.y,-sy*shift.x)+vec3(sy*c,s,cy*c)*shift.z;
 vec3 p=pos-origin;worldDir=p;layerUv=texCoord;
 p=vec3(cy*p.x-sy*p.z,p.y,sy*p.x+cy*p.z);p=vec3(p.x,c*p.y-s*p.z,s*p.y+c*p.z);
 gl_Position=vec4(p.x/(scale*aspect),p.y/scale,p.z*1.002-.2,p.z);
})") && layerShader.addShaderFromSourceCode(QOpenGLShader::Fragment,R"(#version 330 core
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
})")&&layerShader.link();
  if(!layerReady&&layerDiagnostic)layerDiagnostic("Ошибка шейдера слоёв: "+layerShader.log());
  glGenVertexArrays(1,&vao);
 }
 void paintGL() override{
  paintClock.start();struct PaintScope{QElapsedTimer &clock;qint64 &ns;int &count;~PaintScope(){ns+=clock.nsecsElapsed();++count;}} measure{paintClock,paintNs,paintCount};
  glClearColor(.025f,.04f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);
  if(!ready){QPainter p(this);p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,"OpenGL shader initialization failed");return;}
#ifdef MINIVR_WITH_THREEPP
  if(preferThree&&!threeFailed&&!threeBackend){try{threeBackend=std::make_unique<MiniThree::Backend>();threeBackend->initialize(qMax(1,width()),qMax(1,height()));}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
  if(changed){
#ifdef MINIVR_WITH_THREEPP
   if(threeBackend){try{threeBackend->setImage(pending);}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
   texture=makeTexture(pending);pending={};changed=false;
  }
  for(int i=0;i<3;i++)if(mapChanged[i]){maps[i]=makeTexture(mapImages[i]);mapImages[i]={};mapChanged[i]=false;}
  if(tilesChanged){
   if(pendingAtlas.isNull()||pendingLookup.isNull()){tileAtlas.reset();tileLookup.reset();}
   else if(!tileAtlas||!tileLookup||tileLookup->width()!=pendingLookup.width()||tileLookup->height()!=pendingLookup.height()){tileAtlas=makeTexture(pendingAtlas);tileLookup=makeTexture(pendingLookup);}
   else{
    auto lookup=pendingLookup.convertToFormat(QImage::Format_RGBA8888);
    for(int y=0;y<lookup.height();++y)for(int x=0;x<lookup.width();++x){auto loc=lookup.pixelColor(x,y);if(!loc.alpha())continue;int sx=loc.red()*512,sy=loc.green()*512;if(!fullTileUpload&&lastTileLookup.pixelColor(x,y)==loc&&!lastTileAtlas.isNull()){bool same=true;for(int row=0;row<512;++row){if(std::memcmp(pendingAtlas.constScanLine(sy+row)+sx*4,lastTileAtlas.constScanLine(sy+row)+sx*4,512*4)!=0){same=false;break;}}if(same)continue;}auto patch=pendingAtlas.copy(sx,sy,512,512).convertToFormat(QImage::Format_RGBA8888);tileAtlas->bind(4);glTexSubImage2D(GL_TEXTURE_2D,0,sx,sy,512,512,GL_RGBA,GL_UNSIGNED_BYTE,patch.constBits());tileAtlas->release(4);}
    tileLookup->bind(5);glTexSubImage2D(GL_TEXTURE_2D,0,0,0,lookup.width(),lookup.height(),GL_RGBA,GL_UNSIGNED_BYTE,lookup.constBits());tileLookup->release(5);
   }
   lastTileLookup=pendingLookup;lastTileAtlas=pendingAtlas;fullTileUpload=false;pendingAtlas={};pendingLookup={};tilesChanged=false;
  }
  if(layersChanged){
#ifdef MINIVR_WITH_THREEPP
   if(threeBackend){try{threeBackend->setLayers(pendingLayers);}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}}
#endif
   if(layerReady)uploadLayers();pendingLayers={};layersChanged=false;
  }
  if(!texture)return;
  bool layered=layerReady&&depthMode==1&&strength>0&&projection==360&&stereo==0&&!gpuLayers.empty()&&cleanBackdrop;
  activeBackend="OpenGL";
#ifdef MINIVR_WITH_THREEPP
  // Keep the established shader backend for features not yet ported, including
  // high-resolution tile compositing and stereo/180-degree projections.
  bool special=projection!=360||stereo!=0||particleCount>0||fog>0||stars>0||day||beam>0||(water>0&&maps[1])||(foliage>0&&maps[2])||(strength>0&&depthMode!=0&&!layered);
  bool highTiles=tileAtlas&&tileLookup&&(tileLevel.w>texture->width()||layered);
  if(threeBackend&&!special&&!highTiles&&(!layered||threeBackend->hasLayers())){
   float time=float(clock.elapsed())/1000.f;
   QVector3D cameraShift=locked||dragging?QVector3D{}:shift;
   if(!locked&&!dragging&&autoDepth){float phase=time*autoSpeed,sway=strength*autoAmplitude*rotationGain;cameraShift+=QVector3D(std::sin(phase)*sway*.85f,std::sin(phase*.65f+.4f)*sway*.18f,std::cos(phase)*sway*.2f);}
   try{if(threeBackend->draw(*this,defaultFramebufferObject(),qRound(width()*devicePixelRatioF()),qRound(height()*devicePixelRatioF()),yaw,pitch,fov,layered?cameraShift:QVector3D{},layered)){activeBackend="ThreePP";return;}disableThree("framebuffer presentation failed");}catch(const std::exception&e){disableThree(QString::fromUtf8(e.what()));}
  }
#endif
  glBindFramebuffer(GL_FRAMEBUFFER,defaultFramebufferObject());glViewport(0,0,qRound(width()*devicePixelRatioF()),qRound(height()*devicePixelRatioF()));glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
  auto *baseTexture=layered?cleanBackdrop.get():texture.get();
  shader.bind();baseTexture->bind(0);shader.setUniformValue("layerBackdrop",int(layered));shader.setUniformValue("photo",0);shader.setUniformValue("yaw",yaw*.0174532925f);shader.setUniformValue("pitch",pitch*.0174532925f);shader.setUniformValue("scale",std::tan(fov*.00872664625f));shader.setUniformValue("aspect",float(width())/qMax(1,height()));shader.setUniformValue("projection",projection);shader.setUniformValue("stereo",stereo);
  shader.setUniformValueArray("depthLevels",depthLevels.data(),12,1);shader.setUniformValue("depthMode",depthMode);shader.setUniformValue("strength",strength);shader.setUniformValue("nonlinear",nonlinear);
  float time=float(clock.elapsed())/1000.f;shader.setUniformValue("phase",time);
  QVector3D cameraShift=locked||dragging?QVector3D{}:shift;if(!locked&&!dragging&&autoDepth){float phase=time*autoSpeed;float sway=strength*autoAmplitude*rotationGain;cameraShift+=QVector3D(std::sin(phase)*sway*.85f,std::sin(phase*.65f+.4f)*sway*.18f,std::cos(phase)*sway*.2f);}shader.setUniformValue("shift",cameraShift);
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
 }
 void mousePressEvent(QMouseEvent*e)override{last=e->position();dragging=!locked&&e->button()==Qt::LeftButton;}
 void mouseMoveEvent(QMouseEvent*e)override{
  if(locked)return;
  auto pos=e->position();
  if(!dragging&&depthMode&&strength>0&&projection==360&&stereo==0){
   float x=qBound(-1.f,float(2*pos.x()/qMax(1,width())-1),1.f),y=qBound(-1.f,float(1-2*pos.y()/qMax(1,height())),1.f);
   float amount=strength*(1+windowStrength*.8f);targetShift=QVector3D((x*(1-.24f*x*x)*.9f+x*amount*.35f)*manualGain,(y*(1-.24f*y*y)*.54f+y*amount*.2f)*manualGain,windowStrength*amount*.12f*manualGain);frameTimer.start(16);
  }
  if(dragging&&(e->buttons()&Qt::LeftButton)){shift=targetShift=shiftVelocity={};auto d=pos-last;yaw=std::fmod(yaw-float(d.x())*.18f,360.f);pitch=qBound(-85.f,pitch+float(d.y())*.18f,85.f);update();}last=pos;
 }
 void leaveEvent(QEvent*e)override{targetShift={};if(strength>0)frameTimer.start(16);QOpenGLWidget::leaveEvent(e);}
 void mouseReleaseEvent(QMouseEvent*)override{dragging=false;if(strength>0)frameTimer.start(16);}
 void wheelEvent(QWheelEvent*e)override{if(!locked){fov=qBound(30.f,fov-e->angleDelta().y()/120.f*5,95.f);update();}}
};

class Window final:public QMainWindow{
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
 Sphere *sphere; QListWidget *catalog,*tourList,*sceneList; QTabWidget *library; QLineEdit *search; QLabel *sceneTitle,*musicTitle; QPushButton *guideButton,*musicButton,*autoButton; QSlider *guideSeek; QAudioOutput musicOutput; QMediaPlayer music; QJsonArray tracks; int trackIndex=-1; bool guideEnabled=true,autoTour=false; QJsonObject activeScene; QJsonArray cameraKeys; QTimer cameraTick; struct CameraFrame{double time,yaw,pitch,fov;}; QList<CameraFrame> cameraTrack; CameraFrame lastCamera{}; bool cameraApplied=false;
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
 QWidget *teacher; QTimer poll,advance,rotate,gpuTick; QLabel *gpuLabel=nullptr; QList<QWidget*> hiddenForFullscreen; bool immersive=false,wasMaximized=false;
 void toggleImmersive(){
  if(immersive){immersive=false;for(auto *w:hiddenForFullscreen)w->show();hiddenForFullscreen.clear();if(wasMaximized)showMaximized();else showNormal();return;}
  immersive=true;wasMaximized=isMaximized();hiddenForFullscreen.clear();
  for(auto *w:centralWidget()->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly)){if(w!=sphere&&w->isVisible()){hiddenForFullscreen.append(w);w->hide();}}
  for(auto *w:findChildren<QToolBar*>())if(w->isVisible()){hiddenForFullscreen.append(w);w->hide();}
  if(statusBar()->isVisible()){hiddenForFullscreen.append(statusBar());statusBar()->hide();}
  showFullScreen();sphere->setFocus();
 } QMediaPlayer audio; QAudioOutput output;
 QJsonArray scenes; QJsonObject lesson; QString csrf,role,mode="viewer",currentKey; int generation=0,index=0,group=0; bool polling=false,commanding=false;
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
 void filterCatalog(){auto q=search->text();for(auto *list:{catalog,tourList})for(int i=0;i<list->count();i++)list->item(i)->setHidden(!list->item(i)->text().contains(q,Qt::CaseInsensitive));}
 void loadMusic(){request("/api/mobile.php?action=music",[this](QJsonObject o){tracks=o["tracks"].toArray();musicTitle->setText(tracks.isEmpty()?"Нет музыки":"Выберите воспроизведение");});}
 void playMusic(int i){if(tracks.isEmpty())return;int count=int(tracks.size());i=(i%count+count)%count;auto t=tracks.at(i).toObject();auto u=url(t["file_path"].toString());if(!mediaAllowed(u)){log("Недопустимый адрес музыки");return;}trackIndex=i;musicTitle->setText(t["title"].toString()+" — "+t["artist"].toString());auto serial=++mediaSerial;music.stop();cachedAudio(u,[this,serial](QUrl local){if(serial!=mediaSerial)return;music.setSource(local);music.play();});}
 void showDescription(){QString description=activeScene["description"].toString();QDialog dialog(this);dialog.setWindowTitle(activeScene["title"].toString());dialog.resize(720,480);auto *layout=new QVBoxLayout(&dialog);auto *text=new QTextBrowser; text->setOpenLinks(false);text->setPlainText(description.isEmpty()?"Описание отсутствует":description);layout->addWidget(text);dialog.exec();}
 void sceneNavigation(){QSignalBlocker b(sceneList);sceneList->clear();for(auto v:scenes)sceneList->addItem(v.toObject()["title"].toString());sceneList->setCurrentRow(index);sceneList->setVisible(mode=="viewer"&&!scenes.isEmpty());}
 void loadCatalog(){
  request("/api/mobile.php?action=catalog",[this](QJsonObject o){
   if(o.isEmpty())return;++catalogueGeneration;previewQueue.clear();catalog->clear();tourList->clear();tours->clear();tourCatalog=o.value("tours").toArray();
   for(auto type:{"panoramas","tours"})for(auto v:o.value(type).toArray()){auto p=v.toObject();bool tour=QString(type)=="tours";auto *item=new QListWidgetItem(p["title"].toString(),tour?tourList:catalog);QString key=QString(type)+":"+QString::number(number(p["id"]));item->setData(Qt::UserRole+2,key);item->setSizeHint(QSize(190,145));auto path=p[tour?"cover":"preview"].toString();auto u=url(path);if(!path.isEmpty()&&mediaAllowed(u))previewQueue.enqueue({key,u});item->setData(Qt::UserRole,number(p["id"]));item->setData(Qt::UserRole+1,tour);if(tour)tours->addItem(p["title"].toString(),number(p["id"]));}
   filterCatalog();previews();status->setText("Каталог загружен");
  });
 }
 void showScene(QJsonObject p,QString key){
  if(key==currentKey)return;currentKey=key;int g=++generation;
  sphere->image(QImage());sphere->resetEffects();tiles.reset();sphere->tiles({},{});++guideSerial;audio.stop();audio.setSource(QUrl());activeScene=p;sceneTitle->setText(p["title"].toString());cameraKeys=p["camera_keyframes"].toArray();prepareCamera(p);guideButton->setEnabled(false);guideSeek->setValue(0);
  sphere->yaw=real(p["start_yaw"]);sphere->pitch=real(p["start_pitch"]);sphere->fov=qBound(30.,real(p["start_fov"],75),95.);
  sphere->projection=p["projection"].toString()=="180"?180:360;auto st=p["stereo"].toString();sphere->stereo=st=="sbs"?1:st=="tb"?2:0;
  log("Сцена: "+p["title"].toString());auto u=url(p["image"].toString());if(p["image"].toString().isEmpty()||u.scheme()!="https"||u.host()!=base.host()||u.port(443)!=base.port(443)){log("Недопустимый адрес изображения: "+safeUrl(u));status->setText("Недопустимый адрес изображения");return;}
  auto original=[this,u,g,p]{
  log("Загрузка оригинала: "+safeUrl(u));
  QNetworkRequest req(u);req.setTransferTimeout(120000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
  auto *r=net.get(req);connect(r,&QNetworkReply::finished,this,[this,r,g,p]{auto bytes=r->readAll();bool ok=r->error()==QNetworkReply::NoError;logReply(r,bytes.size());r->deleteLater();if(g!=generation)return;QImage im;QString error; if(ok){QBuffer buffer(&bytes);buffer.open(QIODevice::ReadOnly);QImageReader reader(&buffer);reader.setDecideFormatFromContent(true);auto size=reader.size();log(QString("Декодер: %1; размер %2 x %3").arg(QString::fromLatin1(reader.format())).arg(size.width()).arg(size.height()));if(size.isValid()&&(size.width()>8192||size.height()>8192)){size.scale(8192,8192,Qt::KeepAspectRatio);reader.setScaledSize(size);log("Уменьшение оригинала до 8192 для резервного режима");}im=reader.read();error=reader.errorString();}if(im.isNull()){log("Ошибка изображения: "+(ok?error:QString("сетевой запрос не выполнен")));status->setText("Ошибка загрузки панорамы — откройте Журнал");}else{log(QString("Изображение готово: %1 x %2").arg(im.width()).arg(im.height()));status->setText(p["title"].toString());}sphere->image(im);});
  };
  auto manifest=url(p["tiles_manifest"].toString());
  if(sphere->projection==360&&sphere->stereo==0&&!p["tiles_manifest"].toString().isEmpty()&&manifest.scheme()=="https"&&manifest.host()==base.host()&&manifest.port(443)==base.port(443)){
   tiles.baseReady=[this,g,p](QImage im){if(g!=generation)return;log("Базовый уровень тайлов загружен");sphere->baseImage(im);status->setText(p["title"].toString());};
   tiles.changed=[this,g](const QImage&a,const QImage&l,TileStream::Level level){if(g==generation)sphere->tiles(a,l,level);};
   tiles.failed=[this,g,original]{if(g==generation){log("Ошибка тайлов, переход к оригиналу");sphere->tiles({},{});original();}};
   log("Манифест тайлов: "+safeUrl(manifest));tiles.open(manifest);if(p["effects"].toObject()["parallaxEnabled"].toBool())original();
  }else original();
  auto a=url(p["scene_audio"].toString());if(!p["scene_audio"].toString().isEmpty()&&a.scheme()=="https"&&a.host()==base.host()){auto serial=++guideSerial;cachedAudio(a,[this,serial,g](QUrl local){if(serial!=guideSerial||g!=generation)return;audio.setSource(local);guideButton->setEnabled(true);if(guideEnabled&&(mode=="viewer"||lesson["audio"].toBool(true)))audio.play();});}
  auto fx=p["effects"].toObject();sphere->effects(fx);
  if(sphere->projection==360&&sphere->stereo==0){
   const char* keys[]={"parallaxDepth","parallaxWaterMask","parallaxFoliageMask"};
   for(int i=0;i<3;i++){auto path=fx[keys[i]].toString();if(path.isEmpty())continue;auto asset=url(path);if(asset.scheme()!="https"||asset.host()!=base.host()||asset.port(443)!=base.port(443))continue;
    QNetworkRequest mr(asset);mr.setTransferTimeout(30000);mr.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply=net.get(mr);connect(reply,&QNetworkReply::finished,this,[this,reply,g,i]{auto bytes=reply->readAll();logReply(reply,bytes.size());bool ok=reply->error()==QNetworkReply::NoError;reply->deleteLater();if(g!=generation)return;QImage im;if(ok&&bytes.size()<33554432)im.loadFromData(bytes);sphere->effectMap(i,im);});
   }
  }
  rotate.stop();rotationSpeed=qBound(0.,real(fx["rotationSpeed"],1),10.);if(mode=="viewer"&&fx["rotation"].toBool()&&rotationSpeed>0)rotate.start(30);
 }
 void freeScene(int i){if(i<0||i>=scenes.size())return;index=i;sceneNavigation();auto p=scenes.at(i).toObject();showScene(p,QString("free:%1:%2").arg(generation).arg(i));advance.stop();int sec=number(p["duration_seconds"]);if(autoTour&&sec>0&&i+1<scenes.size())advance.start(qBound(1,sec,86400)*1000);}
 void openItem(QListWidgetItem *it){
  if(mode!="viewer"||!it)return;int id=it->data(Qt::UserRole).toInt();bool t=it->data(Qt::UserRole+1).toBool();int g=++generation;advance.stop();
  request(QString("/api/mobile.php?action=%1&id=%2").arg(t?"tour":"panorama").arg(id),[this,g,t](QJsonObject o){if(g!=generation||o.isEmpty())return;if(t){scenes=o["scenes"].toArray();int start=number(o["tour"].toObject()["start_scene_id"]);int i=0;for(int j=0;j<scenes.size();j++)if(number(scenes.at(j).toObject()["id"])==start)i=j;freeScene(i);}else{scenes={};sceneNavigation();showScene(o["panorama"].toObject(),QString("p:%1").arg(g));}});
 }
 void applyLesson(QJsonObject s){
  lesson=s;auto list=s["scenes"].toArray();int i=number(s["index"]);auto state=s["status"].toString();
  status->setText(state.isEmpty()?"Ожидание экскурсии":state);
  if(i<0||i>=list.size()||(role=="student"&&state!="running"&&state!="paused")){currentKey.clear();++generation;sphere->image({});sphere->resetEffects();audio.stop();return;}
  auto scene=list.at(i).toObject();int tid=number(s["tour"]),sid=number(scene["id"]);QString key=QString("lesson:%1:%2").arg(s["lesson"].toString()).arg(sid);
  if(key!=currentKey){currentKey=key;int g=++generation;request(QString("/api/mobile.php?action=tour&id=%1").arg(tid),[this,g,key,sid](QJsonObject o){if(g!=generation)return;if(o.isEmpty()){currentKey.clear();return;}for(auto v:o["scenes"].toArray())if(number(v.toObject()["id"])==sid){currentKey.clear();showScene(v.toObject(),key);break;}});}
  auto view=s["view"].toObject();sphere->locked=role=="student"&&!view.isEmpty();if(sphere->locked){sphere->yaw=real(view["yaw"]);sphere->pitch=real(view["pitch"]);sphere->fov=real(view["fov"],75);sphere->update();}
  output.setMuted(!s["audio"].toBool(true));
 }
 void tick(){if(!group||polling||commanding)return;polling=true;int gid=group;request(QString("/api/group-lesson.php?group=%1").arg(gid),[this,gid](QJsonObject o){polling=false;if(group==gid&&!o.isEmpty()&&!commanding)applyLesson(o["state"].toObject());});}
 void cmd(QString action,QJsonObject extra={}){
  if(role!="teacher"||!group||commanding)return;commanding=true;extra["action"]=action;extra["lesson"]=lesson["lesson"];int gid=group;
  request(QString("/api/group-lesson.php?group=%1").arg(gid),[this,gid](QJsonObject o){commanding=false;if(group==gid&&!o.isEmpty())applyLesson(o["state"].toObject());},extra,true);
 }
 void selectMode(QString m){
  if(authenticating)return;
  if(!role.isEmpty()){status->setText("Сначала выйдите из учётной записи");return;}
  mode=m;teacher->setVisible(false);groups->clear();group=0;poll.stop();advance.stop();rotate.stop();audio.stop();currentKey.clear();++generation;sphere->image({});sphere->resetEffects();sphere->locked=false;output.setMuted(false);
  library->setVisible(m=="viewer");search->setVisible(m=="viewer");sceneList->hide();activeScene={};sceneTitle->clear();guideButton->setEnabled(false);if(m=="viewer"){loadCatalog();return;}
  bool ok=false;QString login=QInputDialog::getText(this,"MiniVR","Логин",QLineEdit::Normal,{},&ok);if(!ok){selectMode("viewer");return;}
  QString password=QInputDialog::getText(this,"MiniVR","Пароль",QLineEdit::Password,{},&ok);if(!ok){selectMode("viewer");return;}
  authenticating=true;request("/api/desktop-session.php?action=login",[this,m](QJsonObject o){authenticating=false;if(o.isEmpty()){selectMode("viewer");return;}role=o["role"].toString();csrf=o["csrf"].toString();groups->addItem("Выберите группу",0);for(auto v:o["groups"].toArray()){auto g=v.toObject();groups->addItem(g["name"].toString(),number(g["id"]));}teacher->setVisible(role=="teacher");status->setText(o["name"].toString());poll.start(750);},{{"username",login},{"password",password},{"role",m}},true);
 }
public:
 Window(){
  setupCache();createJournal();tiles.diagnostic=[this](QString msg){log(msg);};setWindowTitle("MiniVR Desktop");resize(1400,850);auto *bar=addToolBar("MiniVR");bar->setMovable(false);
  auto action=[this,bar](QString title,auto fn){auto *a=bar->addAction(title);connect(a,&QAction::triggered,this,fn);};
  action("Кеш",[this]{cacheSettings();});action("Журнал",[this]{journal->show();journal->raise();journal->activateWindow();});action("Просмотр",[this]{selectMode("viewer");});action("Преподаватель",[this]{selectMode("teacher");});action("Ученик",[this]{selectMode("student");});
  action("Выйти",[this]{if(role.isEmpty()){selectMode("viewer");return;}request("/api/desktop-session.php?action=logout",[this](QJsonObject o){if(o["ok"].toBool()){role.clear();csrf.clear();selectMode("viewer");}}, {},true);});
  auto *depthMenu=new QComboBox;depthMenu->addItems({"3D выключено","Параллакс: сферические слои","Ray Marching"});depthMenu->setCurrentIndex(1);bar->addWidget(depthMenu);connect(depthMenu,&QComboBox::currentIndexChanged,this,[this](int i){sphere->setDepthMode(i);});
  action("Полный экран (F11)",[this]{toggleImmersive();});auto *fullKey=new QShortcut(QKeySequence(Qt::Key_F11),this);connect(fullKey,&QShortcut::activated,this,[this]{toggleImmersive();});auto *escapeKey=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(escapeKey,&QShortcut::activated,this,[this]{if(immersive)toggleImmersive();});
  action("Назад",[this]{if(mode=="viewer")freeScene(index-1);else cmd("scene",{{"index",number(lesson["index"])-1}});});
  action("Далее",[this]{if(mode=="viewer")freeScene(index+1);else cmd("scene",{{"index",number(lesson["index"])+1}});});
  groups=new QComboBox;bar->addWidget(groups);connect(groups,&QComboBox::currentIndexChanged,this,[this]{group=groups->currentData().toInt();lesson={};currentKey.clear();++generation;audio.stop();sphere->image({});sphere->resetEffects();tick();});
  auto *root=new QWidget;auto *layout=new QHBoxLayout(root);auto *left=new QVBoxLayout;layout->addLayout(left);search=new QLineEdit;search->setPlaceholderText("Поиск экскурсий и VR-материалов");left->addWidget(search);library=new QTabWidget;library->setMinimumWidth(410);library->setMaximumWidth(520);catalog=new QListWidget;tourList=new QListWidget;for(auto *list:{catalog,tourList}){list->setViewMode(QListView::IconMode);list->setIconSize(QSize(180,102));list->setGridSize(QSize(195,150));list->setResizeMode(QListView::Adjust);list->setMovement(QListView::Static);list->setWordWrap(true);list->setUniformItemSizes(true);}library->addTab(tourList,"Экскурсии");library->addTab(catalog,"VR-материалы");left->addWidget(library,1);sceneList=new QListWidget;sceneList->setMaximumHeight(170);sceneList->hide();left->addWidget(sceneList);connect(search,&QLineEdit::textChanged,this,[this]{filterCatalog();});connect(tourList,&QListWidget::itemDoubleClicked,this,[this](auto *i){openItem(i);});connect(sceneList,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){if(mode=="viewer")freeScene(sceneList->row(item));});auto *right=new QVBoxLayout;layout->addLayout(right,1);teacher=new QWidget;auto *controls=new QHBoxLayout(teacher);tours=new QComboBox;controls->addWidget(tours,1);
  auto button=[this,controls](QString title,auto fn){auto *b=new QPushButton(title);controls->addWidget(b);connect(b,&QPushButton::clicked,this,fn);};
  button("Назначить",[this]{cmd("assign",{{"tour",tours->currentData().toInt()}});});button("Старт",[this]{cmd("start");});button("Пауза",[this]{cmd("pause");});button("Стоп",[this]{cmd("stop");});
  button("Передать взгляд",[this]{auto list=lesson["scenes"].toArray();int i=number(lesson["index"]);if(i>=0&&i<list.size())cmd("view",{{"scene",number(list.at(i).toObject()["id"])},{"yaw",sphere->yaw},{"pitch",sphere->pitch},{"fov",sphere->fov}});});
  button("Свободный взгляд",[this]{cmd("release");});teacher->hide();right->addWidget(teacher);
  sceneTitle=new QLabel("Выберите экскурсию или панораму");sceneTitle->setStyleSheet("font-size:18px;font-weight:600");right->addWidget(sceneTitle);sphere=new Sphere;sphere->layerDiagnostic=[this](QString msg){log(msg);};right->addWidget(sphere,1);
  auto *media=new QHBoxLayout;right->addLayout(media);auto *desc=new QPushButton("Описание");media->addWidget(desc);connect(desc,&QPushButton::clicked,this,[this]{showDescription();});autoButton=new QPushButton("Авто: выкл");autoButton->setCheckable(true);media->addWidget(autoButton);connect(autoButton,&QPushButton::toggled,this,[this](bool on){autoTour=on;autoButton->setText(on?"Авто: вкл":"Авто: выкл");advance.stop();if(on&&mode=="viewer"&&index>=0&&index+1<scenes.size()){int sec=number(scenes.at(index).toObject()["duration_seconds"]);if(sec>0)advance.start(qBound(1,sec,86400)*1000);}});
  guideButton=new QPushButton("Аудиогид");guideButton->setEnabled(false);media->addWidget(guideButton);connect(guideButton,&QPushButton::clicked,this,[this]{if(audio.playbackState()==QMediaPlayer::PlayingState){guideEnabled=false;audio.pause();}else{guideEnabled=true;if(mode=="viewer"||lesson["audio"].toBool(true))audio.play();}});guideSeek=new QSlider(Qt::Horizontal);guideSeek->setRange(0,0);media->addWidget(guideSeek,1);connect(guideSeek,&QSlider::sliderMoved,this,[this](int p){audio.setPosition(qint64(p)*1000);});connect(&audio,&QMediaPlayer::durationChanged,this,[this](qint64 d){guideSeek->setRange(0,int(d/1000));});connect(&audio,&QMediaPlayer::positionChanged,this,[this](qint64 p){if(!guideSeek->isSliderDown())guideSeek->setValue(int(p/1000));});connect(&audio,&QMediaPlayer::playbackStateChanged,this,[this](auto state){guideButton->setText(state==QMediaPlayer::PlayingState?"Пауза аудиогида":"Аудиогид");});
  auto *musicRow=new QHBoxLayout;right->addLayout(musicRow);auto *prev=new QPushButton("◀");musicButton=new QPushButton("Музыка ▶");auto *next=new QPushButton("▶▶");musicTitle=new QLabel("Музыка");auto *volume=new QSlider(Qt::Horizontal);volume->setRange(0,100);volume->setValue(35);volume->setMaximumWidth(110);musicRow->addWidget(prev);musicRow->addWidget(musicButton);musicRow->addWidget(next);musicRow->addWidget(musicTitle,1);musicRow->addWidget(new QLabel("Громкость"));musicRow->addWidget(volume);
  music.setAudioOutput(&musicOutput);musicOutput.setVolume(.35f);connect(volume,&QSlider::valueChanged,this,[this](int v){musicOutput.setVolume(v/100.f);});connect(prev,&QPushButton::clicked,this,[this]{playMusic(trackIndex<0?0:trackIndex-1);});connect(next,&QPushButton::clicked,this,[this]{playMusic(trackIndex+1);});connect(musicButton,&QPushButton::clicked,this,[this]{if(music.playbackState()==QMediaPlayer::PlayingState)music.pause();else if(trackIndex<0)playMusic(0);else music.play();});connect(&music,&QMediaPlayer::playbackStateChanged,this,[this](auto state){musicButton->setText(state==QMediaPlayer::PlayingState?"Музыка II":"Музыка ▶");});connect(&music,&QMediaPlayer::mediaStatusChanged,this,[this](auto state){if(state==QMediaPlayer::EndOfMedia)playMusic(trackIndex+1);});connect(&music,&QMediaPlayer::errorOccurred,this,[this](auto,QString message){log("Музыка: "+message);});connect(&audio,&QMediaPlayer::errorOccurred,this,[this](auto,QString message){log("Аудиогид: "+message);});
  setStyleSheet("QMainWindow,QWidget{background:#071824;color:#e0fbff;} QToolBar,QTabWidget::pane{border:1px solid #285569;} QPushButton,QToolButton,QComboBox,QLineEdit{background:#153849;border:1px solid #43849d;border-radius:6px;padding:6px;color:#e0fbff;} QPushButton:hover,QToolButton:hover{background:#23576c;} QPushButton:checked{background:#00a9ce;color:#00141d;} QListWidget{background:#0a202c;border:1px solid #285569;} QListWidget::item:selected{background:#23576c;} QTabBar::tab{background:#153849;padding:9px;} QTabBar::tab:selected{background:#23576c;}");setCentralWidget(root);status=new QLabel;statusBar()->addWidget(status,1);gpuLabel=new QLabel;statusBar()->addPermanentWidget(gpuLabel);connect(&gpuTick,&QTimer::timeout,this,[this]{gpuLabel->setText(sphere->diagnostics());});gpuTick.start(1000);
  audio.setAudioOutput(&output);connect(&cameraTick,&QTimer::timeout,this,[this]{updateCamera();});cameraTick.start(30);advance.setSingleShot(true);connect(&advance,&QTimer::timeout,this,[this]{freeScene(index+1);});connect(&poll,&QTimer::timeout,this,[this]{tick();});connect(&rotate,&QTimer::timeout,this,[this]{if(!sphere->interacting()&&!sphere->locked){sphere->yaw=std::fmod(sphere->yaw+float(rotationSpeed*.03),360.f);sphere->update();}});connect(catalog,&QListWidget::itemDoubleClicked,this,[this](auto *i){openItem(i);});
  connect(&tileTick,&QTimer::timeout,this,[this]{tiles.view(sphere->yaw,sphere->pitch,sphere->fov,sphere->width(),sphere->height());});tileTick.start(100);
  connect(&net,&QNetworkAccessManager::sslErrors,this,[this](QNetworkReply *r,const QList<QSslError>& errors){for(const auto &e:errors)log("TLS "+safeUrl(r->url())+": "+e.errorString());});
  log("MiniVR Desktop запущен");QStringList formats;for(const auto &f:QImageReader::supportedImageFormats())formats<<QString::fromLatin1(f);log("Доступные форматы: "+formats.join(", "));if(!formats.contains("webp"))log("ВНИМАНИЕ: отсутствует декодер WebP (Qt Image Formats / imageformats/qwebp.dll)");loadCatalog();loadMusic();
 }
};
int main(int argc,char**argv){QSurfaceFormat format;format.setVersion(3,3);format.setProfile(QSurfaceFormat::CoreProfile);QSurfaceFormat::setDefaultFormat(format);QApplication app(argc,argv);QImageReader::setAllocationLimit(512);app.setApplicationName("MiniVR");if(app.arguments().contains("--check-image-formats")){QImage source(8,8,QImage::Format_RGB32);source.fill(Qt::red);QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);if(!source.save(&buffer,"WEBP"))return 2;buffer.close();QImage decoded=QImage::fromData(bytes,"WEBP");return decoded.size()==source.size()?0:3;}Window window;window.show();return app.exec();}
