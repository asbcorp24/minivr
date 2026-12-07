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
};
