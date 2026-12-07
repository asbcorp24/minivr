#pragma once
#include "depth_brush.h"
#include <cstring>
#include <utility>
struct PhotoBrush {
 int w=0,h=0; bool changed=false,stroke=false,dirtyFlag=false;
 std::vector<uint8_t> pixels,saved;
 std::vector<std::vector<uint8_t>> undo,redo;
 bool valid()const{return w>=128&&w==2*h&&!pixels.empty();}
 bool dirty()const{return dirtyFlag;}
 void load(int width,int height,const uint8_t* rgba,int stride){
  w=width;h=height;pixels.resize(size_t(w)*h*4);
  for(int y=0;y<h;y++)std::memcpy(pixels.data()+size_t(y)*w*4,rgba+size_t(y)*stride,size_t(w)*4);
  saved=pixels;undo.clear();redo.clear();stroke=changed=dirtyFlag=false;
 }
 void push(std::vector<std::vector<uint8_t>>& s){if(s.size()>=2)s.erase(s.begin());s.push_back(pixels);}
 void begin(){if(!stroke){push(undo);redo.clear();stroke=true;}}
 void end(){stroke=false;}
 void stepUndo(){end();if(undo.empty())return;push(redo);pixels=std::move(undo.back());undo.pop_back();changed=true;dirtyFlag=pixels!=saved;}
 void stepRedo(){end();if(redo.empty())return;push(undo);pixels=std::move(redo.back());redo.pop_back();changed=true;dirtyFlag=pixels!=saved;}
 void revert(){end();pixels=saved;undo.clear();redo.clear();changed=true;dirtyFlag=false;}
 void markSaved(){saved=pixels;dirtyFlag=false;}
 static float weight(float x,float y,float u,float v,float radius){
  float lat=(.5f-y)*DepthBrush::pi,clat=(.5f-v)*DepthBrush::pi;
  float d=std::acos(std::clamp(std::sin(lat)*std::sin(clat)+std::cos(lat)*std::cos(clat)*std::cos((x-u)*2*DepthBrush::pi),-1.f,1.f));
  float t=std::clamp(1-d/(radius*DepthBrush::pi/180.f),0.f,1.f);return t*t*(3-2*t);
 }
 static std::pair<float,float> sourceUV(float x,float y,float u,float v,float k,float amount,int mode,float lastU,float lastV){
  float dx=std::remainder(x-u,1.f),dy=y-v;
  if(mode==3)return {x-std::remainder(u-lastU,1.f)*k,y-(v-lastV)*k};
  float f=1.f+((mode==-1)?1.f:-1.f)*std::min(.25f,amount/30.f)*k;
  return {u+dx*f,v+dy*f};
 }
 static int index(int x,int y,int w,int h){return std::clamp(y,0,h-1)*w+((x%w+w)%w);}
 static float sample(const std::vector<uint8_t>& p,int w,int h,int channels,int c,float u,float v){
  float x=(u-std::floor(u))*w-.5f,y=std::clamp(v,0.f,1.f)*h-.5f;
  int ix=int(std::floor(x)),iy=int(std::floor(y));float a=x-ix,b=y-iy;
  auto get=[&](int xx,int yy){return float(p[size_t(index(xx,yy,w,h))*channels+c]);};
  return (get(ix,iy)*(1-a)+get(ix+1,iy)*a)*(1-b)+(get(ix,iy+1)*(1-a)+get(ix+1,iy+1)*a)*b;
 }
 static void warp(std::vector<uint8_t>& p,int w,int h,int channels,float u,float v,float radius,float amount,int mode,float lastU,float lastV,const std::vector<uint8_t>& saved){
  // Read a stable snapshot for each dab, never feed newly written pixels back into sampling.
  auto src=p;
  for(int y=std::max(0,int((v-radius/180.f)*h)-1);y<std::min(h,int((v+radius/180.f)*h)+2);y++){
   for(int x=0;x<w;x++){
    float xx=(x+.5f)/w,yy=(y+.5f)/h,k=weight(xx,yy,u,v,radius);if(k<=0)continue;
    auto uv=sourceUV(xx,yy,u,v,k,amount,mode,lastU,lastV);
    for(int c=0;c<channels;c++){
     if(channels==4&&c==3)continue;
     size_t i=(size_t(y)*w+x)*channels+c;float target;
     if(mode==6)target=saved[i];
     else if(mode==4||mode==5){target=0;for(int a=-2;a<=2;a++)for(int b=-2;b<=2;b++)target+=src[size_t(index(x+a,y+b,w,h))*channels+c];target/=25;}
     else target=sample(src,w,h,channels,c,uv.first,uv.second);
     float blend=(mode==4||mode==5||mode==6)?std::min(1.f,amount/12.f)*k:1.f;
     p[i]=uint8_t(std::clamp(std::lround(src[i]+(target-src[i])*blend),0L,255L));
    }
   }
  }
 }
 void paint(float u,float v,float radius,float amount,int mode,float lu,float lv){
  if(!valid())return;begin();warp(pixels,w,h,4,u,v,radius,amount,mode,lu,lv,saved);changed=dirtyFlag=true;
 }
 void seam(float radius,int mode){
  if(!valid())return;end();begin();int n=std::clamp(int(radius*w/360.f),1,w/4);
  for(int y=0;y<h;y++)for(int x=0;x<n;x++)for(int c=0;c<3;c++){
   size_t a=(size_t(y)*w+x)*4+c,b=(size_t(y)*w+w-1-x)*4+c;
   float t=1.f-float(x)/n;t=t*t*(3-2*t);float av=pixels[a],bv=pixels[b],m=(av+bv)*.5f;
   if(mode!=2)pixels[a]=uint8_t(std::lround(av+((mode==3?bv:m)-av)*t));
   if(mode!=3)pixels[b]=uint8_t(std::lround(bv+((mode==2?av:m)-bv)*t));
  }changed=dirtyFlag=true;end();
 }
};
