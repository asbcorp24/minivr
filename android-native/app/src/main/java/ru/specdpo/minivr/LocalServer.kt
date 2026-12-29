package ru.specdpo.minivr
import android.content.Context
import java.net.URL
import java.security.MessageDigest
import java.security.SecureRandom

internal object LocalServer {
    fun privateIp(host:String):Boolean {
        val p=host.split('.')
        if(p.size!=4||p.any{it.isEmpty()||it.length>3||it.any{c->c !in '0'..'9'}})return false
        val a=p.map{it.toIntOrNull()?:return false}
        if(a.any{it !in 0..255})return false
        return a[0]==10||a[0]==172&&a[1] in 16..31||a[0]==192&&a[1]==168||a[0]==127
    }
    private fun localHost(host:String):Boolean =
        privateIp(host)||host.lowercase(java.util.Locale.ROOT).matches(Regex("[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.local"))
    fun normalize(raw:String):String {
        val input=raw.trim()
        val u=URL(if(input.contains("://"))input else "http://"+input)
        require(u.userInfo==null&&u.query==null&&u.ref==null&&u.path.trim('/').isEmpty()&&u.host.isNotEmpty()&&(u.port==-1||u.port in 1..65535))
        require(u.protocol=="https"||u.protocol=="http"&&localHost(u.host)){"HTTP разрешён только для локального IPv4 или имени .local"}
        return u.protocol+"://"+u.host+(if(u.port==-1)"" else ":"+u.port)
    }
    fun allowed(url:URL)=url.userInfo==null&&(url.protocol=="https"||url.protocol=="http"&&localHost(url.host))
    fun sameOrigin(a:URL,b:URL)=a.protocol==b.protocol&&a.host.equals(b.host,true)&&(if(a.port<0)a.defaultPort else a.port)==(if(b.port<0)b.defaultPort else b.port)
    fun local(base:String)=localHost(URL(base).host)
    fun scope(base:String)=MessageDigest.getInstance("SHA-256").digest(normalize(base).toByteArray()).joinToString(""){"%02x".format(it)}
    fun base(context:Context)=context.getSharedPreferences("minivr_server",Context.MODE_PRIVATE).getString("url",BuildConfig.API_BASE)?:BuildConfig.API_BASE
    @Synchronized fun device(context:Context,base:String):String {
        val prefs=context.getSharedPreferences("minivr_local_devices",Context.MODE_PRIVATE)
        val key=scope(base)
        prefs.getString(key,null)?.takeIf{it.matches(Regex("[a-f0-9]{64}"))}?.let{return it}
        val bytes=ByteArray(32).also{SecureRandom().nextBytes(it)}
        val value=bytes.joinToString(""){"%02x".format(it)}
        check(prefs.edit().putString(key,value).commit());return value
    }
    fun save(context:Context,raw:String){check(context.getSharedPreferences("minivr_server",Context.MODE_PRIVATE).edit().putString("url",normalize(raw)).commit())}
}
