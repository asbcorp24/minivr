package ru.specdpo.minivr.quest

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.ConcurrentHashMap

/**
 * Small HTTPS bridge used by the native OpenXR renderer.
 * It deliberately reads only published entries returned by the existing MiniVR mobile API.
 */
object QuestBridge {
    @JvmStatic fun editorEnabled(context:Context):Boolean {cache(context);if(BuildConfig.DEPTH_EDITOR)QuestDepthEditor.init(context) else QuestClassroom.init(context);return BuildConfig.DEPTH_EDITOR}
    @JvmStatic fun editorUI(radius:Float,strength:Int,mode:Int,dirty:Boolean,panel:Boolean){if(BuildConfig.DEPTH_EDITOR)QuestDepthEditor.ui(radius,strength,mode,dirty,panel)}
    @JvmStatic fun editorReady(ready:Boolean){if(BuildConfig.DEPTH_EDITOR)QuestDepthEditor.markReady(ready)}
    @JvmStatic fun editorSave(w:Int,h:Int,pixels:ByteArray):Boolean=BuildConfig.DEPTH_EDITOR&&QuestDepthEditor.save(w,h,pixels)
    @JvmStatic fun editorSaveState():Int=if(!BuildConfig.DEPTH_EDITOR)0 else if(QuestDepthEditor.saving)0 else QuestDepthEditor.saveResult

    @Volatile private var BASE = BuildConfig.API_BASE.trimEnd('/')+"/"
    private fun serverRoot(app:Context)=if(BASE.trimEnd('/')==BuildConfig.API_BASE)app.filesDir else File(app.filesDir,"servers/"+LocalServer.scope(BASE))
    private fun allowedMedia(url:URL)=LocalServer.allowed(url)&&(!LocalServer.local(BASE)||LocalServer.sameOrigin(URL(BASE),url))
    @Volatile private var disk:NativeMediaCache?=null
    private lateinit var offlineTours:OfflineTours
    @Volatile private var offlinePlayback=false
    @Volatile private var offlineOnly=false
    @Volatile private var selectedTourCategoryId=-2 // -2 all, -1 uncategorized, positive category id
    private val offlineWorker=java.util.concurrent.Executors.newSingleThreadExecutor()
    private val offlineBusy=java.util.concurrent.atomic.AtomicBoolean(false)
    @Volatile private var appContext:Context?=null
    private val preloadWorker=java.util.concurrent.Executors.newSingleThreadExecutor()
    private val preloadEpoch=java.util.concurrent.atomic.AtomicInteger()
    @Volatile private var preloadKey=""
    @Volatile private var preloadStatus=""
    @Synchronized private fun cache(context:Context):NativeMediaCache{
        disk?.let{return it}
        val app=context.applicationContext;appContext=app
        if(!BuildConfig.DEPTH_EDITOR)BASE=LocalServer.base(app).trimEnd('/')+"/"
        val prefs=app.getSharedPreferences("media_cache",Context.MODE_PRIVATE)
        return NativeMediaCache(File(serverRoot(app),"minivr-media")){prefs.getLong("limit",NativeMediaCache.DEFAULT_LIMIT)}.also{offlineTours=OfflineTours(File(serverRoot(app),"offline-tours"),it);offlineTours.retain();disk=it}
    }
    private fun cachedFile(context:Context,path:String):File {
        val url=URL(URL(BASE),path).toString()
        val c=cache(context)
        return if(offlinePlayback)c.cached(url)?:error("Ресурс не скачан") else c.get(url){it.writeBytes(get(URL(url)))}
    }
    private fun prefetchTour(context:Context,index:Int,scene:Int){
        if(BuildConfig.DEPTH_EDITOR||offlinePlayback)return
        val id=tourIds().getOrNull(index)?:return
        val key="$id"
        if(preloadKey==key)return
        preloadKey=key;val epoch=preloadEpoch.incrementAndGet()
        preloadWorker.execute{
            val cancelled={epoch!=preloadEpoch.get()||Thread.currentThread().isInterrupted}
            try{
                if(cancelled())return@execute
                val data=tourJson(id)
                val rows=data.optJSONArray("scenes")?:return@execute
                val order=(0 until rows.length()).mapNotNull{tourScene(index,scene+it)?.second}
                val resources=order.map{row->
                    val paths=mutableListOf<String>()
                    val manifest=row.optString("tiles_manifest")
                    val low=if(manifest.isNotBlank()&&manifest!="null")runCatching{
                        val m=JSONObject(get(URL(URL(BASE),manifest)).toString(Charsets.UTF_8))
                        val levels=m.getJSONArray("levels")
                        (0 until levels.length()).map{levels.getJSONObject(it)}.filter{it.optInt("width")<=8192}.minByOrNull{it.optInt("width")}
                    }.getOrNull() else null
                    if(low!=null){
                        val prefix=manifest.substringBefore('?').substringBeforeLast('/')
                        for(y in 0 until low.optInt("rows").coerceIn(0,128))for(x in 0 until low.optInt("cols").coerceIn(0,256))paths.add("$prefix/${low.optInt("level")}/${x}_${y}.jpg"+manifest.substringAfter('?',"").let{if(it.isEmpty())"" else "?$it"})
                    }else paths.add(row.optString("image"))
                    paths.add(row.optString("scene_audio"));paths.add(row.optJSONObject("effects")?.optString("parallaxDepth").orEmpty())
                    paths.filter{it.isNotBlank()&&it!="null"}.map{URL(URL(BASE),it).toString()}.distinct()
                }
                if(cancelled())return@execute
                val c=cache(context);c.pin(resources.flatten())
                for((i,paths) in resources.withIndex()){
                    for(path in paths){if(cancelled())return@execute;c.download(path,cancelled)}
                    preloadStatus="Кэш: ${i+1}/${resources.size}";menuRevision.incrementAndGet()
                }
            }catch(e:Exception){if(!cancelled()){preloadKey="";preloadStatus="Кэш: неполный";menuRevision.incrementAndGet()}}
        }
    }
    private fun cancelPrefetch(){preloadEpoch.incrementAndGet();preloadKey="";preloadStatus="";disk?.pin(emptyList())}

    @Volatile private var lastLoadError = ""
    @Volatile private var catalogSnapshot: JSONObject? = null
    @Volatile private var catalogStatus = "Загрузка каталога…"
    private val catalogLoading = java.util.concurrent.atomic.AtomicBoolean(false)
    @JvmStatic fun startCatalog() {
        if (!catalogLoading.compareAndSet(false, true)) return
        catalogStatus = "Загрузка каталога…"
        Thread {
            try {
                val bytes = if(BuildConfig.DEPTH_EDITOR) QuestDepthEditor.catalog().toString().toByteArray(Charsets.UTF_8) else cachedMetadata("catalog",BASE + "api/mobile.php?action=catalog")
                android.util.Log.i("MiniVRQuest", "Catalogue payload: ${bytes.size} bytes")
                val data = JSONObject(bytes.toString(Charsets.UTF_8))
                require(data.optJSONArray("panoramas") != null && data.optJSONArray("tours") != null) { "Invalid catalogue JSON" }
                catalogSnapshot = data
                menuRevision.incrementAndGet()
                cachedPanoramaIds = null; cachedTourIds = null
                panoramaDetails.clear();tourDetails.clear();cancelPrefetch()
                lastLoadError = ""
                android.util.Log.i("MiniVRQuest", "Catalogue loaded: panoramas=${data.optJSONArray("panoramas")?.length()}, tours=${data.optJSONArray("tours")?.length()}")
                catalogStatus = "Каталог загружен"
            } catch (e: Exception) {
                catalogStatus = "Ошибка: "+(e.message ?: e.javaClass.simpleName).take(38)
                android.util.Log.e("MiniVRQuest", "Catalogue request failed: ${e.javaClass.name}: ${e.message}", e)
            } finally { catalogLoading.set(false) }
        }.start()
    }

