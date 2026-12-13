#include <QtWidgets>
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
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <cmath>
#include <memory>
#include <functional>

class Sphere final:public QOpenGLWidget,protected QOpenGLFunctions_3_3_Core {
 QOpenGLShaderProgram shader;
 std::unique_ptr<QOpenGLTexture> texture;
 QImage pending; bool changed=false,ready=false;
 std::unique_ptr<QOpenGLTexture> maps[3]; QImage mapImages[3]; bool mapChanged[3]={false,false,false};
 QTimer frameTimer; QElapsedTimer clock; QVector2D shift,targetShift; float strength=0,nonlinear=0,water=0,foliage=0,waterSpeed=1,foliageSpeed=1; int depthMode=1; bool dragging=false;
 std::unique_ptr<QOpenGLTexture> makeTexture(QImage im){if(im.isNull())return {};GLint max=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max);if(im.width()>max||im.height()>max)im=im.scaled(max,max,Qt::KeepAspectRatio,Qt::SmoothTransformation);auto t=std::make_unique<QOpenGLTexture>(im.convertToFormat(QImage::Format_RGBA8888),QOpenGLTexture::DontGenerateMipMaps);t->setWrapMode(QOpenGLTexture::DirectionS,QOpenGLTexture::Repeat);t->setWrapMode(QOpenGLTexture::DirectionT,QOpenGLTexture::ClampToEdge);t->setMinMagFilters(QOpenGLTexture::Linear,QOpenGLTexture::Linear);return t;}
 void animate(){if(!dragging)targetShift*=.85f;shift+=(targetShift-shift)*.18f;if(shift.lengthSquared()<.000001f)shift={};if((water>0&&maps[1])||(foliage>0&&maps[2])||shift.lengthSquared()>0||targetShift.lengthSquared()>0)update();else{update();frameTimer.stop();}}
 GLuint vao=0; QPointF last;
public:
 float yaw=0,pitch=0,fov=75; int projection=360,stereo=0; bool locked=false;
 explicit Sphere(QWidget *p=nullptr):QOpenGLWidget(p){setMinimumSize(400,300);setMouseTracking(true);clock.start();connect(&frameTimer,&QTimer::timeout,this,[this]{animate();});}
 ~Sphere(){if(context()){makeCurrent();texture.reset();for(auto &m:maps)m.reset();if(vao)glDeleteVertexArrays(1,&vao);doneCurrent();}}
 void image(QImage im){pending=std::move(im);changed=true;update();}
 void effectMap(int i,QImage im){if(i<0||i>2)return;if(i==0&&!im.isNull()&&im.width()!=2*im.height())im={};if(im.width()>2048)im=im.scaledToWidth(2048,Qt::SmoothTransformation);mapImages[i]=std::move(im);mapChanged[i]=true;if(!mapImages[i].isNull()&&i>0)frameTimer.start(16);update();}
 void resetEffects(){for(int i=0;i<3;i++)effectMap(i,{});strength=water=foliage=0;shift=targetShift={};dragging=false;frameTimer.stop();update();}
 void effects(QJsonObject fx){auto n=[&](const char*k,double d){auto v=fx.value(k);return v.isString()?v.toString().toDouble():v.toDouble(d);};strength=fx["parallaxEnabled"].toBool()?qBound(0.,n("parallaxStrength",0),100.)/100.:0;nonlinear=fx["parallaxNonlinear"].toBool()?qBound(0.,n("parallaxNonlinearStrength",50),100.)/100.:0;water=fx["parallaxWaterMotion"].toBool()?qBound(0.,n("parallaxWaterStrength",45),100.)/100.:0;foliage=fx["parallaxMicroMotion"].toBool()?qBound(0.,n("parallaxMicroMotionStrength",60),100.)/100.:0;waterSpeed=qBound(.1,n("parallaxWaterSpeed",1),5.);foliageSpeed=qBound(.1,n("parallaxMicroMotionSpeed",1),5.);if(water>0||foliage>0)frameTimer.start(16);update();}
 void setDepthMode(int m){depthMode=m;update();}
 bool interacting()const{return dragging;}
