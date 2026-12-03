package ru.specdpo.minivr

import android.opengl.GLES20 as GL
import android.util.Log
import org.json.JSONObject
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import kotlin.math.*
import kotlin.random.Random

data class NativeEmitter(val type:String,val count:Int,val speed:Float,val size:Float,val radius:Float,
 val yaw:Float,val pitch:Float,val distance:Float,val opacity:Float,val chaos:Float,val color:Int,
 val glow:Float,val spread:Float,val glowColor:Int,val pulse:Float,val pulseSpeed:Float,val additive:Boolean) {
 companion object {
  fun parse(settings:JSONObject):List<NativeEmitter>{
   val rows=settings.optJSONArray("particleEmitters")?:return emptyList()
   val result=mutableListOf<NativeEmitter>()
   val allowed=setOf("dust","meteor","plasma","vortex","debris","jet","nebula","flight","brownian","bacteria","virus","blood","synapse","cytoplasm","diffusion","legacy-rain","legacy-snow","legacy-leaves","legacy-insects","legacy-dust","legacy-birds","legacy-bubbles")
   for(i in 0 until minOf(rows.length(),8)){
    val e=rows.optJSONObject(i)?:continue
    val type=e.optString("type");if(type !in allowed)continue
    fun n(k:String,d:Float,lo:Float,hi:Float)=e.optDouble(k,d.toDouble()).toFloat().let{if(it.isFinite())it.coerceIn(lo,hi) else d}
    fun color(k:String,d:Int)=e.optString(k).takeIf{it.matches(Regex("#[0-9a-fA-F]{6}"))}?.substring(1)?.toIntOrNull(16)?:d
    val legacy=type.startsWith("legacy-")
    val glow=if(!legacy&&e.optBoolean("glowEnabled"))n("glowIntensity",60f,0f,100f)/100f else 0f
    val density=n("density",35f,0f,100f)
    val count=if(legacy)(density*when(type){"legacy-birds"->.35f;"legacy-leaves"->1.25f;else->2.5f}).toInt() else n("count",300f,1f,2000f).toInt()
    val size=if(legacy)when(type){"legacy-birds"->1.4f;"legacy-leaves"->.3f;"legacy-rain"->.08f;else->.14f} else n("size",.08f,.01f,2f)
    val tint=if(legacy)when(type){"legacy-leaves"->0xc08a36;"legacy-birds"->0x354050;else->0xe4f1ff} else color("color",0xa8dfff)
    result.add(NativeEmitter(type,count,n("speed",1f,0f,8f),size,if(legacy)15f else n("radius",12f,1f,100f),
      n("yaw",0f,-180f,180f),n("pitch",0f,-90f,90f),n("distance",0f,0f,250f),
      if(legacy)n("opacity",80f,10f,100f)/100f else n("opacity",.7f,0f,1f),
      n("chaos",1f,0f,4f),tint,glow,if(glow>0f)1f+n("glowRadius",17f,0f,100f)*.015f else 1f,
      color("glowColor",0xbc78ff),n("glowPulse",0f,0f,100f)/100f,n("glowPulseSpeed",1f,0f,5f),glow>0f&&e.optBoolean("glowAdditive")))
   }
   return result
  }
 }
}
class NativeEmitterLayer {
 private var program=0
 val supported get()=program!=0
 private var maxSize=48f
 private data class Batch(val e:NativeEmitter,val data:FloatBuffer,val count:Int)
 private var previous:List<NativeEmitter>?=null
 private var batches=emptyList<Batch>()
 private val vertex="""
 attribute vec4 particle;
 uniform vec3 forward,right,up,center;
 uniform vec4 motion;
 uniform vec4 view;
 uniform float clockTime,eyeOffset;
 uniform int mode;
 varying float seed;
 void main(){
 seed=particle.w;vec3 p=particle.xyz;float r=motion.x,a=clockTime*motion.y,phase=seed*6.283;
 if(mode==1){float ang=a*.3+phase;p.xz=mat2(cos(ang),-sin(ang),sin(ang),cos(ang))*p.xz;p.y*=.2;}
 else if(mode==2){p.x=mod(p.x+r+a*2.,2.*r)-r;p.yz*=.35;}
 else if(mode==3){p*=1.+mod(a*.15+seed,1.)*2.;}
 else if(mode==4){p*=mod(a*.12+seed,1.);}
 else if(mode==6||mode==7){p.y=mod(p.y+r+a*(mode==6?-3.:1.6),2.*r)-r;p.x+=sin(a+phase)*motion.w;}
 else {float f=mode==5?2.5:.35;p+=motion.w*vec3(sin(a*f+phase)+.35*sin(a*7.+phase*3.),cos(a*f*1.7+phase*2.),sin(a*f*.8+phase*4.));}
 p+=center-right*eyeOffset;float depth=dot(p,forward);
 if(depth<=.1){gl_Position=vec4(2.,2.,0.,1.);gl_PointSize=1.;return;}
 gl_Position=vec4(dot(p,right)/(depth*view.x*view.y),dot(p,up)/(depth*view.x),0.,1.);
 gl_PointSize=min(view.w,clamp(motion.z*view.z/max(.2,depth)*(.7+seed),3.,view.w));
 }
 """.trimIndent()
 private val fragment="""
 precision mediump float;
 uniform vec3 tint,glowTint;
 uniform vec4 glowParams;
 uniform float opacity,spread,clockTime;
 uniform int shape;
 varying float seed;
 void main(){
 vec2 p=gl_PointCoord*2.-1.;
 if(shape==1)p.y*=2.5;
 float h=length(p);if(h>1.)discard;
 float r=h*spread;float a=(1.-smoothstep(.65,1.,r))*opacity;
 float light=.85+.15*(1.-r);
 if(shape==2)light*=.55+.45*smoothstep(.15,.6,r);
 if(shape==3)light*=.8+.2*cos(atan(p.y,p.x)*8.);
 if(shape==4)a*=1.-smoothstep(.55,.8,abs(p.x)*spread);
 if(shape==5)a*=1.-smoothstep(.06,.2,abs(p.x)*spread);
 if(shape==6)a=(1.-smoothstep(.035,.13,abs(r-.76)))*opacity;
 if(shape==7)a*=1.-smoothstep(.08,.24,abs(p.y-.3*sin(clockTime*6.+seed*6.28)));
 float halo=glowParams.x*(1.-smoothstep(0.,1.,h))*opacity*(1.-glowParams.y*.5+glowParams.y*.5*sin(clockTime*glowParams.z*6.283+seed*6.283));
 float total=a+halo*(1.-a);if(total<.005)discard;
 gl_FragColor=vec4((tint*max(0.,light)*a+glowTint*halo*(1.-a))/max(total,.0001),total);
 }
 """.trimIndent()
 fun initialize(){
  program=runCatching{
   fun compile(type:Int,src:String):Int{val s=GL.glCreateShader(type);GL.glShaderSource(s,src);GL.glCompileShader(s);val ok=IntArray(1);GL.glGetShaderiv(s,GL.GL_COMPILE_STATUS,ok,0);check(ok[0]!=0){GL.glGetShaderInfoLog(s)};return s}
   val v=compile(GL.GL_VERTEX_SHADER,vertex);val f=compile(GL.GL_FRAGMENT_SHADER,fragment)
   val p=GL.glCreateProgram();GL.glAttachShader(p,v);GL.glAttachShader(p,f);GL.glLinkProgram(p);val ok=IntArray(1);GL.glGetProgramiv(p,GL.GL_LINK_STATUS,ok,0);GL.glDeleteShader(v);GL.glDeleteShader(f);check(ok[0]!=0){GL.glGetProgramInfoLog(p)};p
  }.getOrElse{Log.w("MiniVR","Emitter shader unavailable",it);0}
  val range=FloatArray(2);GL.glGetFloatv(GL.GL_ALIASED_POINT_SIZE_RANGE,range,0);maxSize=range[1].coerceIn(1f,64f);reset()
 }
 fun reset(){previous=null;batches=emptyList()}
 private fun configure(rows:List<NativeEmitter>){
  if(previous==rows)return;previous=rows;var budget=3000
  batches=rows.mapNotNull{e->
   val count=minOf(e.count,budget);budget-=count;if(count<=0)return@mapNotNull null
   val data=ByteBuffer.allocateDirect(count*16).order(ByteOrder.nativeOrder()).asFloatBuffer()
   val random=Random(e.type.hashCode())
   repeat(count){val z=random.nextFloat()*2f-1f;val a=random.nextFloat()*6.283f;val r=e.radius*random.nextFloat().pow(1f/3f);val s=sqrt(max(0f,1f-z*z));data.put(r*s*cos(a));data.put(r*z);data.put(r*s*sin(a));data.put(random.nextFloat())}
   data.position(0);Batch(e,data,count)
  }
 }
 fun draw(rows:List<NativeEmitter>,clock:Float,width:Int,height:Int,yaw:Float,pitch:Float,fov:Float,eyes:Int){
  if(program==0||width<=0||height<=0)return;configure(rows);if(batches.isEmpty())return
  GL.glUseProgram(program);GL.glEnable(GL.GL_BLEND)
  fun loc(n:String)=GL.glGetUniformLocation(program,n)
  fun rgb(n:String,c:Int)=GL.glUniform3f(loc(n),((c shr 16) and 255)/255f,((c shr 8) and 255)/255f,(c and 255)/255f)
  val a=yaw*PI.toFloat()/180f;val b=pitch*PI.toFloat()/180f;val ca=cos(a);val sa=sin(a);val cb=cos(b);val sb=sin(b)
  GL.glUniform3f(loc("forward"),cb*ca,sb,cb*sa);GL.glUniform3f(loc("right"),-sa,0f,ca);GL.glUniform3f(loc("up"),-sb*ca,cb,-sb*sa)
  GL.glUniform1f(loc("clockTime"),clock);val tangent=tan(fov*PI.toFloat()/360f);val w=width/eyes
  val attr=GL.glGetAttribLocation(program,"particle");GL.glEnableVertexAttribArray(attr)
  for(eye in 0 until eyes){
   GL.glViewport(eye*w,0,w,height);GL.glUniform1f(loc("eyeOffset"),(eye-(eyes-1)*.5f)*.065f)
   for(batch in batches){val e=batch.e
    val mode=when(e.type){"vortex","plasma"->1;"meteor","jet","blood","synapse","cytoplasm"->2;"flight"->3;"diffusion"->4;"brownian"->5;"legacy-rain","legacy-snow","legacy-leaves"->6;"legacy-bubbles"->7;else->0}
    val shape=when(e.type){"bacteria","meteor","jet"->1;"blood"->2;"virus"->3;"legacy-leaves"->4;"legacy-rain"->5;"legacy-bubbles"->6;"legacy-birds","legacy-insects"->7;else->0}
    GL.glUniform1i(loc("mode"),mode);GL.glUniform1i(loc("shape"),shape)
    val y=e.yaw*PI.toFloat()/180f;val p=e.pitch*PI.toFloat()/180f
    GL.glUniform3f(loc("center"),e.distance*cos(p)*cos(y),e.distance*sin(p),e.distance*cos(p)*sin(y))
    GL.glUniform4f(loc("motion"),e.radius,e.speed,e.size*e.spread,e.chaos)
    GL.glUniform4f(loc("view"),tangent,w.toFloat()/height,height/(2f*tangent),maxSize)
    GL.glUniform4f(loc("glowParams"),e.glow,e.pulse,e.pulseSpeed,0f);GL.glUniform1f(loc("spread"),e.spread);GL.glUniform1f(loc("opacity"),e.opacity)
    rgb("tint",e.color);rgb("glowTint",e.glowColor)
    GL.glBlendFunc(GL.GL_SRC_ALPHA,if(e.additive)GL.GL_ONE else GL.GL_ONE_MINUS_SRC_ALPHA)
    batch.data.position(0);GL.glVertexAttribPointer(attr,4,GL.GL_FLOAT,false,16,batch.data);GL.glDrawArrays(GL.GL_POINTS,0,batch.count)
   }
  }
  GL.glDisableVertexAttribArray(attr);GL.glDisable(GL.GL_BLEND)
 }
}
