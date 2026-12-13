#pragma once
#include <QtCore>
#include <QOpenGLFunctions_3_3_Core>
#include <array>
class FrameTrace {
 struct Query{GLuint id=0;quint64 frame=0;bool pending=false;};
 std::array<Query,16> queries{};int active=-1;
 QFile file;QByteArray buffer;QElapsedTimer clock,flushClock;quint64 seq=0; qint64 lastSwap=0,lastMouse=0;
 bool enabled=false;
 void line(QByteArray s){if(!enabled)return;buffer+=s;buffer+='\n';if(buffer.size()>65536||flushClock.elapsed()>1000)flush();}
public:
 QString path;
 quint64 frame=0;double uploadMs=0,tileMs=0,layerMs=0,renderMs=0;int flags=0,mouseCount=0;double mouseGap=0;QElapsedTimer cpu;
 void open(){
  if(!qEnvironmentVariableIsSet("MINIVR_FRAME_TRACE"))return;
  auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);if(root.isEmpty())root=QDir::tempPath()+"/MiniVR";
  QDir().mkpath(root);path=root+"/frame-trace.csv";file.setFileName(path);enabled=file.open(QIODevice::WriteOnly|QIODevice::Truncate);clock.start();flushClock.start();
  line("event,frame,t_ms,cpu_ms,upload_ms,tile_ms,layer_ms,render_ms,gpu_ms,swap_ms,flags,mouse_count,mouse_gap_ms,backend,yaw,pitch,width,height,layers,drag");
 }
 void flush(){if(enabled){file.write(buffer);buffer.clear();file.flush();flushClock.restart();}}
 ~FrameTrace(){flush();}
 void init(QOpenGLFunctions_3_3_Core& gl){if(enabled)for(auto &q:queries)gl.glGenQueries(1,&q.id);}
 void begin(QOpenGLFunctions_3_3_Core& gl,int dirty){
  frame=++seq;flags=dirty;uploadMs=tileMs=layerMs=renderMs=0;cpu.start();if(!enabled)return;
  for(auto &q:queries)if(q.pending){GLint ready=0;gl.glGetQueryObjectiv(q.id,GL_QUERY_RESULT_AVAILABLE,&ready);if(ready){GLuint64 ns=0;gl.glGetQueryObjectui64v(q.id,GL_QUERY_RESULT,&ns);line("gpu,"+QByteArray::number(q.frame)+","+QByteArray::number(clock.elapsed())+",,,,,,"+QByteArray::number(double(ns)/1e6,'f',3));q.pending=false;}}
  for(int i=0;i<int(queries.size());++i)if(queries[i].id&&!queries[i].pending){active=i;queries[i].frame=frame;gl.glBeginQuery(GL_TIME_ELAPSED,queries[i].id);break;}
 }
 void end(QOpenGLFunctions_3_3_Core& gl,QString backend,float yaw,float pitch,int w,int h,int layers,bool drag){
  if(active>=0){gl.glEndQuery(GL_TIME_ELAPSED);queries[active].pending=true;active=-1;}
  if(!enabled)return;
  auto n=[](double v){return QByteArray::number(v,'f',3);};
  line("paint,"+QByteArray::number(frame)+","+QByteArray::number(clock.elapsed())+","+n(cpu.nsecsElapsed()/1e6)+","+n(uploadMs)+","+n(tileMs)+","+n(layerMs)+","+n(renderMs)+",,,"+QByteArray::number(flags)+","+QByteArray::number(mouseCount)+","+n(mouseGap)+","+backend.toUtf8()+","+n(yaw)+","+n(pitch)+","+QByteArray::number(w)+","+QByteArray::number(h)+","+QByteArray::number(layers)+","+QByteArray::number(int(drag)));
  mouseCount=0;mouseGap=0;
 }
 void mouse(){if(!enabled)return;auto now=clock.nsecsElapsed();if(lastMouse&&now-lastMouse<1000000000)mouseGap=qMax(mouseGap,(now-lastMouse)/1e6);lastMouse=now;++mouseCount;}
 void swap(){if(!enabled)return;auto now=clock.nsecsElapsed();if(lastSwap)line("swap,"+QByteArray::number(frame)+","+QByteArray::number(clock.elapsed())+",,,,,,,"+QByteArray::number((now-lastSwap)/1e6,'f',3));lastSwap=now;}
 void event(const char* name,double ms){if(!enabled)return;line(QByteArray(name)+","+QByteArray::number(frame)+","+QByteArray::number(clock.elapsed())+","+QByteArray::number(ms,'f',3));}
 void dispose(QOpenGLFunctions_3_3_Core& gl){for(auto &q:queries)if(q.id)gl.glDeleteQueries(1,&q.id);flush();}
};
