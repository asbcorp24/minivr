#pragma once
#include <QtCore>
#include <QtGui>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// CPU preparation for native layered panorama renderer. Coordinates are
// top-down equirectangular, longitude wraps and latitude clamps.
namespace LayerDepth {
struct Band {float lo,hi,fade;bool hardLo,hardHi;};
struct Vertex {float u,v,d,edge;};
struct Topology {QVector<Vertex> vertices;QVector<quint32> indices;};
struct Layer {QImage image;QImage fillMask;QVector<float> vertices;};
struct Prepared {QVector<Layer> layers;QVector<quint32> indices;QImage backdrop;bool cacheHit=false;};
inline float number(QJsonObject o,const char*k,float fallback){auto v=o.value(k);bool ok=false;float n=v.isString()?v.toString().toFloat(&ok):float(v.toDouble(fallback));return v.isString()&&!ok?fallback:n;}
inline float remap(float d,float n){return d*(1-n)+std::pow(d,2.2f)*n;}
inline float sample(const QImage &im,float u,float v){
 const int w=im.width(),h=im.height();float x=(u-std::floor(u))*w-.5f,y=qBound(0.f,v*h-.5f,float(h-1));
 int a=int(std::floor(x)),b=int(std::floor(y));float fx=x-a,fy=y-b;
 auto read=[&](int ix,int iy){return im.constScanLine(qBound(0,iy,h-1))[(ix%w+w)%w]/255.f;};
 return (read(a,b)*(1-fx)+read(a+1,b)*fx)*(1-fy)+(read(a,b+1)*(1-fx)+read(a+1,b+1)*fx)*fy;
}
inline QVector<Band> bands(const QImage &depth,QJsonObject fx,int count,float nonlinear){
 std::array<int,256> hist{};for(int y=0;y<depth.height();++y)for(int x=0;x<depth.width();++x)++hist[depth.constScanLine(y)[x]];
 bool sky=fx["parallaxSkySeparate"].toBool();QVector<int> thresholds;auto a=fx["parallaxThresholds"].toArray();
 bool valid=a.size()==count-1;int prev=0;for(auto v:a){int n=v.toInt();if(!v.isDouble()||n!=v.toDouble()||n<=prev||n>254)valid=false;thresholds.append(n);prev=n;}
 if(!valid){thresholds.clear();int start=sky?1:0,groups=count-start,total=0,cumulative=0,j=start;if(sky)thresholds.append(1);
 for(int i=start;i<256;++i)total+=hist[i];
 for(int k=1;k<groups;++k){double target=double(total)*k/groups;while(j<255&&cumulative+hist[j]<target)cumulative+=hist[j++];int candidate=total?j+1:int(std::round(start+(255-start)*double(k)/groups));thresholds.append(qMax((thresholds.isEmpty()?0:thresholds.last())+1,qMin(254-(groups-1-k),candidate)));}}
 QVector<float> edges{0};for(int v:thresholds)edges.append(remap((v-.5f)/255,nonlinear));edges.append(1);
 QVector<Band> result;for(int i=0;i<count;++i){float lo=edges[i],hi=edges[i+1],width=hi-lo;float fade=.5f*std::min({width,i?lo-edges[i-1]:width,i<count-1?edges[i+2]-hi:width});result.append({lo,hi,qMax(1e-7f,fade),sky&&i==1,sky&&i==0});}return result;
}
inline float weight(float d,Band b){if((b.hardLo&&d<b.lo)||(b.hardHi&&d>=b.hi))return 0;if(d<b.lo)return qMax(0.f,1-(b.lo-d)/b.fade);if(d>b.hi)return qMax(0.f,1-(d-b.hi)/b.fade);return 1;}
template<class F> inline void neighbors(int i,int w,int h,F f){int x=i%w,y=i/w;f(y*w+(x+w-1)%w);f(y*w+(x+1)%w);if(y)f(i-w);if(y+1<h)f(i+w);}
inline Topology topology(const QImage&depth){
 constexpr int nx=256,ny=128,cols=2*nx+1;Topology t;QVector<int> ids(cols*(2*ny+1),-1);
 auto read=[&](int x,int y){return sample(depth,float(x)/(2*nx),float(y)/(2*ny));};
 auto vertex=[&](int x,int y){int key=y*cols+x;if(ids[key]>=0)return quint32(ids[key]);float u=float(x)/(2*nx),v=float(y)/(2*ny),d=read(x,y);float edge=std::max({std::abs(d-sample(depth,u-1.f/(2*nx),v)),std::abs(d-sample(depth,u+1.f/(2*nx),v)),std::abs(d-sample(depth,u,v-1.f/(2*ny))),std::abs(d-sample(depth,u,v+1.f/(2*ny)))});ids[key]=int(t.vertices.size());t.vertices.append({u,v,d,edge});return quint32(ids[key]);};
 for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){int a=2*x,b=2*y;QPoint p[4]={{a,b},{a,b+2},{a+2,b+2},{a+2,b}};QVector<quint32> ring;bool refined=false;float mid=read(a+1,b+1),mn=mid,mx=mid;
 for(int k=0;k<4;++k){auto q=p[(k+1)%4],z=p[k],m=(z+q)/2;float da=read(z.x(),z.y()),db=read(q.x(),q.y()),dm=read(m.x(),m.y());mn=qMin(mn,da);mx=qMax(mx,da);ring.append(vertex(z.x(),z.y()));if(std::max({da,db,dm})-std::min({da,db,dm})>.045f){ring.append(vertex(m.x(),m.y()));refined=true;}}
 if(refined||mx-mn>.045f){auto center=vertex(a+1,b+1);for(int k=0;k<ring.size();++k)t.indices<<ring[k]<<ring[(k+1)%ring.size()]<<center;}else t.indices<<ring[0]<<ring[1]<<ring[3]<<ring[1]<<ring[2]<<ring[3];
 }return t;
}
inline Prepared prepare(QImage photo,QImage depth,QJsonObject fx){
 Prepared out;if(photo.isNull()||depth.isNull())return out;
 int w=qMin(2048,photo.width());w-=w%2;if(w<2)return out;int h=w/2,n=w*h;
 photo=photo.scaled(w,h,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
 depth=depth.convertToFormat(QImage::Format_Grayscale8);if(depth.width()>2048)depth=depth.scaledToWidth(2048,Qt::SmoothTransformation);
 float nonlinear=fx["parallaxNonlinear"].toBool()?qBound(0.f,number(fx,"parallaxNonlinearStrength",50),100.f)/100:0;
 float strength=qBound(0.f,number(fx,"parallaxStrength",0),100.f)/100;
 int count=qBound(2,int(number(fx,"parallaxGroups",12)),12);auto bounds=bands(depth,fx,count,nonlinear);
 bool fill=fx["parallaxOcclusionFill"]!=QJsonValue(false);
 auto mesh=topology(depth);out.indices=mesh.indices;QVector<float> values(n);QVector<quint8> owners(n);
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){int i=y*w+x;float d=values[i]=remap(sample(depth,(x+.5f)/w,(y+.5f)/h),nonlinear);int b=0;while(b<count-1&&d>=bounds[b].hi)++b;owners[i]=quint8(b);}
 auto pixel=[&](int i){return photo.constScanLine(i/w)+4*(i%w);};
 QVector<int> donor(n,-1),queue;queue.reserve(n);
 out.backdrop=photo.copy();
 if(fill){for(int i=0;i<n;++i){int best=-1;neighbors(i,w,h,[&](int j){if(owners[j]<owners[i]&&(best<0||owners[j]>owners[best]))best=j;});if(best>=0){donor[i]=best;queue.append(i);}}
 for(qsizetype k=0;k<queue.size();++k){int i=queue[k],src=donor[i];neighbors(i,w,h,[&](int j){if(donor[j]<0&&owners[j]>=owners[i]&&owners[j]>owners[src]){donor[j]=src;queue.append(j);}});}
 for(int i:queue){auto dst=out.backdrop.scanLine(i/w)+4*(i%w);auto src=pixel(donor[i]);std::copy_n(src,3,dst);}}
 float occ=fx["parallaxDynamicOcclusion"].toBool()?qBound(0.f,number(fx,"parallaxOcclusionStrength",50),100.f)/100:0;
 for(int band=0;band<count;++band){Layer layer;layer.image=photo.copy();layer.fillMask=QImage(w,h,QImage::Format_Grayscale8);layer.fillMask.fill(0);donor.fill(-1);queue.clear();QVector<int> dist(n,-1);int radius=qMax(4,int(std::round(w/128.f)));
 if(fill&&band<count-1){for(int i=0;i<n;++i)if(owners[i]==band){bool edge=false;neighbors(i,w,h,[&](int j){edge|=owners[j]>band;});if(edge){dist[i]=0;donor[i]=i;queue.append(i);}}
 for(qsizetype k=0;k<queue.size();++k){int i=queue[k],d=dist[i]+1;if(d>radius)continue;neighbors(i,w,h,[&](int j){if(owners[j]>band&&dist[j]<0){dist[j]=d;donor[j]=donor[i];queue.append(j);}});}}
 auto b=bounds[band];float fg=float(band)/(count-1);
 for(int y=0;y<h;++y){auto row=layer.image.scanLine(y);for(int x=0;x<w;++x){int i=y*w+x;auto p=row+4*x;float a=weight(values[i],b);if(fill&&owners[i]>band){a=0;if(dist[i]>0){a=qMin(1.f,(radius-dist[i]+1)/qMax(1.f,radius*.2f));auto src=pixel(donor[i]);std::copy_n(src,3,p);layer.fillMask.scanLine(y)[x]=255;}}p[3]=uchar(qBound(0,int(std::round(255*std::pow(a,1+occ*fg*2.2f))),255));}}
 layer.vertices.reserve(mesh.vertices.size()*5);for(auto v:mesh.vertices){float d=qBound(b.lo,remap(v.d,nonlinear),b.hi),protect=qBound(0.f,(v.edge-.035f)/.18f,1.f)*.75f;d=d*(1-protect)+(b.lo+b.hi)*.5f*protect;float mapped=1/(1/58.f+(1/8.f-1/58.f)*d),r=26+(mapped-26)*qMin(1.f,strength*1.55f);r=qMax(r*.85f,r-occ*fg*1.8f);float lon=(v.u-.5f)*6.28318530718f,lat=(.5f-v.v)*3.14159265359f;layer.vertices<<r*std::sin(lon)*std::cos(lat)<<r*std::sin(lat)<<r*std::cos(lon)*std::cos(lat)<<v.u<<v.v;}
 out.layers.append(std::move(layer));}
 return out;
}
// Versioned, content-addressed prepared cache. Local inputs and settings determine
// the key; corrupt/obsolete cache files are discarded and recomputed.
inline Prepared cached(QImage photo,QImage depth,QJsonObject fx,QString root){
 if(photo.isNull()||depth.isNull())return {};
 int w=qMin(2048,photo.width());w-=w%2;if(w<2)return {};
 photo=photo.scaled(w,w/2,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
 depth=depth.convertToFormat(QImage::Format_Grayscale8);
 QCryptographicHash hash(QCryptographicHash::Sha256);
 hash.addData(QByteArray("native-layer-v2"));hash.addData(QJsonDocument(fx).toJson(QJsonDocument::Compact));
 for(const QImage &im:{photo,depth}){hash.addData(QByteArray::number(im.width())+"x"+QByteArray::number(im.height())+":");for(int y=0;y<im.height();++y)hash.addData(QByteArrayView(reinterpret_cast<const char*>(im.constScanLine(y)),im.width()*(im.depth()/8)));}
 if(root.isEmpty()||!QDir().mkpath(root))return prepare(photo,depth,fx);
 auto file=root+"/"+QString::fromLatin1(hash.result().toHex())+".layers";
 QFile f(file);
 if(f.open(QIODevice::ReadOnly)&&f.size()>0&&f.size()<256LL*1024*1024){
  QDataStream in(&f);in.setVersion(QDataStream::Qt_6_0);in.setFloatingPointPrecision(QDataStream::SinglePrecision);
  quint32 magic=0,count=0,vertices=0,indices=0;in>>magic>>count>>vertices>>indices;
  if(magic==0x4d564c32&&count>=2&&count<=12&&vertices>0&&vertices<=132000&&indices>0&&indices<=800000&&indices%3==0){
   Prepared p;p.indices.resize(indices);bool ok=true;for(auto &i:p.indices){in>>i;if(i>=vertices)ok=false;}
   auto readImage=[&](QImage::Format format){QImage im(w,w/2,format);int bytes=w*(im.depth()/8);for(int y=0;y<im.height();++y)if(in.readRawData(reinterpret_cast<char*>(im.scanLine(y)),bytes)!=bytes){ok=false;break;}return im;};
   p.backdrop=readImage(QImage::Format_RGBA8888);
   for(quint32 b=0;b<count&&ok;++b){Layer l;l.image=readImage(QImage::Format_RGBA8888);l.fillMask=readImage(QImage::Format_Grayscale8);l.vertices.resize(vertices*5);for(float &v:l.vertices){in>>v;if(!std::isfinite(v)||std::abs(v)>1000)ok=false;}p.layers.append(std::move(l));}
   if(ok&&in.status()==QDataStream::Ok&&f.atEnd()){p.cacheHit=true;return p;}
  }
 }
 f.close();QFile::remove(file);
 Prepared p=prepare(photo,depth,fx);if(p.layers.isEmpty())return p;
 QSaveFile out(file);if(out.open(QIODevice::WriteOnly)){
  QDataStream s(&out);s.setVersion(QDataStream::Qt_6_0);s.setFloatingPointPrecision(QDataStream::SinglePrecision);
  s<<quint32(0x4d564c32)<<quint32(p.layers.size())<<quint32(p.layers.first().vertices.size()/5)<<quint32(p.indices.size());for(auto i:p.indices)s<<i;
  auto writeImage=[&](const QImage &im){int bytes=im.width()*(im.depth()/8);for(int y=0;y<im.height();++y)s.writeRawData(reinterpret_cast<const char*>(im.constScanLine(y)),bytes);};
  writeImage(p.backdrop);for(const auto &l:p.layers){writeImage(l.image);writeImage(l.fillMask);for(float v:l.vertices)s<<v;}
  if(s.status()==QDataStream::Ok)out.commit();else out.cancelWriting();
 }
 // Bound derived cache to 2 GiB, newest files retained.
 auto entries=QDir(root).entryInfoList(QStringList{"*.layers"},QDir::Files,QDir::Time);qint64 total=0;for(auto e:entries){total+=e.size();if(total>2LL*1024*1024*1024)QFile::remove(e.absoluteFilePath());}
 return p;
}
}