    private val classroomWorker=java.util.concurrent.Executors.newSingleThreadExecutor()
    @Volatile private var classroomKey=""
    @Volatile private var classroomTarget:IntArray?=null
    private val classroomPreparing=java.util.concurrent.atomic.AtomicBoolean(false)
    @JvmStatic fun classroomMode():Int=if(!BuildConfig.DEPTH_EDITOR&&QuestClassroom.group!=0&&QuestClassroom.signedIn)2 else 0
    @JvmStatic fun classroomTarget():IntArray {
        if(classroomMode()!=2){classroomKey="";classroomTarget=null;return intArrayOf()}
        val s=QuestClassroom.state?:return intArrayOf()
        val id=s.optInt("tour");val lesson=s.optString("lesson");val scene=s.optJSONArray("scenes")?.optJSONObject(s.optInt("index"))?.optInt("id")?:0
        val key="$lesson:$scene"
        if(key!=classroomKey&&classroomPreparing.compareAndSet(false,true)){
            classroomWorker.execute{
                try{
                    val i=tourIds().indexOf(id)
                    if(i>=0){
                        val data=tourJson(id);val rows=data.optJSONArray("scenes")
                        if(rows!=null&&rows.length()>0){
                            val start=data.optJSONObject("tour")?.optInt("start_scene_id")?:0
                            val at=(0 until rows.length()).firstOrNull{rows.optJSONObject(it)?.optInt("id")==start}?:0
                            val pos=(0 until rows.length()).firstOrNull{rows.optJSONObject(it)?.optInt("id")==scene}
                            if(pos!=null&&QuestClassroom.group!=0&&QuestClassroom.state?.optString("lesson")==lesson){
                                val ordered=Math.floorMod(pos-at,rows.length())
                                appContext?.let{prefetchTour(it,i,ordered)}
                                classroomTarget=intArrayOf(i,ordered);classroomKey=key
                            }
                        }
                    }
                }finally{classroomPreparing.set(false)}
            }
        }
        val target=classroomTarget
        if(classroomKey!=key||target==null||s.optString("status") !in listOf("running","paused"))return intArrayOf()
        return intArrayOf(target[0],target[1],if(s.optBoolean("hide"))1 else 0)
    }
    @JvmStatic fun classroomView():FloatArray {
        if(classroomMode()!=2)return floatArrayOf()
        val s=QuestClassroom.state?:return floatArrayOf()
        if(s.optString("status") !in listOf("running","paused"))return floatArrayOf()
        val v=s.optJSONObject("view")?:return floatArrayOf()
        return floatArrayOf(v.optDouble("yaw").toFloat(),v.optDouble("pitch").toFloat(),v.optDouble("fov",75.0).toFloat(),(v.optString("stamp").hashCode() and 0xffffff).toFloat())
    }
    private val sceneToken = ThreadLocal<Int>()
    private val activeConnections = ConcurrentHashMap<HttpURLConnection,Int>()
    private val cancelWorkers = java.util.concurrent.Executors.newSingleThreadExecutor()
    private fun checkGeneration(token:Int?) {
        if(Thread.currentThread().isInterrupted || (token!=null && generation.get()!=token))
            throw java.io.InterruptedIOException("Scene cancelled")
    }
    private fun get(url: URL): ByteArray {
        val isManifest=url.path.endsWith("/manifest.json")&&!BuildConfig.DEPTH_EDITOR
        if(isManifest){val c=disk;if(c!=null)return c.get(url.toString()){it.writeBytes(getNetwork(url))}.readBytes()}
        return getNetwork(url)
    }
    private fun getNetwork(url: URL): ByteArray {
        val token=sceneToken.get()
        val attempts=if(url.path.contains("/tiles/") && url.path.endsWith(".jpg")) 2 else 3
        var failure: java.io.IOException? = null
        for (attempt in 1..attempts) {
            checkGeneration(token)
            try { return getOnce(url,token) }
            catch (e: java.io.IOException) {
                checkGeneration(token)
                failure=e
                android.util.Log.w("MiniVRQuest","Network attempt $attempt/$attempts ${url.path}?${url.query.orEmpty()}: ${e.message}")
                if(attempt<attempts) Thread.sleep(350L*attempt)
            }
        }
        throw failure ?: java.io.IOException("Network error")
    }
    private fun getOnce(url: URL, token:Int?): ByteArray {
        require(allowedMedia(url)) { "MiniVR media must use HTTPS" }
        val connection = (url.openConnection() as HttpURLConnection).apply {
            connectTimeout = 10000
            readTimeout = 20000
            instanceFollowRedirects = false
            setRequestProperty("Accept", "*/*")
            useCaches = false
            setRequestProperty("User-Agent", "MiniVR-Quest/0.1")
        }
        if(token!=null)activeConnections[connection]=token
        try {
            checkGeneration(token)
            val code = connection.responseCode
            android.util.Log.i("MiniVRQuest", "HTTP $code ${url.host}${url.path}?${url.query.orEmpty()} type=${connection.contentType}")
            check(code == 200) { "HTTP $code ${connection.responseMessage}" }
            return connection.inputStream.use { input ->
                val output = java.io.ByteArrayOutputStream()
                val buffer = ByteArray(64 * 1024)
                var total = 0
                while (true) {
                    checkGeneration(token)
                    val n = input.read(buffer)
                    if (n < 0) break
                    total += n
                    require(total <= 120 * 1024 * 1024) { "Panorama file is too large" }
                    output.write(buffer, 0, n)
                }
                output.toByteArray()
            }
        } finally {
            activeConnections.remove(connection)
            connection.disconnect()
        }
    }

    private fun cachedMetadata(key:String,url:String):ByteArray{
        val app=appContext
        val file=app?.let{File(File(serverRoot(it),"minivr-metadata").apply{mkdirs()},"$key.json")}
        try{
            val bytes=get(URL(url))
            JSONObject(bytes.toString(Charsets.UTF_8))
            if(file!=null){val tmp=File.createTempFile("metadata-",".part",file.parentFile);try{tmp.writeBytes(bytes);check(tmp.renameTo(file))}finally{tmp.delete()}}
            return bytes
        }catch(e:java.io.IOException){if(file?.isFile==true)return file.readBytes();throw e}
    }
    private val panoramaDetails = ConcurrentHashMap<Int, JSONObject>()
    private val tourDetails = ConcurrentHashMap<Int, JSONObject>()

    private fun panoramaJson(id: Int): JSONObject = panoramaDetails[id] ?: run {
        val value = if(BuildConfig.DEPTH_EDITOR) QuestDepthEditor.detail(id) else JSONObject(cachedMetadata("panorama-$id",BASE + "api/mobile.php?action=panorama&id=$id").toString(Charsets.UTF_8)).getJSONObject("panorama")
        panoramaDetails.putIfAbsent(id, value) ?: value
    }

    private fun tourJson(id: Int): JSONObject = if(offlinePlayback)offlineTours.snapshot(id)?:error("Экскурсия не скачана") else tourDetails[id] ?: run {
        val value = JSONObject(cachedMetadata("tour-$id",BASE + "api/mobile.php?action=tour&id=$id").toString(Charsets.UTF_8))
        tourDetails.putIfAbsent(id, value) ?: value
    }

    @Volatile private var cachedPanoramaIds: List<Int>? = null

    private fun panoramaIds(): List<Int> {
        cachedPanoramaIds?.let { return it }
        val catalog = catalogSnapshot ?: return emptyList()
        val rows = catalog.optJSONArray("panoramas") ?: return emptyList()
        val ids = (0 until rows.length()).mapNotNull { index ->
            val row = rows.optJSONObject(index) ?: return@mapNotNull null
            if (row.optString("projection", "360") == "360" &&
                row.optString("stereo", "mono") == "mono") row.optInt("id").takeIf { it > 0 }
            else null
        }
        cachedPanoramaIds = ids
        return ids
    }

    @JvmStatic
    fun panoramaCount(): Int = runCatching { panoramaIds().size }.getOrDefault(0)

    @Volatile private var cachedTourIds: List<Int>? = null

    private fun tourIds(): List<Int> {
        cachedTourIds?.let { return it }
        val rows = catalogSnapshot?.optJSONArray("tours")?:org.json.JSONArray()
        val ids = ((0 until rows.length()).mapNotNull { i ->
            rows.optJSONObject(i)?.optInt("id")?.takeIf { it > 0 }
        } + if(::offlineTours.isInitialized)offlineTours.entries().map{it.id} else emptyList()).distinct()
        cachedTourIds = ids
        return ids
    }

    @JvmStatic
    fun catalogCount(isTour: Boolean): Int =
        runCatching { if (isTour) tourIds().size else panoramaIds().size }.getOrDefault(0)

    @JvmStatic fun narrationTime():Float=QuestAudio.sceneTime()
    @JvmStatic fun cameraTrack(index:Int,scene:Int,tour:Boolean):FloatArray {
        if(!tour)return floatArrayOf()
        val row=tourScene(index,scene)?.second?:return floatArrayOf()
        val raw=row.optJSONArray("camera_keyframes")?:runCatching{org.json.JSONArray(row.optString("camera_keyframes","[]"))}.getOrNull()?:return floatArrayOf()
        val frames=mutableListOf<FloatArray>()
        for(i in 0 until minOf(raw.length(),500)){
            val p=raw.optJSONObject(i)?:continue
            val f=floatArrayOf(p.optDouble("time").toFloat(),p.optDouble("yaw").toFloat(),p.optDouble("pitch").toFloat(),p.optDouble("fov").toFloat())
            if(f.all{it.isFinite()}&&f[0] in 0f..86400f&&f[1] in -180f..180f&&f[2] in -85f..85f&&f[3] in 30f..95f)frames.add(f)
        }
        if(frames.isEmpty())return floatArrayOf()
        val yaw=row.optDouble("start_yaw",0.0).toFloat().takeIf{it.isFinite()}?:0f
        val pitch=row.optDouble("start_pitch",0.0).toFloat().takeIf{it.isFinite()}?:0f
        val fov=row.optDouble("start_fov",75.0).toFloat().takeIf{it.isFinite()}?:75f
        val out=mutableListOf(0f,yaw,pitch,fov)
        for(f in frames.sortedBy{it[0]})out.addAll(f.toList())
        return out.toFloatArray()
    }
    @JvmStatic fun startView(index:Int,scene:Int,tour:Boolean):FloatArray {
        if(!tour)return floatArrayOf()
        val row=tourScene(index,scene)?.second?:return floatArrayOf()
        val yaw=row.optDouble("start_yaw")
        val pitch=row.optDouble("start_pitch")
        if(!yaw.isFinite()||!pitch.isFinite()||yaw !in -180.0..180.0||pitch !in -85.0..85.0)return floatArrayOf()
        return floatArrayOf(yaw.toFloat(),pitch.toFloat())
    }
    private fun tourScene(index: Int, sceneIndex: Int = 0): Pair<Int, JSONObject>? {
        val ids = tourIds()
        if (ids.isEmpty()) return null
        val tourId = ids[((index % ids.size) + ids.size) % ids.size]
        val data = tourJson(tourId)
        val scenes = data.optJSONArray("scenes") ?: return null
        if (scenes.length() == 0) return null
        val tour = data.optJSONObject("tour")
        val rows = (0 until scenes.length()).map { scenes.getJSONObject(it) }
        val startId = tour?.optInt("start_scene_id", 0) ?: 0
        val startAt = rows.indexOfFirst { it.optInt("id") == startId }.let { if (it < 0) 0 else it }
        val ordered = rows.drop(startAt) + rows.take(startAt)
        return Pair(tourId, ordered[((sceneIndex % ordered.size) + ordered.size) % ordered.size])
    }

    private fun downloadBitmap(context: Context, path: String, cacheName: String): Bitmap? {
        val cached = cachedFile(context,path)
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(cached.absolutePath, bounds)
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return null
        var sample = 1
        while (bounds.outWidth / sample > 8192 || bounds.outHeight / sample > 4096) sample *= 2
        return BitmapFactory.decodeFile(cached.absolutePath, BitmapFactory.Options().apply {
            inSampleSize = sample
            inPreferredConfig = Bitmap.Config.ARGB_8888
        })
    }

