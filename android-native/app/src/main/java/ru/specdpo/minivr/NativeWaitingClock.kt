package ru.specdpo.minivr

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.opengl.GLES20 as G
import android.opengl.GLUtils
import android.os.SystemClock
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Independent stereo standby screen; never replaces the loaded panorama texture. */
internal class NativeWaitingClock {
    private var program=0
    private var texture=0
    private var second=-1L
    private val quad=ByteBuffer.allocateDirect(48).order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
        put(floatArrayOf(-1f,-1f,1f,-1f,-1f,1f,-1f,1f,1f,-1f,1f,1f));position(0)
    }
    fun resetContext(){program=0;texture=0;second=-1L}
    private fun shader(type:Int,source:String):Int {
        val id=G.glCreateShader(type)
        G.glShaderSource(id,source);G.glCompileShader(id)
        val ok=IntArray(1);G.glGetShaderiv(id,G.GL_COMPILE_STATUS,ok,0)
        if(ok[0]==0){G.glDeleteShader(id);return 0}
        return id
    }
    private fun init():Boolean {
        if(program!=0)return true
        val v=shader(G.GL_VERTEX_SHADER,"attribute vec2 position; varying vec2 uv; uniform vec2 size; uniform float angle; uniform float shift; void main(){uv=vec2(position.x*.5+.5,.5-position.y*.5);vec2 p=position*size; p.x*=cos(angle);float z=1.+position.x*sin(angle)*.16;gl_Position=vec4(p.x+shift,p.y,0.,z);}")
        val f=shader(G.GL_FRAGMENT_SHADER,"precision mediump float;varying vec2 uv;uniform sampler2D image;void main(){gl_FragColor=texture2D(image,uv);}")
        if(v==0||f==0){if(v!=0)G.glDeleteShader(v);if(f!=0)G.glDeleteShader(f);return false}
        val p=G.glCreateProgram();G.glAttachShader(p,v);G.glAttachShader(p,f);G.glLinkProgram(p);G.glDeleteShader(v);G.glDeleteShader(f)
        val ok=IntArray(1);G.glGetProgramiv(p,G.GL_LINK_STATUS,ok,0)
        if(ok[0]==0){G.glDeleteProgram(p);return false}
        program=p
        val ids=IntArray(1);G.glGenTextures(1,ids,0);texture=ids[0]
        return true
    }
    private fun refresh(){
        val now=System.currentTimeMillis()
        if(now/1000==second)return
        second=now/1000
        val bitmap=Bitmap.createBitmap(1024,512,Bitmap.Config.ARGB_8888)
        val canvas=Canvas(bitmap)
        val paint=Paint(Paint.ANTI_ALIAS_FLAG).apply{textAlign=Paint.Align.CENTER;typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)}
        val date=Date(now);val locale=Locale("ru","RU")
        paint.color=0xffa6c6df.toInt();paint.textSize=40f
        canvas.drawText(SimpleDateFormat("dd MMMM yyyy",locale).format(date),512f,112f,paint)
        paint.color=0xffedf8ff.toInt();paint.textSize=158f
        canvas.drawText(SimpleDateFormat("HH:mm:ss",locale).format(date),512f,292f,paint)
        paint.color=0xffa6c6df.toInt();paint.textSize=36f
        canvas.drawText("Ожидание экскурсии",512f,385f,paint)
        G.glActiveTexture(G.GL_TEXTURE0);G.glBindTexture(G.GL_TEXTURE_2D,texture)
        GLUtils.texImage2D(G.GL_TEXTURE_2D,0,bitmap,0);bitmap.recycle()
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_MIN_FILTER,G.GL_LINEAR)
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_MAG_FILTER,G.GL_LINEAR)
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_WRAP_S,G.GL_CLAMP_TO_EDGE)
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_WRAP_T,G.GL_CLAMP_TO_EDGE)
    }
    fun draw(width:Int,height:Int){
        if(!init())return
        refresh()
        G.glDisable(G.GL_DEPTH_TEST);G.glDisable(G.GL_BLEND);G.glDisable(G.GL_SCISSOR_TEST)
        G.glUseProgram(program);G.glActiveTexture(G.GL_TEXTURE0);G.glBindTexture(G.GL_TEXTURE_2D,texture)
        G.glBindBuffer(G.GL_ARRAY_BUFFER,0)
        val pos=G.glGetAttribLocation(program,"position");quad.position(0)
        G.glVertexAttribPointer(pos,2,G.GL_FLOAT,false,0,quad);G.glEnableVertexAttribArray(pos)
        fun u(n:String)=G.glGetUniformLocation(program,n)
        G.glUniform1i(u("image"),0)
        // Slow oscillating 3D turn, never spin the entire field of view.
        val angle=kotlin.math.sin((SystemClock.uptimeMillis()%20000L)*Math.PI/10000.0).toFloat()*.35f
        G.glUniform1f(u("angle"),angle)
        for(eye in 0..1){
            val x=eye*width/2;val ew=(eye+1)*width/2-x
            G.glViewport(x,0,ew,height)
            val sy=minOf(.48f,.76f*ew/height)
            G.glUniform2f(u("size"),sy*2f*height/ew,sy)
            G.glUniform1f(u("shift"),if(eye==0).012f else -.012f)
            G.glDrawArrays(G.GL_TRIANGLES,0,6)
        }
        G.glDisableVertexAttribArray(pos)
    }
}
