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
    private const val BASE = "https://vr.specdpo.ru/"
    @Volatile private var lastLoadError = ""
    @Volatile private var catalogSnapshot: JSONObject? = null
    @Volatile private var catalogStatus = "Загрузка каталога…"
    private val catalogLoading = java.util.concurrent.atomic.AtomicBoolean(false)
    @JvmStatic fun startCatalog() {
        if (!catalogLoading.compareAndSet(false, true)) return
        catalogStatus = "Загрузка каталога…"
        Thread {
            try {
                val data = JSONObject(get(URL(BASE + "api/mobile.php?action=catalog")).toString(Charsets.UTF_8))
                require(data.optJSONArray("panoramas") != null && data.optJSONArray("tours") != null) { "Invalid catalogue JSON" }
                catalogSnapshot = data
                cachedPanoramaIds = null; cachedTourIds = null
                lastLoadError = ""
                android.util.Log.i("MiniVRQuest", "Catalogue loaded: panoramas=${data.optJSONArray("panoramas")?.length()}, tours=${data.optJSONArray("tours")?.length()}")
                catalogStatus = "Каталог загружен"
            } catch (e: Exception) {
                catalogStatus = "Ошибка: "+(e.message ?: e.javaClass.simpleName).take(38)
                android.util.Log.e("MiniVRQuest", "Catalogue request failed: ${e.javaClass.name}: ${e.message}", e)
            } finally { catalogLoading.set(false) }
        }.start()
    }

    private fun get(url: URL): ByteArray {
        var failure: java.io.IOException? = null
        for (attempt in 1..3) {
            try { return getOnce(url) }
            catch (e: java.io.IOException) {
                failure=e
                android.util.Log.w("MiniVRQuest","Network attempt $attempt/3 ${url.path}?${url.query.orEmpty()}: ${e.message}")
                if(attempt<3) Thread.sleep(500L*attempt)
            }
        }
        throw failure ?: java.io.IOException("Network error")
    }
    private fun getOnce(url: URL): ByteArray {
        require(url.protocol == "https") { "MiniVR media must use HTTPS" }
        val connection = (url.openConnection() as HttpURLConnection).apply {
            connectTimeout = 10000
            readTimeout = 20000
            instanceFollowRedirects = false
            setRequestProperty("Accept", "*/*")
            setRequestProperty("Connection", "close")
            useCaches = false
            setRequestProperty("User-Agent", "MiniVR-Quest/0.1")
        }
        try {
            val code = connection.responseCode
            android.util.Log.i("MiniVRQuest", "HTTP $code ${url.host}${url.path}?${url.query.orEmpty()} type=${connection.contentType}")
            check(code == 200) { "HTTP $code ${connection.responseMessage}" }
            return connection.inputStream.use { input ->
                val output = java.io.ByteArrayOutputStream()
                val buffer = ByteArray(64 * 1024)
                var total = 0
                while (true) {
                    val n = input.read(buffer)
                    if (n < 0) break
                    total += n
                    require(total <= 120 * 1024 * 1024) { "Panorama file is too large" }
                    output.write(buffer, 0, n)
                }
                output.toByteArray()
            }
        } finally {
            connection.disconnect()
        }
    }

    private val panoramaDetails = ConcurrentHashMap<Int, JSONObject>()
    private val tourDetails = ConcurrentHashMap<Int, JSONObject>()

    private fun panoramaJson(id: Int): JSONObject = panoramaDetails[id] ?: run {
        val value = JSONObject(get(URL(BASE + "api/mobile.php?action=panorama&id=$id")).toString(Charsets.UTF_8))
            .getJSONObject("panorama")
        panoramaDetails.putIfAbsent(id, value) ?: value
    }

    private fun tourJson(id: Int): JSONObject = tourDetails[id] ?: run {
        val value = JSONObject(get(URL(BASE + "api/mobile.php?action=tour&id=$id")).toString(Charsets.UTF_8))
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
        val catalog = catalogSnapshot ?: return emptyList()
        val rows = catalog.optJSONArray("tours") ?: return emptyList()
        val ids = (0 until rows.length()).mapNotNull { i ->
            rows.optJSONObject(i)?.optInt("id")?.takeIf { it > 0 }
        }
        cachedTourIds = ids
        return ids
    }

    @JvmStatic
    fun catalogCount(isTour: Boolean): Int =
        runCatching { if (isTour) tourIds().size else panoramaIds().size }.getOrDefault(0)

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
        val cached = File(context.cacheDir, cacheName)
        if (!cached.exists() || cached.length() == 0L) {
            val bytes = get(URL(URL(BASE), path))
            val temp = File.createTempFile("quest-media-", ".part", context.cacheDir)
            try {
                temp.writeBytes(bytes)
                if (!temp.renameTo(cached)) {
                    cached.delete()
                    check(temp.renameTo(cached)) { "Cannot cache media" }
                }
            } finally { temp.delete() }
        }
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
    private val mediaLoading=java.util.concurrent.atomic.AtomicBoolean(false)
    @JvmStatic fun requestMedia(context:Context,index:Int,scene:Int,tour:Boolean):Boolean {
        if(!mediaLoading.compareAndSet(false,true))return false
        prepared=null
        lastLoadError="Загрузка панорамы…"
        val app=context.applicationContext
        Thread {
            var image:Bitmap?=null
            var depth:Bitmap?=null
            try {
                image=loadSelectedBitmap(app,index,scene,tour)
                if(image==null)lastLoadError="Изображение недоступно"
                else {
                    lastLoadError="Загрузка карты глубины…"
                    depth=runCatching { fetchCatalogDepthMap(app,index,scene,tour) }.onFailure {
                        android.util.Log.w("MiniVRQuest","Depth unavailable",it)
                    }.getOrNull()
                    lastLoadError=""
                }
            } catch(e:Exception) {
                lastLoadError="Ошибка: "+(e.message?:e.javaClass.simpleName)
                android.util.Log.e("MiniVRQuest",lastLoadError,e)
            } finally {
                prepared=Prepared(index,scene,tour,image,depth)
                mediaLoading.set(false)
            }
        }.start()
        return true
    }
    @JvmStatic fun mediaState():Int = if(mediaLoading.get())0 else if(prepared?.image!=null)1 else -1
    @JvmStatic
    fun loadCatalogBitmap(context: Context, requestedIndex: Int, sceneIndex: Int, isTour: Boolean): Bitmap? {
        return prepared?.takeIf { it.index==requestedIndex && it.scene==sceneIndex && it.tour==isTour }?.image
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
            return downloadBitmap(context, image, "quest-panorama-$id.img")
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
        val scene=runCatching{if(isTour)tourScene(index,sceneIndex)?.second else panoramaDetailForIndex(index)}.getOrNull()
        QuestAudio.enter(scene?.optString("scene_audio"),scene?.optJSONObject("effects")?.optInt("musicTrackId",0)?:0)
    }
    internal fun soundtrack(id:Int):String? = runCatching {
        val rows=JSONObject(get(URL(BASE+"api/mobile.php?action=music")).toString(Charsets.UTF_8)).optJSONArray("tracks")?:return null
        (0 until rows.length()).mapNotNull{rows.optJSONObject(it)}.firstOrNull{it.optInt("id")==id}?.optString("file_path")
    }.getOrNull()
    internal fun audioUrl(path:String?):String? = runCatching {
        if(path.isNullOrBlank()||path=="null")return null
        URL(URL(BASE),path).takeIf{it.protocol=="https"}?.toString()
    }.getOrNull()
    @JvmStatic fun audioState(state:Int){QuestAudio.state(state)}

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
        val result=prepared?.takeIf { it.index==requestedIndex && it.scene==sceneIndex && it.tour==isTour }
        prepared=null
        return result?.depth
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
        if (!effects.optBoolean("parallaxEnabled", false)) return null
        val path = effects.optString("parallaxDepth")
        if (path.isBlank() || path == "null") return null
        val cacheKey = if (isTour) "quest-tour-depth-${scene.optInt("id")}.png"
            else "quest-depth-${scene.optInt("id")}.png"
        val source = downloadBitmap(context, path, cacheKey) ?: return null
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
        val cached = File(context.cacheDir, "quest-depth-$id.png")
        if (!cached.exists() || cached.length() == 0L) {
            val bytes = get(URL(URL(BASE), path))
            val temp = File.createTempFile("quest-depth-", ".part", context.cacheDir)
            try {
                temp.writeBytes(bytes)
                if (!temp.renameTo(cached)) {
                    cached.delete()
                    check(temp.renameTo(cached)) { "Cannot cache depth map" }
                }
            } finally { temp.delete() }
        }
        val source = BitmapFactory.decodeFile(cached.absolutePath) ?: return null
        return prepareDepthBitmap(source)
    }

    @JvmStatic
    fun menuBitmap(context: Context, selectedIndex: Int, visible: Boolean, isTour: Boolean): Bitmap {
        val bitmap = Bitmap.createBitmap(1024, 512, Bitmap.Config.ARGB_8888)
        if (!visible) return bitmap
        val canvas = Canvas(bitmap)
        val panel = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(226, 9, 20, 32) }
        val border = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(235, 65, 205, 226); style = Paint.Style.STROKE; strokeWidth = 4f
        }
        canvas.drawRoundRect(RectF(72f, 42f, 952f, 470f), 32f, 32f, panel)
        canvas.drawRoundRect(RectF(72f, 42f, 952f, 470f), 32f, 32f, border)
        val title = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.WHITE; textSize = 52f; typeface = Typeface.create("sans-serif-medium", Typeface.BOLD)
        }
        val body = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(192, 222, 235); textSize = 30f; typeface = Typeface.create("sans-serif", Typeface.NORMAL)
        }
        val accent = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(88, 225, 239); textSize = 34f; typeface = Typeface.create("sans-serif-medium", Typeface.BOLD)
        }
        val ids = runCatching { if (isTour) tourIds() else panoramaIds() }.getOrDefault(emptyList())
        val safeIndex = if (ids.isEmpty()) 0 else ((selectedIndex % ids.size) + ids.size) % ids.size
        val rows = catalogSnapshot?.optJSONArray(if (isTour) "tours" else "panoramas")
        val selectedId = ids.getOrNull(safeIndex)
        val itemTitle = if (selectedId == null) catalogStatus else
            (0 until (rows?.length() ?: 0)).mapNotNull { rows?.optJSONObject(it) }
                .firstOrNull { it.optInt("id") == selectedId }?.optString("title")
                ?: "Материал $selectedId"
        canvas.drawText("MINIVR  /  QUEST 3", 118f, 120f, accent)
        canvas.drawText(if (isTour) "Выбор экскурсии" else "Выбор панорамы", 118f, 190f, title)
        canvas.drawText((lastLoadError.ifBlank { itemTitle }).take(46), 118f, 268f, body)
        canvas.drawText(if (ids.isEmpty()) catalogStatus else "${safeIndex + 1} из ${ids.size}", 118f, 330f, accent)
        body.textSize = 25f
        canvas.drawText("Левый стик ↑/↓ — панорамы или экскурсии", 118f, 394f, body)
        canvas.drawText("Правый стик ←/→ — листать; курок — открыть", 118f, 424f, body)
        body.textSize = 22f
        canvas.drawText("B — меню / повтор загрузки каталога", 118f, 452f, body)
        return bitmap
    }

    @JvmStatic
    fun loadPanorama(context: Context, requestedIndex: Int): Bitmap? {
        val ids = panoramaIds()
        if (ids.isEmpty()) return null
        val index = ((requestedIndex % ids.size) + ids.size) % ids.size
        val id = ids[index]
        val cached = File(context.cacheDir, "quest-panorama-$id.jpg")
        if (!cached.exists() || cached.length() == 0L) {
            val detailBytes = get(URL(BASE + "api/mobile.php?action=panorama&id=$id"))
            val detail = JSONObject(detailBytes.toString(Charsets.UTF_8)).getJSONObject("panorama")
            val image = detail.getString("image")
            val imageUrl = URL(URL(BASE), image)
            val bytes = get(imageUrl)
            val temp = File.createTempFile("quest-panorama-", ".part", context.cacheDir)
            try {
                temp.writeBytes(bytes)
                if (!temp.renameTo(cached)) {
                    cached.delete()
                    check(temp.renameTo(cached)) { "Cannot cache panorama" }
                }
            } finally {
                temp.delete()
            }
        }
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
