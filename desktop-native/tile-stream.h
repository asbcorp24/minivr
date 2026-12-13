#pragma once
#include <QtCore>
#include <QtGui>
#include <QtNetwork>
#include <cmath>
#include <functional>
#include <algorithm>
#include <array>
#include <QtConcurrent>
#include <QFutureWatcher>

// Sparse high-resolution tile atlas: fixed memory, no 16K full-size allocation.
class TileStream : public QObject {
public:
 struct Level {int id=0,w=0,h=0,cols=0,rows=0;};
 struct Slot {int x=-1,y=-1; quint64 used=0;};
 static constexpr int Tile=512, Side=8, Slots=64;
 QImage lookup;
 struct Patch {int slot=-1,x=-1,y=-1; QImage image;};
 Level level;
 QImage fallback;
 std::function<void(Level)> levelChanged;
 std::function<void(Patch)> patchReady;
 std::function<void(QImage)> baseReady;
 std::function<void()> failed;
 std::function<void(QString)> diagnostic;
 std::function<void(const char*,double)> performance;
 explicit TileStream(QNetworkAccessManager &manager,QObject *parent=nullptr):QObject(parent),net(manager){decodePool.setMaxThreadCount(3);}
 ~TileStream(){decodePool.clear();decodePool.waitForDone();}
 void reset(){
  ++generation;auto old=replies;replies.clear();for(auto *r:old)r->abort();pending.clear();bad.clear();levels.clear();cacheSlots.fill(Slot{});level={};lookup={};fallback={};baseRemaining=0;clock=0;active=false;
 }
 void open(QUrl manifest){
  reset();source=manifest;const int g=generation;
  get(manifest,[this,g](QByteArray bytes){
   if(g!=generation)return;
   auto m=QJsonDocument::fromJson(bytes).object();
   if(m["version"].toInt()!=1||m["tileSize"].toInt()!=Tile||m["projection"].toString()!="360"){if(failed)failed();return;}
   int lastWidth=0;for(auto v:m["levels"].toArray()){
    auto o=v.toObject();Level l{o["level"].toInt(-1),o["width"].toInt(),o["height"].toInt(),o["cols"].toInt(),o["rows"].toInt()};
    if(l.id<0||l.id>16||l.w<1||l.w>32768||l.h<1||l.h>16384||l.cols!=(l.w+Tile-1)/Tile||l.rows!=(l.h+Tile-1)/Tile||l.w<=lastWidth){if(failed)failed();return;}lastWidth=l.w;levels.push_back(l);
   }
   if(levels.empty()||levels.front().w>1024||levels.front().h>1024){if(failed)failed();return;}
   auto b=levels.front();fallback=QImage(b.w,b.h,QImage::Format_RGB32);fallback.fill(Qt::black);baseRemaining=b.cols*b.rows;
   for(int y=0;y<b.rows;y++)for(int x=0;x<b.cols;x++)get(tileUrl(b,x,y),[this,g,b,x,y](QByteArray data){
    if(g!=generation)return;decode(std::move(data),[this,g,b,x,y](QImage im){
    if(g!=generation)return;
    if(im.size()!=QSize(qMin(Tile,b.w-x*Tile),qMin(Tile,b.h-y*Tile))){reset();if(failed)failed();return;}
    QPainter p(&fallback);p.drawImage(x*Tile,y*Tile,im);p.end();
    if(--baseRemaining==0){active=true;if(baseReady)baseReady(fallback);}
    });
   });
  });
 }
 void view(float yaw,float pitch,float fov,int width,int height){
  if(!active||width<1||height<1)return;
  double hf=2*std::atan(std::tan(fov*3.141592653589793/360.)*width/height)*180./3.141592653589793;
  int needed=int(width*360./qMax(10.,hf));
  Level next=levels.back();for(auto l:levels)if(l.w>=needed){next=l;break;}
  if(next.id!=level.id||lookup.isNull()){
   ++levelEpoch;level=next;cacheSlots.fill({});pending.clear();bad.clear();
   lookup=QImage(level.cols,level.rows,QImage::Format_RGBA8888);lookup.fill(Qt::transparent);
   if(levelChanged)levelChanged(level);
  }
  double u=std::fmod(yaw/360.+.5,1.);if(u<0)u+=1.;double v=.5-pitch/180.;
  int cx=int(u*level.w/Tile),cy=qBound(0,int(v*level.h/Tile),level.rows-1);
  int rx=qMin(level.cols/2,int(std::ceil(hf/720.*level.w/Tile))+1);
  int ry=qMin(level.rows-1,int(std::ceil(fov/360.*level.h/Tile))+1);
  QVector<QPair<int,QPoint>> candidates;
  for(int dy=-ry;dy<=ry;dy++)for(int dx=-rx;dx<=rx;dx++){
   int y=cy+dy;if(y<0||y>=level.rows)continue;int x=(cx+dx+level.cols)%level.cols;
   candidates.append({dx*dx+dy*dy,QPoint(x,y)});
  }
  std::sort(candidates.begin(),candidates.end(),[](auto a,auto b){return a.first<b.first;});
  QSet<int> wanted;for(auto c:candidates){int k=c.second.y()*level.cols+c.second.x();if(wanted.size()>=Slots)break;wanted.insert(k);}
  ++clock;for(auto &s:cacheSlots)if(s.x>=0&&wanted.contains(s.y*level.cols+s.x))s.used=clock;
  for(auto c:candidates){if(pending.size()>=6||replies.size()>=6)break;int x=c.second.x(),y=c.second.y(),k=y*level.cols+x;if(!wanted.contains(k)||pending.contains(k)||bad.contains(k)||lookup.pixelColor(x,y).alpha())continue;
   pending.insert(k);int g=generation;auto l=level;auto epoch=levelEpoch;
   get(tileUrl(l,x,y),[this,g,l,x,y,k,epoch](QByteArray bytes){
    if(g!=generation||l.id!=level.id||epoch!=levelEpoch)return;
    decode(std::move(bytes),[this,g,l,x,y,k,epoch](QImage im){
    if(g!=generation||l.id!=level.id||epoch!=levelEpoch)return;pending.remove(k);
    if(im.size()!=QSize(qMin(Tile,l.w-x*Tile),qMin(Tile,l.h-y*Tile))){bad.insert(k);return;}
    int n=0;for(int i=0;i<Slots;i++)if(cacheSlots[i].x<0||cacheSlots[i].used<cacheSlots[n].used){n=i;if(cacheSlots[i].x<0)break;}
    auto &s=cacheSlots[n];if(s.x>=0)lookup.setPixelColor(s.x,s.y,Qt::transparent);
    
    s={x,y,clock};lookup.setPixelColor(x,y,QColor(n%Side,n/Side,0,255));
    if(patchReady)patchReady(Patch{n,x,y,std::move(im)});
    });
   });
  }
 }
private:
 struct Decoded{QImage image;double ms=0;};
 quint64 levelEpoch=0;
 QThreadPool decodePool;
 void decode(QByteArray bytes,std::function<void(QImage)> done){
  auto *w=new QFutureWatcher<Decoded>(this);connect(w,&QFutureWatcher<Decoded>::finished,this,[this,w,done]{auto d=w->result();w->deleteLater();if(performance)performance("tile_decode_worker",d.ms);done(std::move(d.image));});
  w->setFuture(QtConcurrent::run(&decodePool,[bytes=std::move(bytes)]{QElapsedTimer t;t.start();QImage im;im.loadFromData(bytes);if(!im.isNull())im=im.convertToFormat(QImage::Format_RGBA8888);return Decoded{im,t.nsecsElapsed()/1e6};}));
 }
 QNetworkAccessManager &net;QUrl source;int generation=0,baseRemaining=0;bool active=false;quint64 clock=0;
 QVector<Level> levels;std::array<Slot,Slots> cacheSlots;QSet<QNetworkReply*> replies;QSet<int> pending,bad;
 QUrl tileUrl(Level l,int x,int y){auto u=source;auto p=u.path();p=p.left(p.lastIndexOf('/')+1)+QString("%1/%2_%3.jpg").arg(l.id).arg(x).arg(y);u.setPath(p);return u;}
 void get(QUrl u,std::function<void(QByteArray)> done){
  QNetworkRequest req(u);req.setTransferTimeout(30000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
  auto *r=net.get(req);replies.insert(r);connect(r,&QNetworkReply::finished,this,[this,r,done]{replies.remove(r);QByteArray b;if(r->error()==QNetworkReply::NoError&&r->bytesAvailable()<16777216)b=r->readAll();if(diagnostic){auto u=r->url();u.setQuery(QString());u.setUserInfo(QString());u.setFragment(QString());diagnostic(QString("[%5] Tile HTTP %1 | %2 | %3 bytes | %4").arg(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()).arg(u.toString()).arg(b.size()).arg(r->error()==QNetworkReply::NoError?QString("OK"):r->errorString()).arg(r->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool()?"КЕШ":"САЙТ"));}r->deleteLater();done(b);});
 }
};
