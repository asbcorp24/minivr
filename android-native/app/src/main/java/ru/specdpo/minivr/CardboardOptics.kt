package ru.specdpo.minivr

import android.opengl.GLES20 as G
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.tan

/** Postprocess the complete stereo frame, including particles and 3D objects. */
class CardboardOptics {
    private var framebuffer=0
    private var texture=0
    private var depth=0
    private var program=0
    private var w=0
    private var h=0
    private val quad=ByteBuffer.allocateDirect(48).order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
        put(floatArrayOf(-1f,-1f,1f,-1f,-1f,1f,-1f,1f,1f,-1f,1f,1f));position(0)
    }
    fun resetContext(){framebuffer=0;texture=0;depth=0;program=0;w=0;h=0}
    private fun shader(type:Int,source:String):Int {
        val id=G.glCreateShader(type);G.glShaderSource(id,source);G.glCompileShader(id)
        val ok=IntArray(1);G.glGetShaderiv(id,G.GL_COMPILE_STATUS,ok,0)
        if(ok[0]==0){G.glDeleteShader(id);return 0};return id
    }
    private fun initProgram():Boolean {
        if(program!=0)return true
        val v=shader(G.GL_VERTEX_SHADER,"attribute vec2 position; varying vec2 uv; void main(){uv=position*.5+.5;gl_Position=vec4(position,0.,1.);}")
        val f=shader(G.GL_FRAGMENT_SHADER,"""
            precision mediump float;
            varying vec2 uv;uniform sampler2D image;uniform vec2 coeff,center,screenTan,sourceTan;
            uniform float scale,eyeStart,eyeWidth;
            void main(){
                vec2 p=(uv-center)*screenTan;
                float r2=dot(p,p);vec2 q=.5+p*(1.+coeff.x*r2+coeff.y*r2*r2)*scale/sourceTan;
                if(any(lessThan(q,vec2(0.)))||any(greaterThan(q,vec2(1.)))) gl_FragColor=vec4(0.,0.,0.,1.);
                else gl_FragColor=texture2D(image,vec2(eyeStart+q.x*eyeWidth,q.y));
            }
        """.trimIndent())
        if(v==0||f==0){if(v!=0)G.glDeleteShader(v);if(f!=0)G.glDeleteShader(f);return false}
        val p=G.glCreateProgram();G.glAttachShader(p,v);G.glAttachShader(p,f);G.glLinkProgram(p)
        G.glDeleteShader(v);G.glDeleteShader(f)
        val ok=IntArray(1);G.glGetProgramiv(p,G.GL_LINK_STATUS,ok,0)
        if(ok[0]==0){G.glDeleteProgram(p);return false};program=p;return true
    }
    private fun releaseTarget(){
        if(framebuffer!=0)G.glDeleteFramebuffers(1,intArrayOf(framebuffer),0)
        if(texture!=0)G.glDeleteTextures(1,intArrayOf(texture),0)
        if(depth!=0)G.glDeleteRenderbuffers(1,intArrayOf(depth),0)
        framebuffer=0;texture=0;depth=0;w=0;h=0
    }
    fun begin(width:Int,height:Int):Boolean {
        if(width<2||height<1||!initProgram())return false
        if(framebuffer==0||w!=width||h!=height){
            releaseTarget()
            val max=IntArray(1);G.glGetIntegerv(G.GL_MAX_TEXTURE_SIZE,max,0)
            if(width>max[0]||height>max[0])return false
            val a=IntArray(1);G.glGenTextures(1,a,0);texture=a[0]
            G.glActiveTexture(G.GL_TEXTURE0);G.glBindTexture(G.GL_TEXTURE_2D,texture)
            G.glTexImage2D(G.GL_TEXTURE_2D,0,G.GL_RGBA,width,height,0,G.GL_RGBA,G.GL_UNSIGNED_BYTE,null)
            G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_MIN_FILTER,G.GL_LINEAR)
            G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_MAG_FILTER,G.GL_LINEAR)
            G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_WRAP_S,G.GL_CLAMP_TO_EDGE)
            G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_WRAP_T,G.GL_CLAMP_TO_EDGE)
            G.glGenFramebuffers(1,a,0);framebuffer=a[0];G.glBindFramebuffer(G.GL_FRAMEBUFFER,framebuffer)
            G.glFramebufferTexture2D(G.GL_FRAMEBUFFER,G.GL_COLOR_ATTACHMENT0,G.GL_TEXTURE_2D,texture,0)
            G.glGenRenderbuffers(1,a,0);depth=a[0];G.glBindRenderbuffer(G.GL_RENDERBUFFER,depth)
            G.glRenderbufferStorage(G.GL_RENDERBUFFER,G.GL_DEPTH_COMPONENT16,width,height)
            G.glFramebufferRenderbuffer(G.GL_FRAMEBUFFER,G.GL_DEPTH_ATTACHMENT,G.GL_RENDERBUFFER,depth)
            if(G.glCheckFramebufferStatus(G.GL_FRAMEBUFFER)!=G.GL_FRAMEBUFFER_COMPLETE){
                G.glBindFramebuffer(G.GL_FRAMEBUFFER,0);releaseTarget();return false
            }
            w=width;h=height
        }
        G.glBindFramebuffer(G.GL_FRAMEBUFFER,framebuffer);return true
    }
    fun end(p:CardboardProfile,screenWidthMm:Float,screenHeightMm:Float){
        G.glBindFramebuffer(G.GL_FRAMEBUFFER,0);G.glDisable(G.GL_DEPTH_TEST);G.glDisable(G.GL_BLEND);G.glDisable(G.GL_SCISSOR_TEST)
        G.glViewport(0,0,w,h);G.glClear(G.GL_COLOR_BUFFER_BIT);G.glUseProgram(program)
        G.glActiveTexture(G.GL_TEXTURE0);G.glBindTexture(G.GL_TEXTURE_2D,texture)
        fun u(name:String)=G.glGetUniformLocation(program,name)
        G.glUniform1i(u("image"),0);G.glUniform2f(u("coeff"),p.k1,p.k2);G.glUniform1f(u("scale"),p.scale)
        val pos=G.glGetAttribLocation(program,"position");quad.position(0)
        G.glBindBuffer(G.GL_ARRAY_BUFFER,0)
        G.glVertexAttribPointer(pos,2,G.GL_FLOAT,false,0,quad);G.glEnableVertexAttribArray(pos)
        val sy=2f*tan(Math.toRadians(p.fov/2.0)).toFloat()
        for(eye in 0..1){
            val left=eye*w/2;val ew=(eye+1)*w/2-left;val aspect=ew.toFloat()/h
            val sx=sy*aspect
            val physical=p.physical&&screenWidthMm>0&&screenHeightMm>0
            val cx=if(physical) (if(eye==0) 1f-p.lensMm/screenWidthMm else p.lensMm/screenWidthMm) else .5f
            G.glViewport(left,0,ew,h);G.glUniform1f(u("eyeStart"),left.toFloat()/w);G.glUniform1f(u("eyeWidth"),ew.toFloat()/w)
            G.glUniform2f(u("center"),(cx+(if(eye==0)-p.shiftX else p.shiftX)).coerceIn(.05f,.95f),.5f+p.shiftY)
            G.glUniform2f(u("sourceTan"),sx,sy)
            G.glUniform2f(u("screenTan"),if(physical)screenWidthMm*ew/w/p.screenMm else sx,if(physical)screenHeightMm/p.screenMm else sy)
            G.glDrawArrays(G.GL_TRIANGLES,0,6)
        }
        G.glDisableVertexAttribArray(pos);G.glViewport(0,0,w,h)
    }
}
