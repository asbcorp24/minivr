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
import kotlin.math.cos
import kotlin.math.sqrt

/** Native stereo education UI. Overlay pages preserve the live panorama underneath. */
internal class NativeEducationRenderer {
    private var program=0
    private var texture=0
    private var second=-1L

    data class Page(
        val title:String,
        val options:List<String> = emptyList(),
        val color:Int=0xffedf8ff.toInt(),
        val select:((Int)->Unit)?=null,
        val subtitle:String="",
        val progress:Float=-1f,
        val replay:(()->Unit)?=null,
        val overlay:Boolean=false,
        val gaze:((Float,Float)->Unit)?=null,
        val skip:(()->Unit)?=null,
        val compactActions:Boolean=false
    )

    @Volatile var page:Page?=null
    private var previous:Page?=null
    private var originYaw=0f
    private var originPitch=0f
    private var gazeYaw=0f
    private var gazePitch=0f
    private var focus=-1
    private var since=0L
    private var fired=false
    private var cursorX=512f
    private var cursorY=256f
    private var progress=0f

    private val quad=ByteBuffer.allocateDirect(48).order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
        put(floatArrayOf(-1f,-1f,1f,-1f,-1f,1f,-1f,1f,1f,-1f,1f,1f))
        position(0)
    }

    fun resetContext(){program=0;texture=0;second=-1L;previous=null}
    fun resetDwell(){previous=null;since=0L;fired=false;focus=-1;second=-1L}

    private fun shader(type:Int,source:String):Int {
        val id=G.glCreateShader(type)
        G.glShaderSource(id,source)
        G.glCompileShader(id)
        val ok=IntArray(1)
        G.glGetShaderiv(id,G.GL_COMPILE_STATUS,ok,0)
        if(ok[0]==0){G.glDeleteShader(id);return 0}
        return id
    }

    private fun init():Boolean {
        if(program!=0)return true
        val v=shader(G.GL_VERTEX_SHADER,"attribute vec2 position; varying vec2 uv; uniform vec2 size; uniform float angle; uniform float shift; void main(){uv=vec2(position.x*.5+.5,.5-position.y*.5);vec2 p=position*size; p.x*=cos(angle);float z=1.+position.x*sin(angle)*.16;gl_Position=vec4(p.x+shift,p.y,0.,z);}")
        val f=shader(G.GL_FRAGMENT_SHADER,"precision mediump float;varying vec2 uv;uniform sampler2D image;void main(){gl_FragColor=texture2D(image,uv);}")
        if(v==0||f==0){if(v!=0)G.glDeleteShader(v);if(f!=0)G.glDeleteShader(f);return false}
        val p=G.glCreateProgram()
        G.glAttachShader(p,v);G.glAttachShader(p,f);G.glLinkProgram(p)
        G.glDeleteShader(v);G.glDeleteShader(f)
        val ok=IntArray(1);G.glGetProgramiv(p,G.GL_LINK_STATUS,ok,0)
        if(ok[0]==0){G.glDeleteProgram(p);return false}
        program=p
        val ids=IntArray(1);G.glGenTextures(1,ids,0);texture=ids[0]
        return true
    }

    private fun wrapYaw(value:Float):Float=((value%360f+540f)%360f)-180f

    private fun refresh(p:Page,yaw:Float,pitch:Float):Boolean{
        val now=SystemClock.uptimeMillis()
        if(previous!==p){
            previous=p;originYaw=yaw;originPitch=pitch;gazeYaw=yaw;gazePitch=pitch
            focus=-1;since=now;fired=false;second=-1L
        }
        val dx=wrapYaw(yaw-originYaw)
        cursorX=(512f+dx*23f).coerceIn(0f,1024f)
        cursorY=(256f-(pitch-originPitch)*23f).coerceIn(0f,512f)

        val replayHit=p.replay!=null&&cursorX in 800f..984f&&cursorY in 116f..152f
        val skipHit=p.skip!=null&&if(p.overlay)cursorX in 40f..184f&&cursorY in 112f..148f else cursorX in 40f..220f&&cursorY in 116f..152f
        if(skipHit){
            if(focus!=-4){focus=-4;since=now;fired=false}
            progress=if(!fired)((now-since)/2000f).coerceIn(0f,1f) else 1f
            if(progress>=1f&&!fired){fired=true;p.skip?.invoke()}
        }else if(replayHit){
            if(focus!=-2){focus=-2;since=now;fired=false}
            progress=if(!fired)((now-since)/2000f).coerceIn(0f,1f) else 1f
            if(progress>=1f&&!fired){fired=true;p.replay?.invoke()}
        }else if(p.gaze!=null){
            if(focus!=-3){focus=-3;gazeYaw=yaw;gazePitch=pitch;since=now;fired=false}
            val yawStep=wrapYaw(yaw-gazeYaw)*cos(Math.toRadians(((pitch+gazePitch)*.5).toDouble())).toFloat()
            val pitchStep=pitch-gazePitch
            if(sqrt(yawStep*yawStep+pitchStep*pitchStep)>2.75f){
                gazeYaw=yaw;gazePitch=pitch;since=now;fired=false
            }
            progress=if(!fired)((now-since)/2000f).coerceIn(0f,1f) else 1f
            if(progress>=1f&&!fired){fired=true;p.gaze?.invoke(yaw,pitch)}
        }else{
            val hit=p.options.indices.firstOrNull { i ->
                if(p.compactActions){
                    val x=if(i==0)694f else 770f
                    cursorX in x..(x+60f)&&cursorY in 34f..94f
                }else{
                    val x=if(p.overlay&&p.options.size>1) (if(i%2==0)182f else 542f) else if(p.overlay)362f else if(i%2==0)24f else 524f
                    val y=if(p.overlay)380f+(i/2)*54f else 174f+(i/2)*76f
                    val w=if(p.overlay)300f else 476f
                    cursorX in x..(x+w)&&cursorY in y..(y+if(p.overlay)46f else 64f)
                }
            }?:-1
            if(hit!=focus){focus=hit;since=now;fired=false}
            progress=if(hit>=0&&!fired)((now-since)/2000f).coerceIn(0f,1f) else 0f
            if(hit>=0&&progress>=1f&&!fired){fired=true;p.select?.invoke(hit)}
        }
        if(now/50L==second)return false
        second=now/50L
        return true
    }

    private fun drawText(c:Canvas,paint:Paint,value:String,x:Float,y:Float,w:Float,h:Float,size:Float,color:Int){
        val tp=android.text.TextPaint(paint).apply{textSize=size;this.color=color}
        val layout=android.text.StaticLayout.Builder.obtain(value,0,value.length,tp,w.toInt())
            .setAlignment(android.text.Layout.Alignment.ALIGN_CENTER)
            .setMaxLines((h/(size*1.2f)).toInt().coerceAtLeast(1))
            .setEllipsize(android.text.TextUtils.TruncateAt.END).build()
        c.save()
        c.translate(x-w/2,y+(h-layout.height)/2)
        layout.draw(c)
        c.restore()
    }

    private fun renderBitmap(p:Page){
        val bitmap=Bitmap.createBitmap(1024,512,Bitmap.Config.ARGB_8888)
        val c=Canvas(bitmap)
        val paint=Paint(Paint.ANTI_ALIAS_FLAG).apply{
            textAlign=Paint.Align.CENTER
            typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)
        }
        if(p.overlay){
            // Compact translucent HUD: keep the subject of the panorama unobstructed.
            paint.color=0xc90a1722.toInt()
            c.drawRoundRect(180f,18f,844f,108f,14f,14f,paint)
            paint.color=0x884b9aab.toInt()
            paint.style=Paint.Style.STROKE;paint.strokeWidth=1.5f
            c.drawRoundRect(180f,18f,844f,108f,14f,14f,paint)
            paint.style=Paint.Style.FILL
            paint.color=0xff55d6c2.toInt()
            c.drawRoundRect(202f,32f,206f,94f,2f,2f,paint)
            if(p.compactActions){
                drawText(c,paint,p.title,438f,28f,470f,42f,22f,p.color)
                if(p.subtitle.isNotBlank())drawText(c,paint,p.subtitle,438f,70f,470f,24f,11f,0xffc7dce5.toInt())
                p.options.take(2).forEachIndexed{i,label->
                    val x=if(i==0)694f else 770f
                    paint.color=if(focus==i)0xee286c83.toInt() else 0xd9163040.toInt()
                    c.drawRoundRect(x,34f,x+60f,94f,13f,13f,paint)
                    paint.color=if(focus==i)0xff55d6c2.toInt() else 0x995c8794.toInt()
                    paint.style=Paint.Style.STROKE;paint.strokeWidth=if(focus==i)2.5f else 1f
                    c.drawRoundRect(x+1f,35f,x+59f,93f,13f,13f,paint);paint.style=Paint.Style.FILL
                    drawText(c,paint,label,x+30f,34f,54f,60f,26f,0xffffffff.toInt())
                }
            }else{
                drawText(c,paint,p.title,520f,22f,600f,46f,18f,p.color)
                if(p.subtitle.isNotBlank())drawText(c,paint,p.subtitle,520f,70f,600f,26f,12f,0xffc7dce5.toInt())
            }
            if(p.replay!=null){
                paint.color=if(focus==-2)0xee286c83.toInt() else 0xd9163040.toInt()
                c.drawRoundRect(840f,112f,984f,148f,9f,9f,paint)
                if(focus==-2){
                    paint.color=0xff55d6c2.toInt();paint.style=Paint.Style.STROKE;paint.strokeWidth=2f
                    c.drawRoundRect(841f,113f,983f,147f,9f,9f,paint);paint.style=Paint.Style.FILL
                }
                drawText(c,paint,"↻ Аудио",912f,112f,132f,36f,14f,0xffffffff.toInt())
            }
            if(p.skip!=null){
                paint.color=if(focus==-4)0xee286c83.toInt() else 0xd9163040.toInt()
                c.drawRoundRect(40f,112f,184f,148f,9f,9f,paint)
                if(focus==-4){
                    paint.color=0xff55d6c2.toInt();paint.style=Paint.Style.STROKE;paint.strokeWidth=2f
                    c.drawRoundRect(41f,113f,183f,147f,9f,9f,paint);paint.style=Paint.Style.FILL
                }
                drawText(c,paint,"Пропустить",112f,112f,132f,36f,14f,0xffffffff.toInt())
            }
            if(!p.compactActions)p.options.forEachIndexed{i,value->
                val y=380f+(i/2)*54f
                val x=if(p.options.size>1)(if(i%2==0)182f else 542f)else 362f
                paint.color=if(focus==i)0xe52b8190.toInt() else 0xd9163040.toInt()
                c.drawRoundRect(x,y,x+300f,y+46f,11f,11f,paint)
                paint.color=if(focus==i)0xff55d6c2.toInt() else 0x885c8794.toInt()
                paint.style=Paint.Style.STROKE;paint.strokeWidth=if(focus==i)2.5f else 1f
                c.drawRoundRect(x+1f,y+1f,x+299f,y+45f,11f,11f,paint)
                paint.style=Paint.Style.FILL
                drawText(c,paint,value,x+150f,y,278f,46f,18f,0xffffffff.toInt())
            }
            // One reticle at the centre of the stereo image is reproduced at the
            // optical centre of each eye by the SBS draw pass.
            paint.color=0xccffffff.toInt();paint.style=Paint.Style.STROKE;paint.strokeWidth=3f
            c.drawCircle(if(p.options.isNotEmpty()||focus==-4||focus==-2)cursorX else 512f,if(p.options.isNotEmpty()||focus==-4||focus==-2)cursorY else 256f,12f,paint)
            c.drawLine(475f,256f,493f,256f,paint);c.drawLine(531f,256f,549f,256f,paint)
            c.drawLine(512f,219f,512f,237f,paint);c.drawLine(512f,275f,512f,293f,paint)
            paint.color=0xff65ebbb.toInt();paint.strokeWidth=7f
            val rx=if(p.options.isNotEmpty()||focus==-4||focus==-2)cursorX else 512f;val ry=if(p.options.isNotEmpty()||focus==-4||focus==-2)cursorY else 256f
            c.drawArc(rx-18f,ry-18f,rx+18f,ry+18f,-90f,360f*progress,false,paint)
            paint.style=Paint.Style.FILL
            c.drawCircle(512f,256f,4f,paint)
        }else{
            c.drawColor(0xff071522.toInt())
            drawText(c,paint,p.title,512f,10f,970f,104f,30f,p.color)
            if(p.subtitle.isNotBlank())drawText(c,paint,p.subtitle,480f,116f,760f,35f,18f,0xffa8c5d5.toInt())
            if(p.replay!=null){
                paint.color=if(focus==-2)0xff286c83.toInt() else 0xff183c50.toInt()
                c.drawRoundRect(800f,116f,984f,152f,8f,8f,paint)
                if(focus==-2){
                    paint.color=0xff50eaff.toInt();paint.style=Paint.Style.STROKE;paint.strokeWidth=2f
                    c.drawRoundRect(801f,117f,983f,151f,8f,8f,paint);paint.style=Paint.Style.FILL
                }
                drawText(c,paint,"Повторить аудио",892f,117f,176f,34f,15f,0xffffffff.toInt())
            }
            if(p.skip!=null){
                paint.color=if(focus==-4)0xff286c83.toInt() else 0xff183c50.toInt()
                c.drawRoundRect(40f,116f,220f,152f,8f,8f,paint)
                drawText(c,paint,"Пропустить",130f,116f,170f,36f,16f,0xffffffff.toInt())
            }
            if(p.progress>=0f){
                paint.color=0xff244253.toInt();c.drawRoundRect(40f,157f,984f,164f,4f,4f,paint)
                paint.color=0xff50eaff.toInt();c.drawRoundRect(40f,157f,40f+944f*p.progress.coerceIn(0f,1f),164f,4f,4f,paint)
            }
            p.options.forEachIndexed{i,value->
                val x=if(i%2==0)24f else 524f
                val y=174f+(i/2)*76f
                paint.color=if(i==focus)0xff286c83.toInt() else 0xff183c50.toInt()
                c.drawRoundRect(x,y,x+476f,y+64f,12f,12f,paint)
                if(i==focus){
                    paint.color=0xff50eaff.toInt();paint.style=Paint.Style.STROKE;paint.strokeWidth=3f
                    c.drawRoundRect(x+1f,y+1f,x+475f,y+63f,12f,12f,paint);paint.style=Paint.Style.FILL
                }
                drawText(c,paint,value,x+238f,y+2,454f,60f,23f,0xffffffff.toInt())
            }
            if(p.options.isNotEmpty()){
                paint.color=0xffffffff.toInt();paint.style=Paint.Style.STROKE;paint.strokeWidth=4f
                c.drawCircle(cursorX,cursorY,15f,paint)
                paint.color=0xff65ebbb.toInt()
                c.drawArc(cursorX-20,cursorY-20,cursorX+20,cursorY+20,-90f,360f*progress,false,paint)
                paint.style=Paint.Style.FILL
            }
        }
        G.glActiveTexture(G.GL_TEXTURE0)
        G.glBindTexture(G.GL_TEXTURE_2D,texture)
        GLUtils.texImage2D(G.GL_TEXTURE_2D,0,bitmap,0)
        bitmap.recycle()
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_MIN_FILTER,G.GL_LINEAR)
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_MAG_FILTER,G.GL_LINEAR)
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_WRAP_S,G.GL_CLAMP_TO_EDGE)
        G.glTexParameteri(G.GL_TEXTURE_2D,G.GL_TEXTURE_WRAP_T,G.GL_CLAMP_TO_EDGE)
    }

    fun draw(width:Int,height:Int,yaw:Float,pitch:Float){
        val p=page?:return
        if(!init())return
        if(refresh(p,yaw,pitch))renderBitmap(p)
        G.glDisable(G.GL_DEPTH_TEST)
        G.glDisable(G.GL_SCISSOR_TEST)
        if(p.overlay){
            G.glEnable(G.GL_BLEND)
            G.glBlendFunc(G.GL_ONE,G.GL_ONE_MINUS_SRC_ALPHA)
        }else G.glDisable(G.GL_BLEND)
        G.glUseProgram(program)
        G.glActiveTexture(G.GL_TEXTURE0)
        G.glBindTexture(G.GL_TEXTURE_2D,texture)
        G.glBindBuffer(G.GL_ARRAY_BUFFER,0)
        val pos=G.glGetAttribLocation(program,"position")
        quad.position(0)
        G.glVertexAttribPointer(pos,2,G.GL_FLOAT,false,0,quad)
        G.glEnableVertexAttribArray(pos)
        fun u(n:String)=G.glGetUniformLocation(program,n)
        G.glUniform1i(u("image"),0)
        G.glUniform1f(u("angle"),0f)
        for(eye in 0..1){
            val x=eye*width/2
            val ew=(eye+1)*width/2-x
            G.glViewport(x,0,ew,height)
            val sy=minOf(.8f,.9f*ew/height)
            G.glUniform2f(u("size"),sy*2f*height/ew,sy)
            G.glUniform1f(u("shift"),if(eye==0).012f else -.012f)
            G.glDrawArrays(G.GL_TRIANGLES,0,6)
        }
        G.glDisableVertexAttribArray(pos)
        if(p.overlay)G.glDisable(G.GL_BLEND)
    }
}
