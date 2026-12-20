package ru.specdpo.minivr.quest

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import org.json.JSONObject
import java.net.URL
import java.net.HttpURLConnection
import java.io.File

class StudentSession(baseUrl: String, private val context:Context) {
    private val base = URL(baseUrl.trimEnd('/') + "/")
    private val prefs=context.getSharedPreferences(if(LocalServer.normalize(baseUrl)=="https://vr.specdpo.ru")"student_session" else "student_session_"+LocalServer.scope(baseUrl),Context.MODE_PRIVATE)
    private val alias="minivr.student.token.v1"
    private fun key():SecretKey {
        val ks=KeyStore.getInstance("AndroidKeyStore").apply{load(null)}
        (ks.getKey(alias,null) as? SecretKey)?.let{return it}
        return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore").apply{
            init(KeyGenParameterSpec.Builder(alias,KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build())
        }.generateKey()
    }
    private fun restoreToken():String=runCatching{
        val raw=Base64.decode(prefs.getString("token",""),Base64.NO_WRAP)
        require(raw.size>12)
        val c=Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE,key(),GCMParameterSpec(128,raw.copyOfRange(0,12)))
        String(c.doFinal(raw.copyOfRange(12,raw.size)),Charsets.UTF_8).also{require(it.matches(Regex("[a-f0-9]{64}")))}
    }.getOrDefault("")
    @Volatile private var token=restoreToken()
    fun hasLogin()=token.isNotEmpty()
    private fun save(value:String){
        require(value.matches(Regex("[a-f0-9]{64}")))
        val c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.ENCRYPT_MODE,key())
        val raw=c.iv+c.doFinal(value.toByteArray(Charsets.UTF_8))
        check(prefs.edit().putString("token",Base64.encodeToString(raw,Base64.NO_WRAP)).commit())
        token=value
    }
    fun forget(){token="";prefs.edit().remove("token").commit()}
    val localMode=LocalServer.local(base.toString())
    init { require(LocalServer.allowed(base)) }
    class Failure(val code: Int, message: String, val reason:String=""): Exception(message) {
        val sessionInvalid get()=code==401&&reason=="session_invalid"
    }
    private fun connect(path: String): HttpURLConnection {
        val target = URL(base, path)
        require(LocalServer.allowed(target)&&LocalServer.sameOrigin(base,target))
        return (target.openConnection() as HttpURLConnection).apply {
            connectTimeout = 8000; readTimeout = 10000; instanceFollowRedirects = false
            useCaches = false
            if(token.isNotEmpty()) {
                setRequestProperty("Authorization","Bearer "+token)
                setRequestProperty("X-MiniVR-Authorization","Bearer "+token)
            }
        }
    }
    private fun json(path: String, body: JSONObject? = null): JSONObject {
        val c=connect(path)
        try {
            if(body!=null){
                c.requestMethod="POST";c.doOutput=true
                c.setRequestProperty("Content-Type","application/json")
                c.outputStream.use{it.write(body.toString().toByteArray(Charsets.UTF_8))}
            }
            val code=c.responseCode
            val raw=(if(code in 200..299)c.inputStream else c.errorStream)?.bufferedReader()?.use{it.readText()}.orEmpty()
            val data=runCatching{JSONObject(raw)}.getOrDefault(JSONObject())
            if(code !in 200..299)throw Failure(code,data.optString("error","HTTP $code"),data.optString("code"))
            return data
        }finally{c.disconnect()}
    }
    fun login(user:String,password:String):JSONObject {
        return json("api/student.php?action=login",JSONObject().put("username",user).put("password",password)).also{save(it.getString("token"))}
    }
    fun localLogin():JSONObject {
        require(localMode)
        return json("api/student.php?action=local",JSONObject().put("device",LocalServer.device(context,base.toString()))).also{save(it.getString("token"))}
    }
    fun groups()=json("api/student.php?action=groups")
    fun poll(group:Int)=json("api/group-lesson.php?group=$group")
    fun educationItems(group:Int,tour:Int)=json("api/education.php?action=items&group=$group&tour=$tour")
    fun educationAnswer(group:Int,tour:Int,lesson:String,item:Int,answer:Int)=json("api/education.php?action=answer&group=$group&tour=$tour",JSONObject().put("lesson",lesson).put("item",item).put("answer",answer))
    fun educationFindAnswer(group:Int,tour:Int,lesson:String,item:Int,yaw:Float,pitch:Float)=json("api/education.php?action=answer&group=$group&tour=$tour",JSONObject().put("lesson",lesson).put("item",item).put("yaw",yaw.toDouble()).put("pitch",pitch.toDouble()))
    fun educationGaze(group:Int,tour:Int,lesson:String,scene:Int,yaw:Float,pitch:Float)=json("api/education.php?action=gaze&group=$group&tour=$tour",JSONObject().put("lesson",lesson).put("scene",scene).put("yaw",yaw.toDouble()).put("pitch",pitch.toDouble()))

    fun logout(){try{json("api/student.php?action=logout",JSONObject())}finally{forget()}}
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
