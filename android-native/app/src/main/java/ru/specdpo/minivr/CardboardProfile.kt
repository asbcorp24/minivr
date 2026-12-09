package ru.specdpo.minivr

import android.content.Context
import android.net.Uri
import android.util.Base64
import org.json.JSONArray
import org.json.JSONObject
import java.nio.ByteBuffer
import java.nio.ByteOrder

data class CardboardProfile(val name:String="Без коррекции", val lensMm:Float=64f,
    val screenMm:Float=40f,val fov:Float=75f,val k1:Float=0f,val k2:Float=0f,
    val scale:Float=1f,val shiftX:Float=0f,val shiftY:Float=0f,val physical:Boolean=false) {
    fun json()=JSONObject().put("name",name).put("lensMm",lensMm.toDouble()).put("screenMm",screenMm.toDouble())
        .put("fov",fov.toDouble()).put("k1",k1.toDouble()).put("k2",k2.toDouble())
        .put("scale",scale.toDouble()).put("shiftX",shiftX.toDouble()).put("shiftY",shiftY.toDouble()).put("physical",physical)
    companion object {
        fun fromJson(j:JSONObject)=CardboardProfile(j.getString("name"),j.getDouble("lensMm").toFloat(),
            j.getDouble("screenMm").toFloat(),j.getDouble("fov").toFloat(),j.getDouble("k1").toFloat(),
            j.getDouble("k2").toFloat(),j.optDouble("scale",1.0).toFloat(),j.optDouble("shiftX",0.0).toFloat(),
            j.optDouble("shiftY",0.0).toFloat(),j.optBoolean("physical"))
        // Decode the public Cardboard DeviceParams protobuf wire format.
        fun parseQr(url:String):CardboardProfile {
            val uri=Uri.parse(url)
            require(uri.scheme=="https"||uri.scheme=="http"){"Нужна ссылка профиля Cardboard"}
            val d=uri.getQueryParameter("p")?:error("QR содержит короткую ссылку. Нужна полная ссылка Cardboard с параметром p.")
            require(d.length in 1..16384)
            val bytes=Base64.decode(d,Base64.URL_SAFE or Base64.NO_WRAP)
            val b=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            fun varint():Int {var result=0;for(i in 0..4){val v=b.get().toInt() and 255;result=result or ((v and 127) shl (7*i));if((v and 128)==0)return result};error("Некорректный QR")}
            var vendor="";var model="";var distance=0f;var separation=0f
            val angles=mutableListOf<Float>();val coefficients=mutableListOf<Float>()
            while(b.hasRemaining()){
                val tag=varint();val field=tag ushr 3
                require(field>0)
                when(tag and 7){
                    0 -> {varint()}
                    1 -> {b.long}
                    2 -> {val n=varint();require(n>=0&&n<=b.remaining());val end=b.position()+n
                        when(field){
                            1,2 -> {val raw=ByteArray(n);b.get(raw);if(field==1)vendor=raw.toString(Charsets.UTF_8) else model=raw.toString(Charsets.UTF_8)}
                            5,7 -> {require(n%4==0);val list=if(field==5)angles else coefficients;while(b.position()<end)list.add(b.float)}
                            else -> b.position(end)
                        }}
                    5 -> {val f=b.float;when(field){3->distance=f;4->separation=f;5->angles.add(f);7->coefficients.add(f)}}
                    else -> error("Неподдерживаемый формат QR")
                }
            }
            require(distance in 0.015f..0.1f && separation in 0.035f..0.095f && angles.size==4 && angles.all{it in 5f..89f} && coefficients.size>=2 && coefficients.all{it.isFinite()&&kotlin.math.abs(it)<=10f}){"Неверные параметры оптики"}
            return CardboardProfile(listOf(vendor,model).filter{it.isNotBlank()}.joinToString(" ").take(100).ifBlank{"Cardboard QR"},
                separation*1000f,distance*1000f,(angles[2]+angles[3]).coerceIn(40f,150f),coefficients[0],coefficients[1],physical=true)
        }
    }
}

class CardboardProfiles(context:Context) {
    private val prefs=context.getSharedPreferences("cardboard_profiles",Context.MODE_PRIVATE)
    fun all():List<CardboardProfile> = runCatching {
        val a=JSONArray(prefs.getString("profiles","[]"));(0 until a.length()).map{CardboardProfile.fromJson(a.getJSONObject(it))}
    }.getOrDefault(emptyList())
    fun active():CardboardProfile=runCatching {CardboardProfile.fromJson(JSONObject(prefs.getString("active","{}")!!))}.getOrDefault(CardboardProfile())
    fun select(p:CardboardProfile){prefs.edit().putString("active",p.json().toString()).apply()}
    fun save(p:CardboardProfile){val list=all().filter{it.name!=p.name}+p;val a=JSONArray();list.forEach{a.put(it.json())};prefs.edit().putString("profiles",a.toString()).putString("active",p.json().toString()).apply()}
}
