#pragma once
#include <QVector3D>
#include <QVector>
#include <algorithm>
#include <cmath>
namespace SeamMotion {
constexpr float rad=.017453292519943295f;
inline QVector3D world(QVector3D v,float yaw){
 float c=std::cos(yaw*rad),s=std::sin(yaw*rad);
 // Native longitude convention: +Z forward, +X right.
 return {c*v.x()+s*v.z(),v.y(),-s*v.x()+c*v.z()};
}
inline QVector3D smooth(QVector3D current,QVector3D desired,float dt){
 return current+(desired-current)*(1-std::exp(-std::clamp(dt,0.f,.05f)*8));
}
inline QVector<QVector3D> sphereSeam(){
 QVector<QVector3D> points;points.reserve(257);
 for(int i=0;i<=256;++i){float a=(.5f-float(i)/256)*3.14159265359f;points.append({0,80*std::sin(a),-80*std::cos(a)});}
 return points;
}
inline float penetration(const QVector<QVector3D>& points,QVector3D origin,float yaw,float pitch,float fov,int w,int h){
 w=std::max(1,w);h=std::max(1,h);
 float cy=std::cos(yaw*rad),sy=std::sin(yaw*rad),c=std::cos(pitch*rad),s=std::sin(pitch*rad),scale=std::tan(fov*rad*.5f),aspect=float(w)/h,depth=0;
 for(auto p:points){p-=origin;float x=cy*p.x()-sy*p.z(),z=sy*p.x()+cy*p.z(),y=c*p.y()-s*z;z=s*p.y()+c*z;
  if(z<=.1f)continue;float nx=x/(z*scale*aspect),ny=y/(z*scale);if(std::abs(nx)>1||std::abs(ny)>1)continue;
  depth=std::max(depth,std::min((1-std::abs(nx))*w*.5f,(1-std::abs(ny))*h*.5f));}
 return depth;
}
struct Result{float yaw,pitch;bool blocked;};
template<class Probe> Result limit(float y,float p,float toY,float toP,Probe probe){
 constexpr float threshold=15.25f,epsilon=.25f;
 float dy=toY-y,dp=toP-p,prev=probe(y,p),previousT=0;
 int steps=std::clamp(int(std::ceil(std::max(std::abs(dy),std::abs(dp))/2)),1,180);
 for(int i=1;i<=steps;++i){float t=float(i)/steps,d=probe(y+dy*t,p+dp*t);
  if(prev>threshold){if(d>=prev-epsilon)return {y+dy*previousT,p+dp*previousT,true};}
  else if(d>threshold){float low=previousT,high=t;for(int j=0;j<12;++j){float mid=(low+high)*.5f;if(probe(y+dy*mid,p+dp*mid)<=threshold)low=mid;else high=mid;}return {y+dy*low,p+dp*low,true};}
  previousT=t;prev=d;
 }
 return {toY,toP,false};
}
}