    private data class Prepared(val index:Int,val scene:Int,val tour:Boolean,val image:Bitmap?,val depth:Bitmap?)
    @Volatile private var prepared:Prepared?=null
    @Volatile private var depthReady=false
    @Volatile private var depthStatus="3D: не загружено"
    @Volatile private var sceneStrength=.75f
    @Volatile private var sceneNonlinear=.5f
    @Volatile private var userStrength=1f
    @Volatile private var sceneMotionGain=1f
    @Volatile private var sceneRotationGain=1f
    @Volatile private var sceneRotationSpeed=0f
    @JvmStatic fun depthMotionGain():Float=sceneMotionGain
    @JvmStatic fun depthRotationGain():Float=sceneRotationGain
    @JvmStatic fun sceneRotationSpeed():Float=sceneRotationSpeed
    private val parallaxLimits=intArrayOf(3,6,12,24)
    @Volatile private var parallaxQuality=2
    @JvmStatic fun parallaxIterations():Int=parallaxLimits[parallaxQuality]
    @Volatile private var renderMode=0
    @JvmStatic fun depthRenderMode():Int=renderMode
    private fun qualityLabel()=(if(renderMode==0)"Параллакс: " else "Карта глубины: ")+parallaxIterations()
    @JvmStatic fun depthStrength():Float=sceneStrength*userStrength
    @JvmStatic fun depthNonlinear():Float=sceneNonlinear
    private val mediaLoading=java.util.concurrent.atomic.AtomicBoolean(false)
    private val mediaLock=Any()
    private val generation=java.util.concurrent.atomic.AtomicInteger()
    private val mediaWorkers=java.util.concurrent.Executors.newFixedThreadPool(3)
    private val tileWorkers=java.util.concurrent.Executors.newFixedThreadPool(2)
    private fun tileLevel(context:Context,manifest:String,level:JSONObject,size:Int,token:Int):Bitmap? {
        val w=level.optInt("width");val h=level.optInt("height")
        val cols=level.optInt("cols");val rows=level.optInt("rows");val n=level.optInt("level",-1)
        if(w !in 512..8192 || h !in 256..4096 || size !in 128..1024 || n<0 || cols!=(w+size-1)/size || rows!=(h+size-1)/size || cols*rows>512)return null
        if(generation.get()!=token)return null
        val result=Bitmap.createBitmap(w,h,Bitmap.Config.ARGB_8888)
        val canvas=Canvas(result)
        try {
            // Bounded batches avoid retaining an entire level of decoded tiles in memory.
            for(y in 0 until rows){
                for(start in 0 until cols step 2){
                    if(generation.get()!=token)throw java.io.IOException("Cancelled")
                    val tasks=(start until minOf(cols,start+2)).map{x->
                        tileWorkers.submit<Bitmap?> {
                            sceneToken.set(token)
                            try {
                                checkGeneration(token)
                                val url=manifest.substringBefore('?').substringBeforeLast('/')+"/$n/${x}_${y}.jpg"+manifest.substringAfter('?',"").let{if(it.isEmpty())"" else "?$it"}
                                val key="tile-"+java.security.MessageDigest.getInstance("SHA-256").digest(url.toByteArray()).joinToString(""){"%02x".format(it)}+".jpg"
                                downloadBitmap(context,url,key)
                            } finally {sceneToken.remove()}
                        }
                    }
                    var failure:Exception?=null
                    for((offset,task) in tasks.withIndex()){
                        try {
                            val tile=task.get()?:throw java.io.IOException("Missing tile")
                            try {checkGeneration(token);canvas.drawBitmap(tile,((start+offset)*size).toFloat(),(y*size).toFloat(),null)}
                            finally {tile.recycle()}
                        } catch(e:Exception){if(failure==null)failure=e}
                    }
                    failure?.let{throw it}
                }
            }
            return result
        }catch(e:Exception){result.recycle();throw e}
    }
    private fun offer(token:Int,index:Int,scene:Int,tour:Boolean,image:Bitmap){
        synchronized(mediaLock){
            if(generation.get()!=token){image.recycle();return}
            val old=prepared
            old?.image?.recycle()
            prepared=Prepared(index,scene,tour,image,old?.depth)
        }
    }
    @JvmStatic fun requestMedia(context:Context,index:Int,scene:Int,tour:Boolean):Boolean {
        offlinePlayback=!BuildConfig.DEPTH_EDITOR&&offlineOnly&&tour&&QuestClassroom.group==0
        if(offlinePlayback&&offlineTours.entries().none{it.id==tourIds().getOrNull(index)&&it.complete})return false
        val token=synchronized(mediaLock){if(!mediaLoading.compareAndSet(false,true))return false;generation.incrementAndGet()}
        cancelWorkers.execute {activeConnections.entries.filter{it.value!=token && it.value!=generation.get()}.forEach{runCatching{it.key.disconnect()}}}
        synchronized(mediaLock){prepared?.image?.recycle();prepared?.depth?.recycle();prepared=null;depthReady=false}
        lastLoadError="Загрузка панорамы…";depthStatus="3D: загрузка";sceneStrength=.75f;sceneNonlinear=.5f
        val app=context.applicationContext
        cache(app)
        if(tour)prefetchTour(app,index,scene) else cancelPrefetch()
        mediaWorkers.execute {
            sceneToken.set(token)
            var shown=false
            try{
                if(BuildConfig.DEPTH_EDITOR&&!tour){val ids=panoramaIds();ids.getOrNull(Math.floorMod(index,maxOf(1,ids.size)))?.let{panoramaDetails.remove(it)}}
                val detail=if(tour)tourScene(index,scene)?.second else panoramaDetailForIndex(index)
                require(detail!=null){"Панорама недоступна"}
                if(BuildConfig.DEPTH_EDITOR)QuestDepthEditor.setScene(detail)
                val fx=detail.optJSONObject("effects")?:JSONObject()
                sceneStrength=(fx.optDouble("parallaxStrength",75.0)/100.0).toFloat().coerceIn(0f,1f)
                sceneMotionGain=(fx.optDouble("parallaxMotionStrength",100.0)/100.0).toFloat().coerceIn(0f,2f)
                sceneRotationGain=(fx.optDouble("parallaxRotationStrength",100.0)/100.0).toFloat().coerceIn(0f,2f)
                sceneRotationSpeed=if(fx.optBoolean("rotation") && fx.optBoolean("parallaxAuto",true)) fx.optDouble("rotationSpeed",1.0).toFloat().coerceIn(0f,10f) else 0f
                sceneNonlinear=if(fx.optBoolean("parallaxNonlinear",true))(fx.optDouble("parallaxNonlinearStrength",50.0)/100.0).toFloat().coerceIn(0f,1f)else 0f
                val loadDepth = {
                mediaWorkers.execute {
                    sceneToken.set(token)
                    try {
                    val depth=runCatching{fetchCatalogDepthMap(app,index,scene,tour)}.onFailure{android.util.Log.w("MiniVRQuest","Depth unavailable",it)}.getOrNull()
                    synchronized(mediaLock){
                        if(generation.get()==token){
                            val old=prepared
                            prepared=Prepared(index,scene,tour,old?.image,depth)
                            depthStatus=if(depth!=null)"3D: карта готова" else "3D: нет карты / выключен"
                            depthReady=true
                        }else depth?.recycle()
                    }
                    } finally {sceneToken.remove()}
                }
                }
                var depthScheduled=false
                val manifest=detail.optString("tiles_manifest")
                if(!offlinePlayback&&manifest.isNotBlank()&&manifest!="null"){
                    runCatching {
                        val data=JSONObject(get(URL(URL(BASE),manifest)).toString(Charsets.UTF_8))
                        val levels=data.getJSONArray("levels")
                        val sorted=(0 until levels.length()).map{levels.getJSONObject(it)}.filter{it.optInt("width")<=8192}.sortedBy{it.optInt("width")}
                        for(level in sorted){
                            if(generation.get()!=token)break
                            val image=tileLevel(app,manifest,level,data.optInt("tileSize",512),token)?:continue
                            synchronized(mediaLock){
                                if(generation.get()!=token){image.recycle();return@runCatching}
                                offer(token,index,scene,tour,image);shown=true
                                mediaLoading.set(false)
                                lastLoadError="Качество: ${level.optInt("width")} px"
                            }
                            if(!depthScheduled){depthScheduled=true;loadDepth()}
                        }
                    }.onFailure{if(generation.get()==token)android.util.Log.w("MiniVRQuest","Tile level failed; retaining available image",it)}
                }
                if(!shown&&generation.get()==token){
                    val image=loadSelectedBitmap(app,index,scene,tour)
                    if(image!=null){offer(token,index,scene,tour,image);shown=true}
                }
                if(generation.get()==token && shown && !depthScheduled)loadDepth()
                if(generation.get()==token)lastLoadError=if(shown)"" else "Изображение недоступно"
            }catch(e:Exception){if(generation.get()==token){lastLoadError="Ошибка: "+(e.message?:e.javaClass.simpleName);android.util.Log.e("MiniVRQuest",lastLoadError,e)}}
            finally{sceneToken.remove();synchronized(mediaLock){if(generation.get()==token)mediaLoading.set(false)}}
        }
        return true
    }
    @JvmStatic fun mediaState():Int = if(prepared?.image!=null)1 else if(mediaLoading.get())0 else -1
    @JvmStatic fun depthState():Int = if(depthReady)1 else 0
    @JvmStatic fun loadCatalogBitmap(context: Context, requestedIndex: Int, sceneIndex: Int, isTour: Boolean): Bitmap? {
        synchronized(mediaLock){
            val p=prepared?.takeIf{it.index==requestedIndex&&it.scene==sceneIndex&&it.tour==isTour}?:return null
            prepared=p.copy(image=null)
            return p.image
        }
    }
    private fun loadSelectedBitmap(context: Context, requestedIndex: Int, sceneIndex: Int, isTour: Boolean): Bitmap? {
        if (!isTour) {
            val ids = panoramaIds()
            if (ids.isEmpty()) return null
            val index = ((requestedIndex % ids.size) + ids.size) % ids.size
            val id = ids[index]
            val detail = panoramaJson(id)
            val image = detail.optString("image")
            if (image.isBlank() || image == "null") return null
            return downloadBitmap(context, image, if(BuildConfig.DEPTH_EDITOR)"editor-photo-"+java.security.MessageDigest.getInstance("SHA-256").digest(image.toByteArray()).joinToString(""){"%02x".format(it)}+".img" else "quest-panorama-$id.img")
        }
        val selected = tourScene(requestedIndex, sceneIndex) ?: return null
        val sceneId = selected.second.optInt("id")
        val image = selected.second.optString("image")
        if (image.isBlank() || image == "null") return null
        return downloadBitmap(context, image, "quest-tour-${selected.first}-scene-$sceneId.img")
    }