protected:
 void initializeGL() override{
  initializeOpenGLFunctions();
  ready=shader.addShaderFromSourceCode(QOpenGLShader::Vertex,R"(#version 330 core
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID==1)?3.0:-1.0,(gl_VertexID==2)?3.0:-1.0);uv=p;gl_Position=vec4(p,0,1);})") &&
  shader.addShaderFromSourceCode(QOpenGLShader::Fragment,R"(#version 330 core
in vec2 uv;out vec4 color;
uniform sampler2D photo,depthMap,waterMap,foliageMap;
uniform float yaw,pitch,scale,aspect,strength,nonlinear,phase,waterAmount,foliageAmount,waterSpeed,foliageSpeed;
uniform vec2 shift;uniform int projection,stereo,depthMode,hasDepth,hasWater,hasFoliage;
const float PI=3.14159265359;
vec2 spherical(vec3 d){d=normalize(d);return vec2(fract(atan(d.x,d.z)/(2.0*PI)+0.5),0.5-asin(clamp(d.y,-1.0,1.0))/PI);}
float radiusAt(vec3 d){vec2 q=spherical(d);float v=texture(depthMap,q).r;v=mix(.5,v,clamp(sin(PI*q.y)*8.0,0.0,1.0));v=mix(v,pow(v,2.2),nonlinear);if(depthMode==1)v=floor(v*11.0+0.5)/11.0;return mix(26.0,1.0/(1.0/58.0+(1.0/8.0-1.0/58.0)*v),min(1.0,strength*1.55));}
void main(){
 vec3 d=normalize(vec3(uv.x*aspect*scale,uv.y*scale,1.0));float c=cos(pitch),s=sin(pitch);d=vec3(d.x,c*d.y+s*d.z,-s*d.y+c*d.z);float cy=cos(yaw),sy=sin(yaw);d=vec3(cy*d.x+sy*d.z,d.y,-sy*d.x+cy*d.z);
 vec3 origin=vec3(cy*shift.x,shift.y,-sy*shift.x)*strength;
 vec3 hit=d;
 if(hasDepth==1&&depthMode!=0&&strength>0.0&&dot(origin,origin)>0.000001){
  if(depthMode==1){float t=radiusAt(d);for(int i=0;i<4;i++)t=radiusAt(origin+d*t);hit=normalize(origin+d*t);}
  else{float lo=0.0,hi=60.0;float prev=0.0;for(int i=1;i<=48;i++){float t=60.0*float(i)/48.0;vec3 p=origin+d*t;if(length(p)>=radiusAt(p)){lo=prev;hi=t;break;}prev=t;}for(int i=0;i<6;i++){float mid=(lo+hi)*0.5;vec3 p=origin+d*mid;if(length(p)>=radiusAt(p))hi=mid;else lo=mid;}hit=normalize(origin+d*hi);}
 }
 vec2 q=spherical(hit);vec2 maskUv=q;
 if(projection==180){float lon=atan(hit.x,hit.z);if(abs(lon)>PI*.5){color=vec4(0,0,0,1);return;}q.x=lon/PI+.5;}
 if(hasWater==1){float m=smoothstep(.02,.28,texture(waterMap,q).a);float t=phase*waterSpeed;float w=sin(q.y*75.0+t*1.8+sin(q.x*6.0*PI+t)*.7);float r=sin(q.x*52.0*PI+t*2.1)*cos(q.y*145.0-t*1.4);q+=vec2(w*.0025+r*.0008,r*.0013)*m*waterAmount;}
 if(hasFoliage==1){float m=smoothstep(.025,.32,texture(foliageMap,maskUv).a);float t=phase*foliageSpeed;q+=vec2(sin(t*1.3+q.y*34.0+sin(q.x*12.0*PI))*.006+sin(t*.8+q.x*16.0*PI)*.002,cos(t*.8+q.x*16.0*PI)*.003)*m*foliageAmount;}
 q.x=projection==360?fract(q.x):clamp(q.x,0.0,1.0);q.y=clamp(q.y,0.0,1.0);
 if(stereo==1)q.x*=0.5;if(stereo==2)q.y*=0.5;color=texture(photo,q);
})") && shader.link();
  glGenVertexArrays(1,&vao);
 }
 void paintGL() override{
  glClearColor(.025f,.04f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);
  if(!ready)return;
  if(changed){texture=makeTexture(pending);pending={};changed=false;}
  for(int i=0;i<3;i++)if(mapChanged[i]){maps[i]=makeTexture(mapImages[i]);mapImages[i]={};mapChanged[i]=false;}
  if(!texture)return;
  shader.bind();texture->bind(0);shader.setUniformValue("photo",0);shader.setUniformValue("yaw",yaw*.0174532925f);shader.setUniformValue("pitch",pitch*.0174532925f);shader.setUniformValue("scale",std::tan(fov*.00872664625f));shader.setUniformValue("aspect",float(width())/qMax(1,height()));shader.setUniformValue("projection",projection);shader.setUniformValue("stereo",stereo);
  shader.setUniformValue("depthMode",depthMode);shader.setUniformValue("strength",strength);shader.setUniformValue("nonlinear",nonlinear);shader.setUniformValue("shift",shift);
  shader.setUniformValue("phase",float(clock.elapsed())/1000.f);shader.setUniformValue("waterAmount",water);shader.setUniformValue("foliageAmount",foliage);shader.setUniformValue("waterSpeed",waterSpeed);shader.setUniformValue("foliageSpeed",foliageSpeed);
  const char* names[]={"depthMap","waterMap","foliageMap"};const char* flags[]={"hasDepth","hasWater","hasFoliage"};
  for(int i=0;i<3;i++){shader.setUniformValue(names[i],i+1);bool enabled=maps[i]&&projection==360&&stereo==0&&(i==0?strength>0:i==1?water>0:foliage>0);shader.setUniformValue(flags[i],int(enabled));if(maps[i])maps[i]->bind(i+1);}
  glBindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);glBindVertexArray(0);for(int i=0;i<3;i++)if(maps[i])maps[i]->release(i+1);texture->release(0);shader.release();
 }
 void mousePressEvent(QMouseEvent*e)override{last=e->position();dragging=!locked&&e->button()==Qt::LeftButton;}
 void mouseMoveEvent(QMouseEvent*e)override{if(locked||!(e->buttons()&Qt::LeftButton))return;auto d=e->position()-last;last=e->position();yaw=std::fmod(yaw-float(d.x())*.18f,360.f);pitch=qBound(-85.f,pitch+float(d.y())*.18f,85.f);if(depthMode&&strength>0){targetShift=QVector2D(qBound(-1.2f,float(d.x())*.09f,1.2f),qBound(-.8f,float(d.y())*.07f,.8f));frameTimer.start(16);}update();}
 void mouseReleaseEvent(QMouseEvent*)override{dragging=false;targetShift={};if(strength>0)frameTimer.start(16);}
 void wheelEvent(QWheelEvent*e)override{if(!locked){fov=qBound(30.f,fov-e->angleDelta().y()/120.f*5,95.f);update();}}
};

