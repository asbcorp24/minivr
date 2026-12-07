#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
struct DepthBrush {
 static constexpr float pi=3.14159265358979323846f;
 int w=0,h=0; std::vector<uint8_t> pixels, saved;
 std::vector<float> values;
 std::vector<std::vector<uint8_t>> undo,redo;
 bool stroke=false,changed=false;
 void load(int width,int height,const uint8_t* rgba,int stride){
  w=width;h=height;pixels.resize(w*h);values.resize(w*h);
  for(int y=0;y<h;y++)for(int x=0;x<w;x++) values[y*w+x]=pixels[y*w+x]=rgba[y*stride+x*4];
  saved=pixels;undo.clear();redo.clear();stroke=false;changed=false;
 }
 bool valid()const{return w>=128&&h>=64&&w==2*h&&!pixels.empty();}
 bool dirty()const{return pixels!=saved;}
 void push(std::vector<std::vector<uint8_t>>& stack){if(stack.size()>=8)stack.erase(stack.begin());stack.push_back(pixels);}
 void begin(){if(!stroke){push(undo);redo.clear();stroke=true;}}
 void end(){if(stroke&&!undo.empty()&&undo.back()==pixels)undo.pop_back();stroke=false;}
 void resetValues(){values.assign(pixels.begin(),pixels.end());changed=true;}
 void stepUndo(){end();if(undo.empty())return;push(redo);pixels=std::move(undo.back());undo.pop_back();resetValues();}
 void stepRedo(){end();if(redo.empty())return;push(undo);pixels=std::move(redo.back());redo.pop_back();resetValues();}
 void revert(){end();pixels=saved;undo.clear();redo.clear();resetValues();}
 float sample(float u,float v)const{
  if(!valid())return 0;
  int x=std::min(w-1,(int)((u-std::floor(u))*w)),y=std::clamp((int)(v*h),0,h-1);
  return pixels[y*w+x]/255.f;
 }
 // Positive means nearer (brighter depth), negative farther. Angular distance
 // makes the brush circular on the sphere, including at the poles and seam.
 void dab(float u,float v,float radiusDegrees,float amount){
  if(!valid()||!std::isfinite(u)||!std::isfinite(v)||!std::isfinite(amount)||amount==0)return;
  begin();float radius=std::clamp(radiusDegrees,.25f,30.f)*pi/180.f;
  float lat=(.5f-v)*pi,lon=(u-.5f)*2*pi,cl=std::cos(lat),sl=std::sin(lat),limit=std::cos(radius);
  int y0=std::max(0,(int)std::floor((.5f-(lat+radius)/pi)*h)),y1=std::min(h-1,(int)std::ceil((.5f-(lat-radius)/pi)*h));
  for(int y=y0;y<=y1;y++){
   float p=(.5f-(y+.5f)/h)*pi,A=sl*std::sin(p),B=cl*std::cos(p);
   if(A+B<limit)continue;
   float span=B<1e-7f?pi:std::acos(std::clamp((limit-A)/B,-1.f,1.f));
   int center=(int)std::floor(u*w),half=std::min(w/2,(int)std::ceil(span*w/(2*pi))+1);
   int count=std::min(w,half*2+1);
   for(int i=0;i<count;i++){
    int x=((center-half+i)%w+w)%w;
    float angle=(x+.5f)/w*2*pi-pi;
    float cosine=A+B*std::cos(angle-lon);if(cosine<limit)continue;
    float t=1-std::acos(std::clamp(cosine,-1.f,1.f))/radius;t=std::clamp(t,0.f,1.f);
    int j=y*w+x;values[j]=std::clamp(values[j]+amount*t*t*(3-2*t),0.f,255.f);
    auto q=(uint8_t)std::lround(values[j]);if(q!=pixels[j]){pixels[j]=q;changed=true;}
   }
  }
 }

 void paint(float u,float v,float radius,float amount,int mode,float lastU,float lastV){
  if(mode==1||mode==-1){dab(u,v,radius,amount*mode);return;}
  if(!valid())return;
  begin();
  const auto& source=undo.back();
  const float lat=(.5f-v)*pi,cl=std::cos(lat),sl=std::sin(lat),rad=radius*pi/180.f;
  const float center=sample(u,v)*255.f;
  for(int y=std::max(0,int((v-radius/180.f)*h)-1);y<std::min(h,int((v+radius/180.f)*h)+2);y++){
   float p=(.5f-(y+.5f)/h)*pi,A=sl*std::sin(p),B=cl*std::cos(p);
   for(int x=0;x<w;x++){
    float du=std::remainder((x+.5f)/w-u,1.f),d=std::acos(std::clamp(A+B*std::cos(du*2*pi),-1.f,1.f));
    if(d>=rad)continue;
    float t=1-d/rad,weight=t*t*(3-2*t)*std::min(1.f,amount/12.f);
    int i=y*w+x;float target=values[i];
    auto get=[&](int xx,int yy){return float(source[std::clamp(yy,0,h-1)*w+((xx%w+w)%w)]);};
    if(mode==2)target=std::min(255.f,center+55.f*t*t);
    else if(mode==3)target=get(x-int(std::remainder(u-lastU,1.f)*w),y-int((v-lastV)*h));
    else if(mode==4){target=0;for(int j=-2;j<=2;j++)for(int k=-2;k<=2;k++)target+=get(x+k,y+j);target/=25;}
    else if(mode==5)target=center;
    else if(mode==6)target=saved[i];
    values[i]=std::clamp(values[i]+(target-values[i])*weight,0.f,255.f);
    uint8_t q=(uint8_t)std::lround(values[i]);if(q!=pixels[i]){pixels[i]=q;changed=true;}
   }
  }
 }
 void seam(float radius,int mode){
  if(!valid())return;end();begin();
  int n=std::clamp(int(radius*w/360.f),1,w/4);
  for(int y=0;y<h;y++)for(int x=0;x<n;x++){
   int a=y*w+x,b=y*w+w-1-x;float t=1.f-float(x)/n;t=t*t*(3-2*t);
   float av=values[a],bv=values[b],mean=(av+bv)*.5f;
   if(mode!=2)values[a]=av+( (mode==3?bv:mean)-av)*t;
   if(mode!=3)values[b]=bv+((mode==2?av:mean)-bv)*t;
   pixels[a]=(uint8_t)std::lround(values[a]);pixels[b]=(uint8_t)std::lround(values[b]);
  }changed=true;end();
 }
};
