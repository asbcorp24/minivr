package ru.specdpo.minivr.quest

import java.io.File
import java.net.URL
import java.net.HttpURLConnection
import java.security.MessageDigest

/** Shared cache policy: atomic writes, serialized misses, LRU with active-tour protection. */
class NativeMediaCache(private val root:File, private val budget:()->Long) {
    companion object {
        const val DEFAULT_LIMIT=5L*1024*1024*1024
        fun digest(value:String)=MessageDigest.getInstance("SHA-256").digest(value.toByteArray(Charsets.UTF_8)).joinToString(""){"%02x".format(it)}
    }
    private val locks=Array(32){Any()}
    @Volatile private var pinned:Set<String> = emptySet()
    @Volatile private var offline:Set<String> = emptySet()
    @Volatile private var downloading:Set<String> = emptySet()
    fun retainOffline(urls:Collection<String>){offline=urls.map{digest(it)}.toSet()}
    fun retainDownload(urls:Collection<String>){downloading=urls.map{digest(it)}.toSet()}
    private fun protected(key:String)=key in pinned||key in offline||key in downloading||key in busy
    fun removeUnretained(urls:Collection<String>)=synchronized(maintenance){for(url in urls){val key=digest(url);if(!protected(key))file(url).delete()}}
    private val busy=java.util.concurrent.ConcurrentHashMap.newKeySet<String>()
    private val maintenance=Any()
    fun pin(urls:Collection<String>){pinned=urls.map{digest(it)}.toSet()}
    fun file(url:String):File=File(root,digest(url)+".media")
    fun cached(url:String):File?=file(url).takeIf{it.isFile&&it.length()>0}?.also{it.setLastModified(System.currentTimeMillis())}
    fun get(url:String,fetch:(File)->Unit):File {
        val key=digest(url);val target=file(url)
        synchronized(locks[(key.hashCode() and Int.MAX_VALUE)%locks.size]){
            cached(url)?.let{return it}
            root.mkdirs();busy.add(key)
            try{
                val tmp=File.createTempFile("media-",".part",root)
                try{
                    fetch(tmp);require(tmp.length()>0){"Empty media"}
                    check(tmp.renameTo(target)){"Cannot cache media"}
                    target.setLastModified(System.currentTimeMillis())
                }finally{tmp.delete()}
                trim()
                return target
            }finally{busy.remove(key)}
        }
    }
    fun bytes():Long=root.listFiles()?.filter{it.isFile&&it.extension=="media"}?.sumOf{it.length()}?:0
    fun trim(clear:Boolean=false)=synchronized(maintenance){
        val files=root.listFiles()?.filter{it.isFile&&it.extension=="media"}?.sortedBy{it.lastModified()}?:emptyList()
        var size=files.sumOf{it.length()}
        val limit=budget().coerceAtLeast(0)
        for(f in files){
            if(!clear&&(limit==0L||size<=limit))break
            if(protected(f.nameWithoutExtension)||System.currentTimeMillis()-f.lastModified()<30000)continue
            val n=f.length();if(f.delete())size-=n
        }
    }
    fun download(url:String, cancelled:()->Boolean={false}):File=get(url){tmp->
        require(!cancelled()){"Cancelled"}
        val target=URL(url);require(LocalServer.allowed(target))
        val c=target.openConnection() as HttpURLConnection
        c.connectTimeout=10000;c.readTimeout=20000;c.instanceFollowRedirects=false
        try{
            check(c.responseCode==200){"HTTP ${c.responseCode}"}
            c.inputStream.use{input->tmp.outputStream().use{out->
                val buffer=ByteArray(65536);var total=0L
                while(true){if(cancelled()||Thread.currentThread().isInterrupted)throw java.io.InterruptedIOException("Cancelled")
                    val n=input.read(buffer);if(n<0)break;total+=n;require(total<=120L*1024*1024){"Media too large"};out.write(buffer,0,n)}
            }}
        }finally{c.disconnect()}
    }
}
