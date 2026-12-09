package ru.specdpo.minivr

import android.media.MediaPlayer
import org.json.JSONObject
import java.net.URL
import java.net.HttpURLConnection
import java.io.File

class StudentSession(baseUrl: String) {
    private val base = URL(baseUrl.trimEnd('/') + "/")
    @Volatile private var cookie = ""
    @Volatile private var csrf = ""
    init { require(base.protocol == "https") }
    class Failure(val code: Int, message: String): Exception(message)
    private fun connect(path: String): HttpURLConnection {
        val target = URL(base, path)
        require(target.protocol == "https" && target.host == base.host && target.port == base.port)
        return (target.openConnection() as HttpURLConnection).apply {
            connectTimeout = 8000; readTimeout = 10000; instanceFollowRedirects = false
            useCaches = false
            if(cookie.isNotEmpty()) setRequestProperty("Cookie",cookie)
        }
    }
    private fun json(path: String, body: JSONObject? = null): JSONObject {
        val c=connect(path)
        try {
            if(body!=null){
                c.requestMethod="POST";c.doOutput=true
                c.setRequestProperty("Content-Type","application/json")
                c.setRequestProperty("X-CSRF-Token",csrf)
                c.outputStream.use{it.write(body.toString().toByteArray(Charsets.UTF_8))}
            }
            val code=c.responseCode
            c.headerFields.entries.filter{it.key?.equals("Set-Cookie",true)==true}.flatMap{it.value.orEmpty()}.forEach{
                val value=it.substringBefore(';')
                if(value.startsWith("PHPSESSID=")) cookie=value
            }
            val raw=(if(code in 200..299)c.inputStream else c.errorStream)?.bufferedReader()?.use{it.readText()}.orEmpty()
            val data=runCatching{JSONObject(raw)}.getOrDefault(JSONObject())
            if(code !in 200..299)throw Failure(code,data.optString("error","HTTP $code"))
            return data
        }finally{c.disconnect()}
    }
    fun login(user:String,password:String):JSONObject {
        cookie="";csrf=""
        return json("api/student.php?action=login",JSONObject().put("username",user).put("password",password)).also{csrf=it.getString("csrf")}
    }
    fun groups()=json("api/student.php?action=groups")
    fun poll(group:Int)=json("api/group-lesson.php?group=$group")
    fun logout(){try{json("api/student.php?action=logout",JSONObject())}finally{cookie="";csrf=""}}
    fun downloadVoice(group:Int,id:Long,dir:File):File {
        val c=connect("api/classroom-voice.php?group=$group&id=$id")
        var file:File?=null
        try {
            if(c.responseCode!=200)throw Failure(c.responseCode,"Голосовое сообщение недоступно")
            val suffix=when(c.contentType?.substringBefore(';')){"audio/mp4"->".m4a";"audio/ogg"->".ogg";"audio/webm"->".webm";else->error("Неизвестный формат звука")}
            val target=File.createTempFile("teacher-voice-",suffix,dir);file=target
            c.inputStream.use{input->target.outputStream().use{out->
                val buffer=ByteArray(8192);var total=0
                while(true){val n=input.read(buffer);if(n<0)break;total+=n;require(total<=1048576);out.write(buffer,0,n)}
            }}
            return target
        }catch(e:Exception){file?.delete();throw e}finally{c.disconnect()}
    }
}
