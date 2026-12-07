package ru.specdpo.minivr.quest

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.SecureRandom
import java.util.concurrent.Executors

/** Native editor only: an admin pairs the device in the web dashboard. */
object QuestDepthEditor {
    private const val BASE="https://vr.specdpo.ru/api/quest-depth-editor.php"
    private lateinit var key:String
    private val worker=Executors.newSingleThreadExecutor()
    @Volatile var status="Откройте раздел Quest — глубина в админке"
    @Volatile var panel=false
    @Volatile var radius=4f
    @Volatile var strength=50
    @Volatile var mode=1
    @Volatile var dirty=false
    @Volatile var title=""
    @Volatile var ready=false
    @Volatile var saving=false
    @Volatile var saveResult=0
    @Volatile var revision=0
    private var activeId=0
    private var activeImage=""
    private var expected=""
    @Synchronized fun init(context:Context) {
        if(::key.isInitialized)return
        val prefs=context.getSharedPreferences("depth-editor-private",Context.MODE_PRIVATE)
        key=prefs.getString("device_key",null)?:ByteArray(16).also{SecureRandom().nextBytes(it)}.joinToString(""){"%02x".format(it.toInt() and 255)}
        prefs.edit().putString("device_key",key).apply()
    }
    fun displayKey():String=if(::key.isInitialized)key.chunked(8).joinToString(" - ") else "..."
    private fun request(action:String,body:ByteArray?=null,boundary:String=""):JSONObject {
        check(::key.isInitialized){"Редактор не инициализирован"}
        val c=(URL("$BASE?action=$action").openConnection() as HttpURLConnection).apply {
            connectTimeout=15000;readTimeout=60000;instanceFollowRedirects=false
            setRequestProperty("X-MiniVR-Editor-Key",key)
            setRequestProperty("Accept","application/json")
            useCaches=false
            if(body!=null){requestMethod="POST";doOutput=true;setRequestProperty("Content-Type","multipart/form-data; boundary=$boundary");setFixedLengthStreamingMode(body.size)}
        }
        try {
            if(body!=null)c.outputStream.use{it.write(body)}
            val code=c.responseCode
            val input=if(code in 200..299)c.inputStream else c.errorStream
            val data=input?.use{JSONObject(it.bufferedReader(Charsets.UTF_8).readText())}?:JSONObject()
            check(code in 200..299){data.optString("error","HTTP $code")}
            return data
        } finally{c.disconnect()}
    }
    fun catalog():JSONObject=request("catalog")
    fun detail(id:Int):JSONObject=request("panorama&id=$id").getJSONObject("panorama")
    @Synchronized fun setScene(scene:JSONObject) {
        activeId=scene.optInt("id");activeImage=scene.optString("image")
        expected=scene.optJSONObject("effects")?.optString("parallaxDepth").orEmpty()
        title=scene.optString("title");ready=false;dirty=false;saveResult=0;panel=false
        status="Загрузка карты глубины…";revision++
    }
    fun markReady(value:Boolean){ready=value;status=if(value)"Карта готова. B — инструменты" else "Нет пригодной карты глубины";revision++}
    fun ui(newRadius:Float,newStrength:Int,newMode:Int,newDirty:Boolean,newPanel:Boolean) {
        if(radius!=newRadius||strength!=newStrength||mode!=newMode||dirty!=newDirty||panel!=newPanel){
            radius=newRadius;strength=newStrength;mode=newMode;dirty=newDirty;panel=newPanel;revision++
        }
    }
    @Synchronized fun save(width:Int,height:Int,depth:ByteArray):Boolean {
        if(saving||!ready||activeId<=0||expected.isBlank()||width!=height*2||width !in 128..2048||depth.size!=width*height)return false
        val id=activeId;val image=activeImage;val old=expected
        saving=true;saveResult=0;status="Сохранение и архивирование…";revision++
        worker.execute {
            try {
                val bitmap=Bitmap.createBitmap(width,height,Bitmap.Config.ARGB_8888)
                val rgb=IntArray(depth.size){i->val v=depth[i].toInt() and 255;Color.rgb(v,v,v)}
                val png=try{bitmap.setPixels(rgb,0,width,0,0,width,height);ByteArrayOutputStream().also{check(bitmap.compress(Bitmap.CompressFormat.PNG,100,it))}.toByteArray()}finally{bitmap.recycle()}
                val boundary="minivr"+java.util.UUID.randomUUID().toString().replace("-","")
                val out=ByteArrayOutputStream()
                fun write(s:String){out.write(s.toByteArray(Charsets.UTF_8))}
                for((name,value) in listOf("expected" to old,"image" to image)){
                    write("--$boundary\r\nContent-Disposition: form-data; name=\"$name\"\r\n\r\n$value\r\n")
                }
                write("--$boundary\r\nContent-Disposition: form-data; name=\"depth\"; filename=\"depth.png\"\r\nContent-Type: image/png\r\n\r\n")
                out.write(png);write("\r\n--$boundary--\r\n")
                val response=request("save&id=$id",out.toByteArray(),boundary)
                check(response.optBoolean("ok")){response.optString("error","Ошибка сохранения")}
                synchronized(this){expected=response.getString("url");dirty=false;saveResult=1;status="Сохранено. Предыдущая карта в архиве."}
            }catch(e:Exception){saveResult=-1;status="Ошибка: "+(e.message?:"сохранение не удалось")}
            finally{saving=false;revision++}
        }
        return true
    }
    fun makePanel():Bitmap {
        val image=Bitmap.createBitmap(2048,1024,Bitmap.Config.ARGB_8888)
        val c=Canvas(image);c.scale(2f,2f)
        val p=Paint(Paint.ANTI_ALIAS_FLAG)
        fun rect(x:Float,y:Float,w:Float,h:Float,col:Int){p.color=col;c.drawRoundRect(RectF(x,y,x+w,y+h),8f,8f,p)}
        fun text(s:String,x:Float,y:Float,size:Float=23f,color:Int=Color.WHITE,max:Float=970f){p.color=color;p.textSize=size;val n=p.breakText(s,true,max,null);c.drawText(if(n<s.length)s.take((n-1).coerceAtLeast(0))+"…" else s,x,y,p)}
        val dark=Color.rgb(16,43,56);val blue=Color.rgb(25,104,118);val cyan=Color.rgb(91,224,234)
        rect(0f,0f,1024f,512f,Color.rgb(5,17,26))
        text("РЕДАКТОР ГЛУБИНЫ",22f,36f,29f,cyan)
        text(title,22f,73f,24f);text(if(dirty)"Есть несохранённые изменения" else "Нет несохранённых изменений",22f,108f,19f,cyan)
        val names=listOf("Вытянуть","Вдавить","Радиус −","Радиус +","Сила −","Сила +","Отменить","Повторить","Сохранить","Сбросить","Каталог","К кисти")
        for((i,label) in names.withIndex()){
            val x=22f+(i%4)*248f;val y=130f+(i/4)*86f
            rect(x,y,232f,72f,if(i==0&&mode>0||i==1&&mode<0)blue else dark)
            text(label,x+13,y+44f,23f,Color.WHITE,207f)
        }
        text("Радиус: %.1f°   Сила: %d%%".format(radius,strength),22f,420f,25f,cyan)
        text(status,22f,458f,20f,Color.WHITE)
        text("Триггер — кисть; B — инструменты; левый стик — перемещение",22f,490f,18f,cyan)
        return image
    }
}