    // Keep useful source resolution for the native tessellated depth renderer.
    // Bound memory on Quest: maximum 2048x1024, preserving the original aspect ratio.
    @JvmStatic
    fun enterAudioScene(index:Int, sceneIndex:Int, isTour:Boolean) {
        if(offlinePlayback&&isTour){val id=tourIds().getOrNull(index);val tracks=id?.let{offlineTours.snapshot(it)?.optJSONArray("offline_music")};musicCache=tracks?.let{a->(0 until a.length()).mapNotNull{a.optJSONObject(it)}}}
        val selected=runCatching{if(isTour)tourScene(index,sceneIndex) else null}.getOrNull()
        val scene=selected?.second?:runCatching{if(isTour)tourScene(index,sceneIndex)?.second else panoramaDetailForIndex(index)}.getOrNull()
        currentDescription=scene?.optString("description").orEmpty();currentDescriptionTitle=scene?.optString("title").orEmpty();descriptionPage=0
        val audioPath=scene?.optString("scene_audio")
        val sceneId=scene?.optInt("id")?:0
        val narration=QuestAudio.enter(audioPath,scene?.optJSONObject("effects")?.optInt("musicTrackId",0)?:0){
            if(!BuildConfig.DEPTH_EDITOR&&isTour&&!offlinePlayback&&selected!=null)QuestEducation.narrationFinished(selected.first,sceneId)
        }
        if(!BuildConfig.DEPTH_EDITOR&&isTour&&!offlinePlayback&&selected!=null){
            val duration=scene?.optInt("duration_seconds",20)?:20
            QuestEducation.begin(selected.first,sceneId,narration,duration,autoTour&&QuestClassroom.group==0)
        }else QuestEducation.cancel()
    }
    @Volatile private var musicCache:List<JSONObject>?=null
    internal fun musicTracks():List<JSONObject> = musicCache ?: runCatching {
        val rows=if(offlinePlayback)org.json.JSONArray() else JSONObject(cachedMetadata("music",BASE+"api/mobile.php?action=music").toString(Charsets.UTF_8)).getJSONArray("tracks")
        (0 until rows.length()).mapNotNull{rows.optJSONObject(it)}.also{musicCache=it}
    }.getOrDefault(emptyList())
    internal fun soundtrack(id:Int):String? = musicTracks().firstOrNull{it.optInt("id")==id}?.optString("file_path")
    @Volatile private var currentDescription=""
    @Volatile private var currentDescriptionTitle=""
    private var descriptionPage=0
    private var extraPanel=0
    @JvmStatic fun extraMenuAction(code:Int):Int {
        when(code){
            1->{extraPanel=1;descriptionPage=0}
            2->extraPanel=2
            3->extraPanel=0
            4->descriptionPage=(descriptionPage-1).coerceAtLeast(0)
            5->descriptionPage++
            6->QuestAudio.musicControl(-1)
            7->QuestAudio.musicControl(0)
            8->QuestAudio.musicControl(1)
        }
        return extraPanel
    }
    internal fun audioUrl(path:String?):String? = runCatching {
        if(path.isNullOrBlank()||path=="null")return null
        URL(URL(BASE),path).takeIf{allowedMedia(it)}?.toString()?.let{disk?.cached(it)?.absolutePath?:if(offlinePlayback)null else it}
    }.getOrNull()
    @JvmStatic fun audioState(state:Int){QuestAudio.state(state);if(!BuildConfig.DEPTH_EDITOR)QuestClassroom.focus(state==1)}

    @JvmStatic
    fun emitterData(index:Int, sceneIndex:Int, isTour:Boolean):FloatArray = runCatching {
        val scene=if(isTour) tourScene(index,sceneIndex)?.second else panoramaDetailForIndex(index)
        val fx=scene?.optJSONObject("effects") ?: JSONObject()
        val rows=mutableListOf<JSONObject>()
        if(!fx.optBoolean("unifiedParticles") && fx.optString("particles","none")!="none"){
            rows.add(JSONObject(fx.toString()).put("type","legacy-"+fx.optString("particles")))
        }
        fx.optJSONArray("particleEmitters")?.let{a->for(i in 0 until minOf(8,a.length()))a.optJSONObject(i)?.let{rows.add(it)}}
        val out=mutableListOf<Float>()
        for(e in rows.take(8)){
            val type=e.optString("type")
            val legacy=type.startsWith("legacy-")
            if(type !in setOf("dust","meteor","plasma","vortex","debris","jet","nebula","flight","brownian","bacteria","virus","blood","synapse","cytoplasm","diffusion","legacy-rain","legacy-snow","legacy-leaves","legacy-insects","legacy-dust","legacy-birds","legacy-bubbles"))continue
            fun n(key:String,d:Float,lo:Float,hi:Float)=e.optDouble(key,d.toDouble()).toFloat().let{if(it.isFinite())it.coerceIn(lo,hi)else d}
            fun rgb(key:String,d:Int):List<Float>{val v=e.optString(key).removePrefix("#").toIntOrNull(16)?.takeIf{it in 0..0xffffff}?:d;return listOf(((v shr 16) and 255)/255f,((v shr 8) and 255)/255f,(v and 255)/255f)}
            val mode=when(type){"vortex","plasma"->1;"meteor","jet","blood","synapse","cytoplasm"->2;"flight"->3;"diffusion"->4;"brownian"->5;"legacy-rain","legacy-snow","legacy-leaves"->6;"legacy-bubbles"->7;else->0}
            val shape=when(type){"bacteria","meteor","jet"->1;"blood"->2;"virus"->3;"legacy-leaves"->4;"legacy-rain"->5;"legacy-bubbles"->6;"legacy-birds","legacy-insects"->7;else->0}
            val glow=if(!legacy&&e.optBoolean("glowEnabled"))n("glowIntensity",60f,0f,100f)/100f else 0f
            out.addAll(listOf(if(legacy)n("density",35f,0f,100f)*2f else n("count",300f,1f,2000f),mode.toFloat(),shape.toFloat(),n("speed",1f,0f,8f),if(legacy).18f else n("size",.08f,.01f,2f),n("radius",12f,1f,100f),n("yaw",0f,-180f,180f),n("pitch",0f,-90f,90f),n("distance",0f,0f,250f),if(legacy)n("opacity",80f,10f,100f)/100f else n("opacity",.7f,0f,1f),n("chaos",1f,0f,4f)))
            out.addAll(rgb("color",if(type=="legacy-leaves")0xc08a36 else 0xa8dfff))
            out.addAll(listOf(glow,if(glow>0f)1f+n("glowRadius",17f,0f,100f)*.015f else 1f,n("glowPulse",0f,0f,100f)/100f,n("glowPulseSpeed",1f,0f,5f),if(glow>0f&&e.optBoolean("glowAdditive"))1f else 0f))
            out.addAll(rgb("glowColor",0xbc78ff))
        }
        out.toFloatArray()
    }.getOrDefault(FloatArray(0))
    private fun motionSettings(index:Int,scene:Int,tour:Boolean):JSONObject =
        (if(tour)tourScene(index,scene)?.second else panoramaDetailForIndex(index))?.optJSONObject("effects")?:JSONObject()
    @JvmStatic fun chromaParams(index:Int,scene:Int,tour:Boolean):FloatArray {
        val fx=motionSettings(index,scene,tour)
        fun rgb(key:String):FloatArray {
            val v=fx.optString(key).removePrefix("#").toIntOrNull(16)?.takeIf{it in 0..0xffffff}?:0
            return floatArrayOf(((v shr 16) and 255)/255f,((v shr 8) and 255)/255f,(v and 255)/255f)
        }
        fun amount(key:String,d:Double)=fx.optDouble(key,d).toFloat().let{if(it.isFinite())it.coerceIn(0f,100f)/100f else d.toFloat()/100f}
        return rgb("chromaColor")+floatArrayOf(if(fx.optBoolean("chromaEnabled"))1f else 0f,amount("chromaTolerance",8.0),amount("chromaSoftness",5.0),when(fx.optString("chromaBackground")){"stars"->1f;"color"->2f;else->0f})+rgb("chromaBackgroundColor")
    }
    @JvmStatic fun motionParams(index:Int,scene:Int,tour:Boolean):FloatArray {
        val fx=motionSettings(index,scene,tour)
        fun amount(key:String,d:Double)=fx.optDouble(key,d).toFloat().coerceIn(0f,100f)/100f
        fun speed(key:String,d:Double=1.0)=fx.optDouble(key,d).toFloat().coerceIn(.05f,5f)
        val water=fx.optBoolean("parallaxWaterMotion")||fx.optBoolean("liveWater")||fx.optBoolean("riverFlow")||fx.optBoolean("waterfallFlow")
        return floatArrayOf(if(water)amount("parallaxWaterStrength",45.0)else 0f,speed("parallaxWaterSpeed"),
            if(fx.optBoolean("parallaxMicroMotion"))amount("parallaxMicroMotionStrength",60.0)else 0f,speed("parallaxMicroMotionSpeed"),
            Math.toRadians(fx.optDouble("waterYaw",0.0)).toFloat(),Math.toRadians(fx.optDouble("waterPitch",-35.0)).toFloat(),
            Math.toRadians(fx.optDouble("waterRadius",20.0).coerceIn(2.0,70.0)).toFloat(),
            if(fx.optBoolean("liveWater"))amount("waterShimmer",35.0)else 0f,
            if(fx.optBoolean("riverFlow"))amount("riverIntensity",65.0)*amount("riverOpacity",100.0)else 0f,speed("riverSpeed"),
            if(fx.optBoolean("waterfallFlow"))amount("waterfallIntensity",75.0)*amount("waterfallOpacity",100.0)else 0f,speed("waterfallSpeed",1.4))
    }
    @JvmStatic fun motionMask(index:Int,scene:Int,tour:Boolean,kind:Int):Bitmap? {
        val fx=motionSettings(index,scene,tour)
        return when(kind){
            0->decodeMask(fx,"parallaxWaterMask")?:polygonMask(fx,"water")
            1->decodeMask(fx,"parallaxFoliageMask")?:polygonMask(fx,"vegetation")
            2->polygonMask(fx,"river")
            3->polygonMask(fx,"waterfall")
            else->null
        }
    }
        fun decodeMask(settings: JSONObject, name: String): Bitmap? {
            val encoded = settings.optString(name)
            if (!encoded.startsWith("data:image/png;base64,") || encoded.length > 300_000) return null
            return runCatching {
                val bytes = android.util.Base64.decode(encoded.substringAfter(','), android.util.Base64.DEFAULT)
                if (bytes.size > 225_000) return@runCatching null
                BitmapFactory.decodeByteArray(bytes, 0, bytes.size)
                    ?.takeIf { it.width == 512 && it.height == 256 }
            }.getOrNull()
        }

