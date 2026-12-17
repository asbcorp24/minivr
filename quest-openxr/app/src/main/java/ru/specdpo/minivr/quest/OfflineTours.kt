package ru.specdpo.minivr.quest

import java.io.File
import org.json.JSONObject
import org.json.JSONArray

/** Only explicitly saved, complete snapshots are offered for offline viewing. */
class OfflineTours(private val root:File,private val media:NativeMediaCache){
    data class Entry(val id:Int,val title:String,val scenes:Int,val resources:List<String>,val bytes:Long,val complete:Boolean,val categoryTitle:String="")
    init{root.mkdirs()}
    private fun manifest(id:Int)=File(root,"$id.json")
    @Synchronized fun snapshot(id:Int):JSONObject?=runCatching{JSONObject(manifest(id).readText()).getJSONObject("tourData")}.getOrNull()
    @Synchronized fun entries():List<Entry> = root.listFiles{f->f.extension=="json"}.orEmpty().mapNotNull{f->
        runCatching{
            val data=JSONObject(f.readText());val paths=data.getJSONArray("resources")
            val urls=(0 until paths.length()).map{paths.getString(it)}
            val tour=data.getJSONObject("tourData")
            val files=urls.map{media.file(it)}
            Entry(data.getInt("id"),tour.getJSONObject("tour").optString("title"),tour.getJSONArray("scenes").length(),urls,
                files.sumOf{if(it.isFile)it.length() else 0L},files.all{it.isFile&&it.length()>0},tour.getJSONObject("tour").optString("category_title",""))
        }.getOrNull()
    }.sortedBy{it.title.lowercase()}
    @Synchronized fun retain(){media.retainOffline(entries().flatMap{it.resources})}
    fun save(id:Int,data:JSONObject,urls:List<String>,cancelled:()->Boolean,progress:(Int,Int)->Unit){
        require(id>0&&data.getJSONArray("scenes").length()>0)
        val distinct=urls.distinct();require(distinct.isNotEmpty())
        media.retainDownload(distinct)
        try{
            distinct.forEachIndexed{i,url->
                if(cancelled())throw java.io.InterruptedIOException("Загрузка отменена")
                media.download(url,cancelled);progress(i+1,distinct.size)
            }
            synchronized(this){
                if(cancelled())throw java.io.InterruptedIOException("Загрузка отменена")
                check(distinct.all{media.file(it).let{f->f.isFile&&f.length()>0}})
                val value=JSONObject().put("id",id).put("tourData",data).put("resources",JSONArray(distinct))
                val tmp=File.createTempFile("offline-",".part",root)
                try{tmp.writeText(value.toString());check(tmp.renameTo(manifest(id)))}finally{tmp.delete()}
                retain()
            }
        }finally{media.retainDownload(emptyList());media.trim()}
    }
    @Synchronized fun remove(id:Int){
        val old=entries().firstOrNull{it.id==id}?:return
        check(manifest(id).delete())
        retain()
        media.removeUnretained(old.resources)
    }
}
