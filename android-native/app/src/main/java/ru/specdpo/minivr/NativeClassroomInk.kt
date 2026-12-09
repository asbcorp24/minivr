package ru.specdpo.minivr

import android.graphics.*
import android.opengl.GLES20 as GL
import android.opengl.GLUtils
import org.json.JSONArray
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.*

class NativeClassroomInk {
    @Volatile private var image: Bitmap?=null
    private var program=0
    private var texture=0
    private var uploaded:Bitmap?=null
    private val quad=ByteBuffer.allocateDirect(48).order(ByteOrder.nativeOrder()).asFloatBuffer().apply{
        put(floatArrayOf(-1f,-1f,1f,-1f,-1f,1f,-1f,1f,1f,-1f,1f,1f));position(0)
    }
    fun setStrokes(strokes:JSONArray?){
        if(strokes==null||strokes.length()==0){image=null;return}
        val w=4096;val h=2048
        val b=Bitmap.createBitmap(w,h,Bitmap.Config.ARGB_8888)
        val canvas=Canvas(b)
        val paint=Paint(Paint.ANTI_ALIAS_FLAG).apply{strokeCap=Paint.Cap.ROUND;strokeJoin=Paint.Join.ROUND}
        for(i in 0 until minOf(strokes.length(),150)){
            val s=strokes.optJSONObject(i)?:continue
            val points=s.optJSONArray("points")?:continue
            paint.color=runCatching{Color.parseColor(s.optString("color"))}.getOrDefault(Color.RED)
            paint.strokeWidth=(s.optDouble("width",.5).coerceIn(.1,3.0)*w/360).toFloat()
            var px=0f;var py=0f
            for(j in 0 until minOf(points.length(),400)){
                val point=points.optJSONArray(j)?:continue
                val x=((point.optDouble(0)+180.0)/360*w).toFloat()
                val y=((90-point.optDouble(1))/180*h).toFloat()
                if(!x.isFinite()||!y.isFinite())continue
                if(j==0){for(k in -1..1)canvas.drawCircle(x+k*w,y,paint.strokeWidth/2,paint)}
                else {
                    val dx=((x-px+w*1.5f)%w+w)%w-w/2
                    for(k in -2..2)canvas.drawLine(px+k*w,py,px+dx+k*w,y,paint)
                }
                px=x;py=y
            }
        }
        image=b
    }
    fun initialize(){
        uploaded=null;program=0
        fun shader(type:Int,src:String):Int{val s=GL.glCreateShader(type);GL.glShaderSource(s,src);GL.glCompileShader(s);return s}
        val v=shader(GL.GL_VERTEX_SHADER,"attribute vec2 pos; varying vec2 p; void main(){p=pos;gl_Position=vec4(pos,0.,1.);}")
        val f=shader(GL.GL_FRAGMENT_SHADER,"precision mediump float; varying vec2 p; uniform sampler2D ink; uniform float yaw,pitch,tangent,aspect; void main(){float cy=cos(yaw),sy=sin(yaw),cp=cos(pitch),sp=sin(pitch);vec3 r=normalize(vec3(cp*cy,sp,cp*sy)+vec3(-sy,0.,cy)*p.x*tangent*aspect+vec3(-sp*cy,cp,-sp*sy)*p.y*tangent);vec2 uv=vec2(fract(atan(r.z,r.x)/6.2831853+0.5),0.5-asin(clamp(r.y,-1.,1.))/3.14159265);gl_FragColor=texture2D(ink,uv);}")
        program=GL.glCreateProgram();GL.glAttachShader(program,v);GL.glAttachShader(program,f);GL.glLinkProgram(program);GL.glDeleteShader(v);GL.glDeleteShader(f)
        val a=IntArray(1);GL.glGetProgramiv(program,GL.GL_LINK_STATUS,a,0);if(a[0]==0){GL.glDeleteProgram(program);program=0;return}
        GL.glGenTextures(1,a,0);texture=a[0];GL.glBindTexture(GL.GL_TEXTURE_2D,texture)
        GL.glTexParameteri(GL.GL_TEXTURE_2D,GL.GL_TEXTURE_MIN_FILTER,GL.GL_LINEAR);GL.glTexParameteri(GL.GL_TEXTURE_2D,GL.GL_TEXTURE_MAG_FILTER,GL.GL_LINEAR)
        GL.glTexParameteri(GL.GL_TEXTURE_2D,GL.GL_TEXTURE_WRAP_S,GL.GL_CLAMP_TO_EDGE);GL.glTexParameteri(GL.GL_TEXTURE_2D,GL.GL_TEXTURE_WRAP_T,GL.GL_CLAMP_TO_EDGE)
    }
    fun draw(width:Int,height:Int,yaw:Float,pitch:Float,fov:Float,eyes:Int){
        val b=image?:return
        if(program==0)return
        GL.glActiveTexture(GL.GL_TEXTURE0);GL.glBindTexture(GL.GL_TEXTURE_2D,texture)
        if(uploaded!==b){GLUtils.texImage2D(GL.GL_TEXTURE_2D,0,b,0);uploaded=b}
        GL.glUseProgram(program)
        fun u(name:String)=GL.glGetUniformLocation(program,name)
        GL.glUniform1i(u("ink"),0);GL.glUniform1f(u("yaw"),Math.toRadians(yaw.toDouble()).toFloat());GL.glUniform1f(u("pitch"),Math.toRadians(pitch.toDouble()).toFloat());GL.glUniform1f(u("tangent"),tan(Math.toRadians(fov.toDouble()/2)).toFloat())
        val p=GL.glGetAttribLocation(program,"pos");quad.position(0);GL.glEnableVertexAttribArray(p);GL.glVertexAttribPointer(p,2,GL.GL_FLOAT,false,0,quad)
        GL.glDisable(GL.GL_DEPTH_TEST);GL.glEnable(GL.GL_BLEND);GL.glBlendFunc(GL.GL_ONE,GL.GL_ONE_MINUS_SRC_ALPHA)
        for(eye in 0 until eyes){val left=eye*width/eyes;val ew=(eye+1)*width/eyes-left;GL.glViewport(left,0,ew,height);GL.glUniform1f(u("aspect"),ew.toFloat()/height);GL.glDrawArrays(GL.GL_TRIANGLES,0,6)}
        GL.glDisable(GL.GL_BLEND);GL.glDisableVertexAttribArray(p)
    }
}