class Window final:public QMainWindow{
 QNetworkAccessManager net;
 QUrl base{"https://vr.specdpo.ru"};
 Sphere *sphere; QListWidget *catalog; QComboBox *groups,*tours; QLabel *status;
 QWidget *teacher; QTimer poll,advance,rotate; QMediaPlayer audio; QAudioOutput output;
 QJsonArray scenes; QJsonObject lesson; QString csrf,role,mode="viewer",currentKey; int generation=0,index=0,group=0; bool polling=false,commanding=false;
 QJsonArray tourCatalog; bool authenticating=false; double rotationSpeed=1;
 static int number(QJsonValue v){return v.isString()?v.toString().toInt():v.toInt();}
 static double real(QJsonValue v,double def=0){return v.isString()?v.toString().toDouble():v.toDouble(def);}
 QUrl url(QString path){return base.resolved(QUrl(path));}
 void request(QString path,std::function<void(QJsonObject)> done,QJsonObject body={},bool post=false){
  QNetworkRequest req(url(path));req.setTransferTimeout(30000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
  req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");if(!csrf.isEmpty())req.setRawHeader("X-CSRF-Token",csrf.toUtf8());
  auto *r=post?net.post(req,QJsonDocument(body).toJson(QJsonDocument::Compact)):net.get(req);
  connect(r,&QNetworkReply::finished,this,[this,r,done]{auto doc=QJsonDocument::fromJson(r->readAll());auto obj=doc.object();bool ok=r->error()==QNetworkReply::NoError&&doc.isObject();if(!ok){status->setText(obj.value("error").toString(r->errorString()));obj={};}r->deleteLater();done(obj);});
 }
 void loadCatalog(){
  request("/api/mobile.php?action=catalog",[this](QJsonObject o){
   if(o.isEmpty())return;catalog->clear();tours->clear();tourCatalog=o.value("tours").toArray();
   for(auto type:{"panoramas","tours"})for(auto v:o.value(type).toArray()){auto p=v.toObject();bool tour=QString(type)=="tours";auto *item=new QListWidgetItem((tour?QString("Экскурсия: "):QString())+p["title"].toString(),catalog);item->setData(Qt::UserRole,number(p["id"]));item->setData(Qt::UserRole+1,tour);if(tour)tours->addItem(p["title"].toString(),number(p["id"]));}
   status->setText("Каталог загружен");
  });
 }
 void showScene(QJsonObject p,QString key){
  if(key==currentKey)return;currentKey=key;int g=++generation;
  sphere->image(QImage());sphere->resetEffects();audio.stop();
  sphere->yaw=real(p["start_yaw"]);sphere->pitch=real(p["start_pitch"]);sphere->fov=qBound(30.,real(p["start_fov"],75),95.);
  sphere->projection=p["projection"].toString()=="180"?180:360;auto st=p["stereo"].toString();sphere->stereo=st=="sbs"?1:st=="tb"?2:0;
  auto u=url(p["image"].toString());if(u.scheme()!="https"||u.host()!=base.host()){status->setText("Недопустимый адрес изображения");return;}
  QNetworkRequest req(u);req.setTransferTimeout(120000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
  auto *r=net.get(req);connect(r,&QNetworkReply::finished,this,[this,r,g,p]{auto bytes=r->readAll();bool ok=r->error()==QNetworkReply::NoError;r->deleteLater();if(g!=generation)return;QImage im;if(ok)im.loadFromData(bytes);sphere->image(im);status->setText(im.isNull()?"Ошибка загрузки панорамы":p["title"].toString());});
  auto a=url(p["scene_audio"].toString());if(!p["scene_audio"].toString().isEmpty()&&a.scheme()=="https"&&a.host()==base.host()&&(mode=="viewer"||lesson["audio"].toBool(true))){audio.setSource(a);audio.play();}
  auto fx=p["effects"].toObject();sphere->effects(fx);
  if(sphere->projection==360&&sphere->stereo==0){
   const char* keys[]={"parallaxDepth","parallaxWaterMask","parallaxFoliageMask"};
   for(int i=0;i<3;i++){auto path=fx[keys[i]].toString();if(path.isEmpty())continue;auto asset=url(path);if(asset.scheme()!="https"||asset.host()!=base.host()||asset.port(443)!=base.port(443))continue;
    QNetworkRequest mr(asset);mr.setTransferTimeout(30000);mr.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply=net.get(mr);connect(reply,&QNetworkReply::finished,this,[this,reply,g,i]{auto bytes=reply->readAll();bool ok=reply->error()==QNetworkReply::NoError;reply->deleteLater();if(g!=generation)return;QImage im;if(ok&&bytes.size()<33554432)im.loadFromData(bytes);sphere->effectMap(i,im);});
   }
  }
  rotate.stop();rotationSpeed=qBound(0.,real(fx["rotationSpeed"],1),10.);if(mode=="viewer"&&fx["rotation"].toBool()&&rotationSpeed>0)rotate.start(30);
 }
 void freeScene(int i){if(i<0||i>=scenes.size())return;index=i;auto p=scenes.at(i).toObject();showScene(p,QString("free:%1:%2").arg(generation).arg(i));advance.stop();int sec=number(p["duration_seconds"]);if(sec>0&&i+1<scenes.size())advance.start(sec*1000);}
 void openItem(QListWidgetItem *it){
  if(mode!="viewer"||!it)return;int id=it->data(Qt::UserRole).toInt();bool t=it->data(Qt::UserRole+1).toBool();int g=++generation;advance.stop();
  request(QString("/api/mobile.php?action=%1&id=%2").arg(t?"tour":"panorama").arg(id),[this,g,t](QJsonObject o){if(g!=generation||o.isEmpty())return;if(t){scenes=o["scenes"].toArray();int start=number(o["tour"].toObject()["start_scene_id"]);int i=0;for(int j=0;j<scenes.size();j++)if(number(scenes.at(j).toObject()["id"])==start)i=j;freeScene(i);}else{scenes={};showScene(o["panorama"].toObject(),QString("p:%1").arg(g));}});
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
  catalog->setVisible(m=="viewer");if(m=="viewer"){loadCatalog();return;}
  bool ok=false;QString login=QInputDialog::getText(this,"MiniVR","Логин",QLineEdit::Normal,{},&ok);if(!ok){selectMode("viewer");return;}
  QString password=QInputDialog::getText(this,"MiniVR","Пароль",QLineEdit::Password,{},&ok);if(!ok){selectMode("viewer");return;}
  authenticating=true;request("/api/desktop-session.php?action=login",[this,m](QJsonObject o){authenticating=false;if(o.isEmpty()){selectMode("viewer");return;}role=o["role"].toString();csrf=o["csrf"].toString();groups->addItem("Выберите группу",0);for(auto v:o["groups"].toArray()){auto g=v.toObject();groups->addItem(g["name"].toString(),number(g["id"]));}teacher->setVisible(role=="teacher");status->setText(o["name"].toString());poll.start(750);},{{"username",login},{"password",password},{"role",m}},true);
 }
public:
 Window(){
  setWindowTitle("MiniVR Desktop");resize(1400,850);auto *bar=addToolBar("MiniVR");bar->setMovable(false);
  auto action=[this,bar](QString title,auto fn){auto *a=bar->addAction(title);connect(a,&QAction::triggered,this,fn);};
  action("Просмотр",[this]{selectMode("viewer");});action("Преподаватель",[this]{selectMode("teacher");});action("Ученик",[this]{selectMode("student");});
  action("Выйти",[this]{if(role.isEmpty()){selectMode("viewer");return;}request("/api/desktop-session.php?action=logout",[this](QJsonObject o){if(o["ok"].toBool()){role.clear();csrf.clear();selectMode("viewer");}}, {},true);});
  auto *depthMenu=new QComboBox;depthMenu->addItems({"3D выключено","Параллакс 12 уровней","Ray Marching"});depthMenu->setCurrentIndex(1);bar->addWidget(depthMenu);connect(depthMenu,&QComboBox::currentIndexChanged,this,[this](int i){sphere->setDepthMode(i);});
  action("Полный экран",[this]{isFullScreen()?showNormal():showFullScreen();});
  action("Назад",[this]{if(mode=="viewer")freeScene(index-1);else cmd("scene",{{"index",number(lesson["index"])-1}});});
  action("Далее",[this]{if(mode=="viewer")freeScene(index+1);else cmd("scene",{{"index",number(lesson["index"])+1}});});
  groups=new QComboBox;bar->addWidget(groups);connect(groups,&QComboBox::currentIndexChanged,this,[this]{group=groups->currentData().toInt();lesson={};currentKey.clear();++generation;audio.stop();sphere->image({});sphere->resetEffects();tick();});
  auto *root=new QWidget;auto *layout=new QHBoxLayout(root);catalog=new QListWidget;catalog->setMinimumWidth(260);layout->addWidget(catalog);auto *right=new QVBoxLayout;layout->addLayout(right,1);teacher=new QWidget;auto *controls=new QHBoxLayout(teacher);tours=new QComboBox;controls->addWidget(tours,1);
  auto button=[this,controls](QString title,auto fn){auto *b=new QPushButton(title);controls->addWidget(b);connect(b,&QPushButton::clicked,this,fn);};
  button("Назначить",[this]{cmd("assign",{{"tour",tours->currentData().toInt()}});});button("Старт",[this]{cmd("start");});button("Пауза",[this]{cmd("pause");});button("Стоп",[this]{cmd("stop");});
  button("Передать взгляд",[this]{auto list=lesson["scenes"].toArray();int i=number(lesson["index"]);if(i>=0&&i<list.size())cmd("view",{{"scene",number(list.at(i).toObject()["id"])},{"yaw",sphere->yaw},{"pitch",sphere->pitch},{"fov",sphere->fov}});});
  button("Свободный взгляд",[this]{cmd("release");});teacher->hide();right->addWidget(teacher);
  sphere=new Sphere;right->addWidget(sphere,1);setCentralWidget(root);status=new QLabel;statusBar()->addWidget(status,1);
  audio.setAudioOutput(&output);advance.setSingleShot(true);connect(&advance,&QTimer::timeout,this,[this]{freeScene(index+1);});connect(&poll,&QTimer::timeout,this,[this]{tick();});connect(&rotate,&QTimer::timeout,this,[this]{if(!sphere->interacting()&&!sphere->locked){sphere->yaw=std::fmod(sphere->yaw+float(rotationSpeed*.03),360.f);sphere->update();}});connect(catalog,&QListWidget::itemDoubleClicked,this,[this](auto *i){openItem(i);});
  loadCatalog();
 }
};
int main(int argc,char**argv){QSurfaceFormat format;format.setVersion(3,3);format.setProfile(QSurfaceFormat::CoreProfile);QSurfaceFormat::setDefaultFormat(format);QApplication app(argc,argv);QImageReader::setAllocationLimit(512);app.setApplicationName("MiniVR");Window window;window.show();return app.exec();}