        /** Rasterize the polygon masks authored in the browser panorama editor. */
        fun polygonMask(settings: JSONObject, kind: String): Bitmap? {
            val masks = settings.optJSONObject("masks")
            val polygons = when (kind) {
                "water" -> listOfNotNull(masks?.optJSONArray("water"), masks?.optJSONArray("river"),
                    masks?.optJSONArray("waterfall"), settings.optJSONArray("waterPolygon"))
                "surface" -> listOfNotNull(masks?.optJSONArray("water"), settings.optJSONArray("waterPolygon"))
                "river", "waterfall", "sky", "light", "bubbles", "steam", "floating" ->
                    listOfNotNull(masks?.optJSONArray(kind))
                "vegetation" -> listOfNotNull(masks?.optJSONArray("vegetation"))
                else -> emptyList()
            }
            if (polygons.isEmpty()) return null
            val result = Bitmap.createBitmap(512, 256, Bitmap.Config.ARGB_8888)
            val canvas = Canvas(result)
            val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.WHITE; style = Paint.Style.FILL }
            var drawn = false
            for (polygon in polygons) {
                if (polygon.length() !in 3..80) continue
                val coords = mutableListOf<Pair<Float, Float>>()
                for (i in 0 until polygon.length()) {
                    val point = polygon.optJSONArray(i) ?: continue
                    if (point.length() != 2) continue
                    val yaw = point.optDouble(0, Double.NaN)
                    val pitch = point.optDouble(1, Double.NaN)
                    if (!yaw.isFinite() || !pitch.isFinite()) continue
                    var x = ((yaw + 180.0) / 360.0 * 512.0).toFloat()
                    if (coords.isNotEmpty()) {
                        val previous = coords.last().first
                        while (x - previous > 256f) x -= 512f
                        while (previous - x > 256f) x += 512f
                    }
                    coords.add(x to ((90.0 - pitch) / 180.0 * 256.0).toFloat())
                }
                if (coords.size < 3) continue
                val path = android.graphics.Path().apply {
                    moveTo(coords[0].first, coords[0].second)
                    for (i in 1 until coords.size) lineTo(coords[i].first, coords[i].second)
                    close()
                }
                for (shift in -1..1) {
                    canvas.save()
                    canvas.translate(shift * 512f, 0f)
                    canvas.drawPath(path, paint)
                    canvas.restore()
                }
                drawn = true
            }
            if (!drawn) { result.recycle(); return null }
            return result
        }
    private fun panoramaDetailForIndex(index:Int):JSONObject? {
        val ids=panoramaIds();if(ids.isEmpty())return null
        return panoramaJson(ids[Math.floorMod(index,ids.size)])
    }

    private fun prepareDepthBitmap(source: Bitmap): Bitmap {
        val scale = minOf(1.0, 2048.0 / source.width, 1024.0 / source.height)
        val width = (source.width * scale).toInt().coerceAtLeast(1)
        val height = (source.height * scale).toInt().coerceAtLeast(1)
        return if (width == source.width && height == source.height) source
        else Bitmap.createScaledBitmap(source, width, height, true).also { source.recycle() }
    }

    @JvmStatic
    fun loadCatalogDepthMap(context: Context, requestedIndex: Int, sceneIndex: Int, isTour: Boolean): Bitmap? {
        synchronized(mediaLock){
            val result=prepared?.takeIf { it.index==requestedIndex && it.scene==sceneIndex && it.tour==isTour }?:return null
            depthReady=false
            prepared=result.copy(depth=null)
            return result.depth
        }
    }
    private fun fetchCatalogDepthMap(context: Context, requestedIndex: Int, sceneIndex: Int, isTour: Boolean): Bitmap? {
        val scene = if (isTour) tourScene(requestedIndex, sceneIndex)?.second else {
            val ids = panoramaIds()
            if (ids.isEmpty()) null else {
                val id = ids[((requestedIndex % ids.size) + ids.size) % ids.size]
                panoramaJson(id)
            }
        } ?: return null
        val effects = scene.optJSONObject("effects") ?: return null
        if (!BuildConfig.DEPTH_EDITOR&&!effects.optBoolean("parallaxEnabled", false)) return null
        val path = effects.optString("parallaxDepth")
        if (path.isBlank() || path == "null") return null
        val cacheKey = if(BuildConfig.DEPTH_EDITOR) "editor-depth-"+java.security.MessageDigest.getInstance("SHA-256").digest(path.toByteArray()).joinToString(""){"%02x".format(it)}+".png"
            else if (isTour) "quest-tour-depth-${scene.optInt("id")}.png"
            else "quest-depth-${scene.optInt("id")}.png"
        val source = downloadBitmap(context, path, cacheKey) ?: return null
        if(BuildConfig.DEPTH_EDITOR&&(source.width!=source.height*2||source.width !in 128..2048)){source.recycle();return null}
        return prepareDepthBitmap(source)
    }

    private fun panoramaDetail(context: Context, requestedIndex: Int): JSONObject? {
        val ids = panoramaIds()
        if (ids.isEmpty()) return null
        val index = ((requestedIndex % ids.size) + ids.size) % ids.size
        val id = ids[index]
        return panoramaJson(id)
    }

    @JvmStatic
    fun panoramaTitle(index: Int): String {
        return runCatching {
            val ids = panoramaIds()
            if (ids.isEmpty()) "Нет опубликованных панорам"
            else {
                val id = ids[((index % ids.size) + ids.size) % ids.size]
                panoramaJson(id).optString("title", "Панорама $id")
            }
        }.getOrDefault("MiniVR")
    }

    @JvmStatic
    fun loadDepthMap(context: Context, requestedIndex: Int): Bitmap? {
        val ids = panoramaIds()
        if (ids.isEmpty()) return null
        val index = ((requestedIndex % ids.size) + ids.size) % ids.size
        val id = ids[index]
        val detail = panoramaDetail(context, index) ?: return null
        val effects = detail.optJSONObject("effects") ?: return null
        if (!effects.optBoolean("parallaxEnabled", false)) return null
        val path = effects.optString("parallaxDepth")
        if (path.isBlank() || path == "null") return null
        val cached=cachedFile(context,path)
        val source = BitmapFactory.decodeFile(cached.absolutePath) ?: return null
        return prepareDepthBitmap(source)
    }

    @Volatile private var activeTourIndex=-1
    @Volatile private var activeTourScene=0
    @Volatile private var tourPanel=false
    @Volatile private var autoTour=false
    @Volatile private var audioPaused=false
    @Volatile private var tourPage=0
    @JvmStatic fun setTourMenu(index:Int,scene:Int,show:Boolean){
        if(activeTourIndex!=index){autoTour=false;tourPage=0}
        activeTourIndex=index;activeTourScene=scene;tourPanel=show
        QuestEducation.setAutoAdvance(autoTour&&QuestClassroom.group==0)
        if(show)tourPage=Math.floorMod(scene,maxOf(1,tourRows().size))/8
    }
    private fun tourRows():List<JSONObject>{
        val id=tourIds().getOrNull(activeTourIndex)?:return emptyList()
        val data=if(offlinePlayback)offlineTours.snapshot(id)?:return emptyList() else tourDetails[id]?:return emptyList()
        val arr=data.optJSONArray("scenes")?:return emptyList()
        val rows=(0 until arr.length()).mapNotNull{arr.optJSONObject(it)}
        val start=data.optJSONObject("tour")?.optInt("start_scene_id")?:0
        val at=rows.indexOfFirst{it.optInt("id")==start}.coerceAtLeast(0)
        return rows.drop(at)+rows.take(at)
    }
    @JvmStatic fun tourDuration():Int{
        if(offlinePlayback&&autoTour&&QuestClassroom.group==0){
            val rows=tourRows();if(rows.isEmpty())return 0
            return rows[Math.floorMod(activeTourScene,rows.size)].optInt("duration_seconds",20).coerceIn(5,600)
        }
        // Online tour timing is coordinated with narration and scene tasks by QuestEducation.
        return 0
    }
    @JvmStatic fun takeTourAdvance():Int{
        val pending=QuestEducation.takeAdvance()
        if(!pending||!autoTour||QuestClassroom.group!=0||activeTourIndex<0)return -1
        val count=tourRows().size
        return if(count>0)Math.floorMod(activeTourScene+1,count) else -1
    }
    @JvmStatic fun educationState():Int=if(BuildConfig.DEPTH_EDITOR)0 else QuestEducation.state()
    @JvmStatic fun educationButtonCount():Int=if(BuildConfig.DEPTH_EDITOR)0 else QuestEducation.buttonCount()
    @JvmStatic fun educationAction(action:Int):Int{if(!BuildConfig.DEPTH_EDITOR)QuestEducation.action(action);return educationState()}
    @JvmStatic fun educationGaze(yaw:Float,pitch:Float){if(!BuildConfig.DEPTH_EDITOR)QuestEducation.gaze(yaw,pitch)}
    @JvmStatic fun tourMenuAction(action:Int):Int{
        if(QuestClassroom.group!=0&&action!=5&&action!=6)return -1
        val rows=tourRows();val count=rows.size
        when(action){
            1->return if(count>0)Math.floorMod(activeTourScene-1,count) else -1
            2->return if(count>0)Math.floorMod(activeTourScene+1,count) else -1
            3->{autoTour=!autoTour;QuestEducation.setAutoAdvance(autoTour&&QuestClassroom.group==0)}
            4->{audioPaused=!audioPaused;QuestAudio.pauseByUser(audioPaused)}
            5->{QuestAudio.adjustVolume(-.15f)}
            6->{QuestAudio.adjustVolume(.15f)}
            7->{tourPage=(tourPage-1).coerceAtLeast(0)}
            8->{tourPage=(tourPage+1).coerceAtMost(maxOf(0,(count-1)/8))}
            in 100..107->{val n=tourPage*8+action-100;if(n<count)return n}
        }
        return -1
    }
    private val menuRevision=java.util.concurrent.atomic.AtomicInteger(0)
    private val menuWorker=java.util.concurrent.Executors.newSingleThreadExecutor()
    private data class MenuRequest(val context:Context,val selected:Int,val tour:Boolean,val version:Int)
    private data class MenuFrame(val bitmap:Bitmap,val geometry:Int,val version:Int)
    private val menuLock=Any()
    private var menuRequested:MenuRequest?=null
    private var menuPrepared:MenuFrame?=null
    private var menuBuilding=false
    private var menuVersion=0
    @Volatile private var deliveredGeometry=0
    @JvmStatic fun menuContentStamp():String =
        "${QuestClassroom.studentMode}|${QuestClassroom.signedIn}|${QuestClassroom.group}|${QuestClassroom.status}|${menuRevision.get()}|${catalogStatus}|${depthStatus}|${preloadStatus}|${QuestAudio.label()}|${if(BuildConfig.DEPTH_EDITOR)QuestDepthEditor.revision else QuestEducation.revision()}"
    @JvmStatic fun requestMenuBitmap(context:Context,selected:Int,tour:Boolean){
        synchronized(menuLock){
            menuRequested=MenuRequest(context.applicationContext,selected,tour,++menuVersion)
            if(menuBuilding)return
            menuBuilding=true
        }
        menuWorker.execute{
            while(true){
                val request=synchronized(menuLock){
                    val next=menuRequested
                    menuRequested=null
                    if(next==null)menuBuilding=false
                    next
                }?:break
                try{
                    val geometry=menuGeometry(request.selected,request.tour)
                    val image=menuBitmap(request.context,request.selected,true,request.tour)
                    synchronized(menuLock){
                        if(request.version==menuVersion&&geometry==menuGeometry(request.selected,request.tour)){
                            menuPrepared?.bitmap?.recycle()
                            menuPrepared=MenuFrame(image,geometry,request.version)
                        }else image.recycle()
                    }
                }catch(e:Exception){android.util.Log.w("MiniVRQuest","Menu preparation failed",e)}
            }
        }
    }
    @JvmStatic fun takeMenuBitmap():Bitmap?=synchronized(menuLock){
        val frame=menuPrepared?:return@synchronized null
        menuPrepared=null
        if(frame.version!=menuVersion){frame.bitmap.recycle();return@synchronized null}
        deliveredGeometry=frame.geometry
        frame.bitmap
    }
    @JvmStatic fun preparedMenuGeometry():Int=deliveredGeometry
    private val thumbnails=android.util.LruCache<String,Bitmap>(48)
    private val thumbPending=ConcurrentHashMap.newKeySet<String>()
    private val thumbFailed=ConcurrentHashMap<String,Long>()
    private val thumbWorkers=java.util.concurrent.Executors.newFixedThreadPool(2)
    private val favorites=ConcurrentHashMap.newKeySet<String>()
    @Volatile private var prefsLoaded=false
    @Volatile private var favoriteOnly=false
    @Volatile private var query=""
    @Volatile private var settings=false
    @JvmStatic fun menuScale():Float=panelScale
    @Volatile private var panelScale=1f
    private fun favoriteKey(tour:Boolean,id:Int)= "${if(tour)"t" else "p"}:$id"
    private fun showOfflineLibrary(context:Context){
        val activity=context as? android.app.Activity?:return
        if(QuestClassroom.group!=0)return
        cache(context)
        activity.runOnUiThread{
            val entries=offlineTours.entries()
            val labels=entries.map{(if(it.categoryTitle.isBlank())"" else it.categoryTitle+" · ")+it.title+" · "+it.scenes+" сцен · %.1f МБ".format(it.bytes/1048576.0)+if(it.complete)"" else " · неполная"}
            android.app.AlertDialog.Builder(activity).setTitle("Скачанные экскурсии")
                .setItems(labels.toTypedArray()){_,i->
                    val entry=entries[i]
                    android.app.AlertDialog.Builder(activity).setTitle(entry.title)
                        .setItems(arrayOf("Обновить / скачать заново","Удалить")){_,action->
                            if(action==0)saveOffline(activity,entry.id)
                            else if(tourIds().getOrNull(activeTourIndex)==entry.id)android.widget.Toast.makeText(activity,"Закройте экскурсию перед удалением",android.widget.Toast.LENGTH_SHORT).show()
                            else{offlineTours.remove(entry.id);cachedTourIds=null;menuRevision.incrementAndGet();showOfflineLibrary(activity)}
                        }.setNegativeButton("Назад"){_,_->showOfflineLibrary(activity)}.show()
                }.setPositiveButton("Скачать"){_,_->
                    val rows=rowsForOnlineTours()
                    android.app.AlertDialog.Builder(activity).setTitle("Выберите экскурсию") .setItems(rows.map{(if(it.optString("category_title").isBlank())"" else it.optString("category_title")+" · ")+it.optString("title")}.toTypedArray()){_,i->saveOffline(activity,rows[i].optInt("id"))}.setNegativeButton("Отмена",null).show()
                }.setNegativeButton("Закрыть",null).show()
        }
    }
    private fun rowsForOnlineTours():List<JSONObject>{
        val rows=catalogSnapshot?.optJSONArray("tours")?:return emptyList()
        return (0 until rows.length()).mapNotNull{rows.optJSONObject(it)}
    }
    private fun saveOffline(activity:android.app.Activity,id:Int){
        if(!offlineBusy.compareAndSet(false,true))return
        val cancelled=java.util.concurrent.atomic.AtomicBoolean(false)
        val dialog=android.app.ProgressDialog(activity).apply{
            setTitle("Скачивание экскурсии");setProgressStyle(android.app.ProgressDialog.STYLE_HORIZONTAL);setCancelable(false)
            setButton(android.content.DialogInterface.BUTTON_NEGATIVE,"Отмена"){_,_->cancelled.set(true)};show()
        }
        offlineWorker.execute{
            val result=runCatching{
                val data=JSONObject(getNetwork(URL(BASE+"api/mobile.php?action=tour&id=$id")).toString(Charsets.UTF_8))
                val rows=data.getJSONArray("scenes");val paths=mutableListOf<String>()
                val music=JSONObject(getNetwork(URL(BASE+"api/mobile.php?action=music")).toString(Charsets.UTF_8)).getJSONArray("tracks")
                data.put("offline_music",music)
                for(i in 0 until rows.length()){
                    val row=rows.getJSONObject(i)
                    require(row.optString("projection","360")=="360"&&row.optString("stereo","mono")=="mono"){"Неподдерживаемая панорама Quest"}
                    paths.add(row.getString("image"));paths.add(row.optString("scene_audio"))
                    val fx=row.optJSONObject("effects")?:JSONObject()
                    if(fx.optBoolean("parallaxEnabled"))paths.add(fx.optString("parallaxDepth"))
                    val track=fx.optInt("musicTrackId")
                    for(j in 0 until music.length()){val m=music.optJSONObject(j)?:continue;if(m.optInt("id")==track)paths.add(m.optString("file_path"))}
                }
                offlineTours.save(id,data,paths.filter{it.isNotBlank()&&it!="null"}.map{URL(URL(BASE),it).toString()},{cancelled.get()||activity.isDestroyed}){n,total->activity.runOnUiThread{dialog.max=total;dialog.progress=n}}
            }
            offlineBusy.set(false);cachedTourIds=null;menuRevision.incrementAndGet()
            activity.runOnUiThread{if(!activity.isDestroyed&&!activity.isFinishing){dialog.dismiss();android.widget.Toast.makeText(activity,if(result.isSuccess)"Экскурсия скачана" else "Не завершено: "+result.exceptionOrNull()?.message,android.widget.Toast.LENGTH_LONG).show();showOfflineLibrary(activity)}}
        }
    }
    private fun rowsFor(tour:Boolean):List<JSONObject>{
        if(tour&&offlineOnly&&::offlineTours.isInitialized)return offlineTours.entries().map{JSONObject().put("id",it.id).put("title",it.title+if(it.complete)" ✓" else " · неполная")}
        val rows=catalogSnapshot?.optJSONArray(if(tour)"tours" else "panoramas")?:return emptyList()
        val valid=if(tour)tourIds().toSet() else panoramaIds().toSet()
        return (0 until rows.length()).mapNotNull{rows.optJSONObject(it)}.filter{it.optInt("id") in valid}
    }
    private fun visibleRows(tour:Boolean):List<JSONObject> = rowsFor(tour).filter { row ->
        val categoryId=if(row.isNull("category_id"))-1 else row.optInt("category_id",-1)
        (!tour || offlineOnly || selectedTourCategoryId==-2 || categoryId==selectedTourCategoryId) &&
        (!favoriteOnly || favoriteKey(tour,row.optInt("id")) in favorites) &&
        (query.isBlank() || (row.optString("title")+" "+row.optString("tags")).contains(query,true))
    }
    private fun selectedTourCategoryLabel():String {
        if(selectedTourCategoryId==-2)return "Все направления"
        if(selectedTourCategoryId==-1)return "Без направления"
        val rows=catalogSnapshot?.optJSONArray("categories")?:return "Направление"
        for(i in 0 until rows.length()){val row=rows.optJSONObject(i)?:continue;if(row.optInt("id")==selectedTourCategoryId)return row.optString("title","Направление")}
        return "Направление"
    }
    private fun showTourCategoryPicker(context:Context){
        val activity=context as? android.app.Activity?:return
        val categories=catalogSnapshot?.optJSONArray("categories")?:org.json.JSONArray()
        val labels=mutableListOf("Все направления","Без направления")
        val ids=mutableListOf(-2,-1)
        for(i in 0 until categories.length()){
            val row=categories.optJSONObject(i)?:continue
            val id=row.optInt("id");if(id>0){ids.add(id);labels.add(row.optString("title","Направление"))}
        }
        val selected=ids.indexOf(selectedTourCategoryId).coerceAtLeast(0)
        activity.runOnUiThread{
            android.app.AlertDialog.Builder(activity).setTitle("Направление экскурсий")
                .setSingleChoiceItems(labels.toTypedArray(),selected){dialog,which->
                    selectedTourCategoryId=ids.getOrElse(which){-2};selectedIndexForCategory();dialog.dismiss()
                }.setNegativeButton("Отмена",null).show()
        }
    }
    private fun selectedIndexForCategory(){menuRevision.incrementAndGet()}

    @JvmStatic fun visibleCount(tour:Boolean):Int=visibleRows(tour).size
    @JvmStatic fun visibleIndex(tour:Boolean,index:Int):Int {
        val rows=visibleRows(tour);if(rows.isEmpty())return -1
        val id=rows[Math.floorMod(index,rows.size)].optInt("id")
        return (if(tour)tourIds() else panoramaIds()).indexOf(id)
    }
    fun serverSettings(context:Context){
        val activity=context as? android.app.Activity?:return
        activity.runOnUiThread{
            val input=android.widget.EditText(activity).apply{setSingleLine(true);setText(LocalServer.base(activity));hint="192.168.1.100:8080"}
            val dialog=android.app.AlertDialog.Builder(activity).setTitle("Сервер MiniVR").setMessage("Введите локальный IP и порт. После сохранения перезапустите приложение.").setView(input).setNegativeButton("Отмена",null).setNeutralButton("Основной сервер",null).setPositiveButton("Сохранить",null).create()
            dialog.setOnShowListener{
                fun save(value:String){runCatching{LocalServer.save(activity,value)}.onSuccess{dialog.dismiss();activity.finish();android.os.Handler(android.os.Looper.getMainLooper()).postDelayed({android.os.Process.killProcess(android.os.Process.myPid())},300)}.onFailure{input.error=it.message?:"Неверный адрес"}}
                dialog.getButton(-1).setOnClickListener{save(input.text.toString())};dialog.getButton(-3).setOnClickListener{save(BuildConfig.API_BASE)}
            };dialog.show()
        }
    }
    @JvmStatic fun menuAction(context:Context,action:Int,tour:Boolean,index:Int):Int {
        if(action==33&&!BuildConfig.DEPTH_EDITOR){serverSettings(context);return index}
        if(action==30&&!BuildConfig.DEPTH_EDITOR){QuestClassroom.open(context);return index}
        if(action==31&&!BuildConfig.DEPTH_EDITOR){showOfflineLibrary(context);return index}
        if(action==32&&!BuildConfig.DEPTH_EDITOR){offlineOnly=!offlineOnly;favoriteOnly=false;query="";settings=false;selectedTourCategoryId=-2;menuRevision.incrementAndGet();return 0}
        if(action==34&&!BuildConfig.DEPTH_EDITOR){if(tour&&!offlineOnly)showTourCategoryPicker(context);return index}
        when(action){
            15,16,17,19 -> {
                parallaxQuality=if(action==19)3 else action-15
                context.getSharedPreferences("minivr-menu",0).edit().putInt("parallaxQuality",parallaxQuality).apply()
            }
            18 -> {
                parallaxQuality=(parallaxQuality+1)%4
                context.getSharedPreferences("minivr-menu",0).edit().putInt("parallaxQuality",parallaxQuality).apply()
            }
            21,22 -> {
                if(!BuildConfig.DEPTH_EDITOR){renderMode=action-21;context.getSharedPreferences("minivr-menu",0).edit().putInt("depthRenderMode",renderMode).apply();menuRevision.incrementAndGet()}
            }
            20 -> {
                renderMode=if(BuildConfig.DEPTH_EDITOR)0 else context.getSharedPreferences("minivr-menu",0).getInt("depthRenderMode",0).coerceIn(0,1)
                parallaxQuality=context.getSharedPreferences("minivr-menu",0).getInt("parallaxQuality",2).coerceIn(0,3)
            }
            11 -> return if(settings)1 else 0
            12 -> {userStrength=(userStrength-.25f).coerceAtLeast(0f)}
            13 -> {userStrength=(userStrength+.25f).coerceAtMost(2f)}
            1 -> {offlineOnly=false;favoriteOnly=false;settings=false;query="";selectedTourCategoryId=-2;return 0}
            2 -> {offlineOnly=false;favoriteOnly=false;settings=false;query="";return 0}
            3 -> {favoriteOnly=!favoriteOnly;settings=false;return 0}
            4 -> {settings=!settings;return index}
            5 -> {if(!BuildConfig.DEPTH_EDITOR)QuestClassroom.open(context) else startCatalog();return index}
            6 -> {val rows=visibleRows(tour);val row=rows.getOrNull(Math.floorMod(index,maxOf(1,rows.size)))?:return index
                val key=favoriteKey(tour,row.optInt("id"));if(!favorites.add(key))favorites.remove(key)
                context.getSharedPreferences("minivr-menu",0).edit().putStringSet("favorites",HashSet(favorites)).apply()
                return if(favoriteOnly)0 else index}
            7 -> {panelScale=(panelScale-.15f).coerceAtLeast(.75f)}
            8 -> {panelScale=(panelScale+.15f).coerceAtMost(1.3f)}
            9 -> {query="";return 0}
            in 100..199 -> {val chars="АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 "
                val ch=chars.getOrNull(action-100);if(ch!=null&&query.length<40)query+=ch;return 0}
            10 -> {query=query.dropLast(1);return 0}
        }
        return index
    }
    private fun thumb(context:Context,row:JSONObject,tour:Boolean):Bitmap? {
        val url=row.optString(if(tour)"cover" else "preview")
        if(url.isBlank()||url=="null"||!url.contains("-card.")&&!url.contains("-thumb.")&&!tour)return null
        synchronized(thumbnails){thumbnails.get(url)?.let{return it}}
        if(System.currentTimeMillis()-(thumbFailed[url]?:0L)>60000L && thumbPending.size<24 && thumbPending.add(url)){
            val app=context.applicationContext
            thumbWorkers.execute {
                try{
                    val bytes=get(URL(URL(BASE),url))
                    val opts=BitmapFactory.Options().apply{inJustDecodeBounds=true}
                    BitmapFactory.decodeByteArray(bytes,0,bytes.size,opts)
                    var sample=1
                    while(opts.outWidth/sample>480||opts.outHeight/sample>240)sample*=2
                    val bitmap=BitmapFactory.decodeByteArray(bytes,0,bytes.size,BitmapFactory.Options().apply{inSampleSize=sample})
                    if(bitmap!=null){synchronized(thumbnails){thumbnails.put(url,bitmap)};menuRevision.incrementAndGet()}
                }catch(e:Exception){thumbFailed[url]=System.currentTimeMillis();android.util.Log.w("MiniVRQuest","Thumbnail unavailable: ${e.message}")}
                finally{thumbPending.remove(url)}
            }
        }
        return null
    }
    // Geometry metadata uses the same page and layout as the menu texture.
    @JvmStatic fun menuGeometry(selectedIndex:Int,isTour:Boolean):Int {
        if(!BuildConfig.DEPTH_EDITOR&&QuestEducation.active)return 700+QuestEducation.buttonCount()
        if(!BuildConfig.DEPTH_EDITOR&&(QuestClassroom.group!=0))return 801
        if(BuildConfig.DEPTH_EDITOR&&QuestDepthEditor.panel)return 600
        if(BuildConfig.DEPTH_EDITOR)return 500+minOf(12,(visibleRows(false).size-(selectedIndex/12)*12).coerceAtLeast(0))
        if(extraPanel!=0)return (extraPanel+2)*100
        if(tourPanel)return 100+minOf(8,(tourRows().size-tourPage*8).coerceAtLeast(0))
        if(settings)return 200
        val count=visibleRows(isTour).size
        val page=if(count==0)0 else Math.floorMod(selectedIndex,count)/12
        return minOf(12,(count-page*12).coerceAtLeast(0))
    }

    @JvmStatic
    fun menuBitmap(context: Context, selectedIndex: Int, visible: Boolean, isTour: Boolean): Bitmap {
        if(BuildConfig.DEPTH_EDITOR&&QuestDepthEditor.panel)return QuestDepthEditor.makePanel()
        if(!BuildConfig.DEPTH_EDITOR&&QuestEducation.active)return QuestEducation.bitmap()
        val bitmap=Bitmap.createBitmap(2048,1024,Bitmap.Config.ARGB_8888)
        if(!visible)return bitmap
        cache(context)
        if(!prefsLoaded){favorites.addAll(context.getSharedPreferences("minivr-menu",0).getStringSet("favorites",emptySet())?:emptySet());prefsLoaded=true}
        val canvas=Canvas(bitmap);canvas.scale(2f,2f)
        val paint=Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
        fun rect(x:Float,y:Float,w:Float,h:Float,color:Int,r:Float=8f){paint.color=color;canvas.drawRoundRect(RectF(x,y,x+w,y+h),r,r,paint)}
        fun text(s:String,x:Float,y:Float,size:Float,color:Int=Color.WHITE,maxWidth:Float=1000f){
            paint.color=color;paint.textSize=size;paint.typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)
            val n=paint.breakText(s,true,maxWidth,null);canvas.drawText(if(n<s.length)s.take(maxOf(0,n-1))+"…" else s,x,y,paint)
        }
        val cyan=Color.rgb(83,221,239);val dark=Color.rgb(11,29,42);val active=Color.rgb(20,78,95)
        rect(0f,0f,1024f,512f,Color.argb(245,5,15,24))
        text("MINI VR",18f,28f,24f,cyan)
        if(!BuildConfig.DEPTH_EDITOR&&(QuestClassroom.group!=0)){
            text(if(QuestClassroom.studentMode)"Режим ученика" else "Учебная экскурсия",165f,28f,24f,cyan)
            text(QuestClassroom.status,40f,165f,30f,Color.WHITE,940f)
            text(if(QuestClassroom.studentMode)"Автовход включён · группа "+QuestClassroom.group else preloadStatus,40f,210f,22f,cyan)
            rect(40f,280f,450f,70f,dark);text("Настройки ученика / группы",58f,325f,24f,cyan)
            return bitmap
        }
        if(BuildConfig.DEPTH_EDITOR){
            val rows=visibleRows(false);val page=selectedIndex/12;val pages=maxOf(1,(rows.size+11)/12)
            text("РЕДАКТОР · "+catalogStatus,165f,28f,22f,cyan,835f)
            text("Код: "+QuestDepthEditor.displayKey(),18f,57f,19f,Color.WHITE,850f)
            rect(850f,37f,156f,32f,dark);text("Обновить",866f,60f,18f)
            rows.drop(page*12).take(12).forEachIndexed{i,row->val x=18f+i%4*249f;val y=84f+i/4*108f;rect(x,y,240f,102f,dark);thumb(context,row,false)?.let{canvas.drawBitmap(it,null,RectF(x+4,y+4,x+236,y+70),paint)};text(row.optString("title"),x+6,y+92,16f,Color.WHITE,225f)}
            rect(18f,466f,90f,35f,dark);text("←",40f,491f,24f);rect(116f,466f,90f,35f,dark);text("→",140f,491f,24f);text("Стр. ${page+1}/$pages · ${rows.size} панорам",230f,491f,20f,cyan)
            return bitmap
        }
        if(extraPanel!=0){
            rect(830f,6f,176f,32f,dark);text("Назад",849f,28f,18f)
            if(extraPanel==1){
                text(currentDescriptionTitle.ifBlank{"Описание"},175f,29f,23f,cyan,630f)
                paint.textSize=23f
                val lines=mutableListOf<String>()
                for(paragraph in currentDescription.ifBlank{"Описание не задано"}.split('\n')){
                    var rest=paragraph
                    if(rest.isEmpty())lines.add("")
                    while(rest.isNotEmpty()){
                        var n=paint.breakText(rest,true,960f,null).coerceAtLeast(1)
                        if(n<rest.length){val space=rest.lastIndexOf(' ',n-1);if(space>0)n=space+1}
                        lines.add(rest.take(n).trimEnd());rest=rest.drop(n)
                    }
                }
                val pages=maxOf(1,(lines.size+10)/11);descriptionPage=descriptionPage.coerceIn(0,pages-1)
                lines.drop(descriptionPage*11).take(11).forEachIndexed{i,line->text(line,25f,77f+i*32f,23f,Color.WHITE,970f)}
                rect(18f,460f,125f,38f,dark);text("←",45f,486f,22f)
                rect(151f,460f,125f,38f,dark);text("→",178f,486f,22f)
                text("${descriptionPage+1}/$pages",300f,486f,20f,cyan)
            }else{
                text("Музыкальный плеер",175f,29f,23f,cyan)
                text(QuestAudio.label(),30f,155f,30f,Color.WHITE,960f)
                listOf("← Трек","▶ / Пауза","Трек →").forEachIndexed{i,label->val x=30f+i*325f;rect(x,230f,310f,76f,dark);text(label,x+20,278f,24f,cyan)}
            }
            return bitmap
        }
        if(tourPanel){
            val rows=tourRows();val current=Math.floorMod(activeTourScene,maxOf(1,rows.size))
            val name=tourIds().getOrNull(activeTourIndex)?.let{tourDetails[it]?.optJSONObject("tour")?.optString("title")}?: "Экскурсия"
            text(name,175f,29f,23f,cyan,630f)
            rect(830f,6f,176f,32f,dark);text("В каталог",849f,28f,18f)
            text("Сцена ${current+1} / ${rows.size} · "+depthStatus+" · "+preloadStatus,18f,67f,20f,cyan,700f)
            rect(730f,45f,276f,40f,dark);text(qualityLabel()+" ↻",740f,72f,18f,cyan,255f)
            text(rows.getOrNull(current)?.optString("title")?:"",18f,96f,22f,Color.WHITE,980f)
            for(i in 0..7){
                val row=rows.getOrNull(tourPage*8+i)?:continue
                val x=18f+(i%4)*249f;val y=110f+(i/4)*126f
                rect(x,y,240f,118f,if(tourPage*8+i==current)active else dark)
                thumb(context,row,false)?.let{canvas.drawBitmap(it,null,RectF(x+4,y+4,x+236,y+86),paint)}
                text(row.optString("title"),x+7,y+109,17f,Color.WHITE,225f)
            }
            val controls=listOf("← Сцена","Сцена →",if(autoTour)"Авто: вкл" else "Авто: выкл",if(audioPaused)"Звук: пауза" else "Звук: вкл","Громк. −","Громк. +","3D −","3D +")
            controls.forEachIndexed{i,label->val x=18f+(i%4)*249f;val y=366f+(i/4)*42f;rect(x,y,240f,38f,dark);text(label,x+10,y+26,18f,cyan)}
            rect(18f,460f,125f,38f,dark);text("← Страница",25f,486f,16f)
            rect(151f,460f,125f,38f,dark);text("Страница →",158f,486f,16f)
            text("${tourPage+1}/${maxOf(1,(rows.size+7)/8)}",290f,486f,19f,cyan)
            rect(400f,460f,250f,38f,dark);text("ⓘ Описание",420f,486f,18f,cyan)
            rect(660f,460f,250f,38f,dark);text("♫ Музыка",680f,486f,18f,cyan)
            return bitmap
        }
        val tabs=listOf("Панорамы","Экскурсии","Избранное","Настройки",if(QuestClassroom.studentMode)"Ученик ✓" else "Группы")
        tabs.forEachIndexed { i,s->val x=158f+i*166f;rect(x,6f,160f,32f,if((i==0&&!isTour&&!favoriteOnly&&!settings)||(i==1&&isTour&&!favoriteOnly&&!settings)||(i==2&&favoriteOnly)||(i==3&&settings))active else dark);text(s,x+9f,27f,16f,cyan,145f)}
        val rows=visibleRows(isTour);val selected=if(rows.isEmpty())0 else Math.floorMod(selectedIndex,rows.size);val page=selected/12
        if(settings){
            text("Размер меню",32f,95f,25f);text("Расстояние 2,5 м",32f,130f,18f,cyan)
            rect(32f,160f,200f,50f,dark);text("− Уменьшить",45f,191f,20f)
            rect(250f,160f,200f,50f,dark);text("+ Увеличить",263f,191f,20f)
            text("Масштаб: ${(panelScale*100).toInt()}%",32f,248f,20f)
            rect(32f,280f,200f,50f,dark);text("− 3D",45f,311f,20f)
            rect(250f,280f,200f,50f,dark);text("+ 3D",263f,311f,20f)
            text("Сила 3D: ${(userStrength*100).toInt()}% · "+depthStatus,32f,365f,20f,cyan,440f)
            text("Качество 3D",490f,95f,25f,cyan)
            listOf("3 — базовое","6 — среднее","12 — высокое","24 — экспериментальное").forEachIndexed{i,label->val y=120f+i*57f;rect(490f,y,500f,50f,if(parallaxQuality==i)active else dark);text((if(parallaxQuality==i)"✓ " else "")+label,506f,y+33f,23f,cyan)}
            text("Режим отображения 3D",32f,391f,19f,cyan)
            rect(32f,400f,450f,50f,if(renderMode==0)active else dark);text((if(renderMode==0)"✓ " else "")+"Параллакс",50f,432f,23f)
            rect(490f,400f,500f,50f,if(renderMode==1)active else dark);text((if(renderMode==1)"✓ " else "")+"По карте глубины",506f,432f,23f)
            rect(490f,350f,500f,38f,dark);text("Сервер: "+BASE,506f,375f,18f,cyan,470f)
            rect(18f,466f,240f,35f,dark);text("Офлайн-библиотека",25f,489f,17f,cyan)
            rect(270f,466f,260f,35f,dark);text("Скачанные: "+if(offlineOnly)"вкл" else "выкл",280f,489f,17f,cyan)
            rect(540f,466f,220f,35f,dark);text("ⓘ Описание",550f,489f,18f,cyan)
            rect(770f,466f,235f,35f,dark);text("♫ Музыка",785f,489f,18f,cyan)
        }else{
            rect(18f,46f,988f,30f,dark);text(if(offlineOnly)"Скачанные экскурсии" else "Поиск: "+query,27f,67f,17f,cyan,780f)
            text("Очистить",910f,67f,16f,cyan)
            for(i in 0..11){
                val row=rows.getOrNull(page*12+i)?:continue
                val x=18f+(i%4)*249f;val y=84f+(i/4)*108f
                rect(x,y,240f,102f,if(page*12+i==selected)active else dark)
                val img=thumb(context,row,isTour)
                if(img!=null)canvas.drawBitmap(img,null,RectF(x+4,y+4,x+236,y+74),paint)
                else text(if(isTour)"ЭКСКУРСИЯ" else "360°",x+74,y+45,22f,cyan)
                text(row.optString("title"),x+7,y+94,15f,Color.WHITE,225f)
                if(favoriteKey(isTour,row.optInt("id")) in favorites)text("★",x+213,y+25,20f,Color.YELLOW)
            }
            if(rows.isEmpty())text(catalogStatus,32f,150f,22f,cyan,950f)
            val chars="АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 "
            chars.forEachIndexed{i,ch->val x=18f+(i%35)*27.5f;val y=412f+(i/35)*24f;rect(x,y,25f,22f,dark,3f);text(ch.toString(),x+4,y+17,15f)}
            rect(981f,436f,25f,22f,dark);text("⌫",983f,452f,15f)
            rect(18f,466f,90f,35f,dark);text("←",48f,490f,23f,cyan)
            rect(116f,466f,90f,35f,dark);text("→",146f,490f,23f,cyan)
            rect(214f,466f,135f,35f,dark);text("★ Избранное",221f,489f,16f,cyan)
            rect(360f,466f,170f,35f,dark);text("▦ "+selectedTourCategoryLabel(),368f,489f,15f,cyan,155f)
            text("${page+1}/${maxOf(1,(rows.size+11)/12)} · ${rows.size}",535f,489f,16f,cyan)
            rect(540f,466f,220f,35f,dark);text("ⓘ Описание",550f,489f,18f,cyan)
            rect(770f,466f,235f,35f,dark);text("♫ Музыка",785f,489f,18f,cyan)
        }
        return bitmap
    }

    @JvmStatic
    fun loadPanorama(context: Context, requestedIndex: Int): Bitmap? {
        val ids = panoramaIds()
        if (ids.isEmpty()) return null
        val index = ((requestedIndex % ids.size) + ids.size) % ids.size
        val id = ids[index]
        val cached=cachedFile(context,panoramaJson(id).getString("image"))
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(cached.absolutePath, bounds)
        var sample = 1
        while (bounds.outWidth / sample > 8192 || bounds.outHeight / sample > 4096) sample *= 2
        val options = BitmapFactory.Options().apply {
            inSampleSize = sample
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        return BitmapFactory.decodeFile(cached.absolutePath, options)
    }
}
