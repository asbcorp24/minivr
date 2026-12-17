package ru.specdpo.minivr

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.io.IOException

data class CatalogEntry(
    val id: Int,
    val title: String,
    val isTour: Boolean,
    val description: String = "",
    val thumbnail: String? = null,
    val format: String = "",
    val categoryId: Int? = null,
    val categoryTitle: String = ""
)
data class MusicTrack(val id: Int, val title: String, val artist: String, val path: String)

data class Panorama3DObject(val id:Int,val name:String,val url:String,val format:String,val settings:JSONObject)

data class SceneEntry(
    val id: Int,
    val panoramaId: Int,
    val title: String,
    val description: String,
    val image: String,
    val projection: String,
    val stereo: String,
    val effects: JSONObject,
    val durationSeconds: Int?,
    val audio: String?,
    val guidedPoints: JSONArray,
    val lat: Double?,
    val lng: Double?,
    val tilesManifest: String?,
    val preview: String? = null,
    val objects: List<Panorama3DObject> = emptyList(),
    val startYaw: Float? = null,
    val startPitch: Float? = null,
    val startFov: Float? = null,
    val cameraFrames: JSONArray = JSONArray()
)

data class TileLevel(val number: Int, val width: Int, val height: Int, val columns: Int, val rows: Int)
data class TileManifest(val path: String, val tileSize: Int, val levels: List<TileLevel>) {
    fun imagePath(level: TileLevel, x: Int, y: Int): String =
        path.substringBefore('?').substringBeforeLast('/') + "/${level.number}/${x}_${y}.jpg" + path.substringAfter('?',"").let{if(it.isEmpty())"" else "?$it"}
}

data class HotspotEntry(
    val sceneId: Int,
    val type: String,
    val label: String,
    val yaw: Float,
    val pitch: Float,
    val content: String?,
    val targetSceneId: Int?,
    val imageStereo: String
)

data class TourEntry(
    val id: Int,
    val title: String,
    val startSceneId: Int?,
    val scenes: List<SceneEntry>,
    val hotspots: List<HotspotEntry>
)

/** HTTPS read-only client. PHP remains the source of published assets and tour permissions. */
class MiniVrApi(baseUrl: String, private val imageCache: File, budget:()->Long={NativeMediaCache.DEFAULT_LIMIT}) {
    private val base = URL(baseUrl.trimEnd('/') + "/")
    private val disk=NativeMediaCache(imageCache,budget)
    val offlineTours=OfflineTours(File(imageCache.parentFile,"offline-tours"),disk).also{it.retain()}
    @Volatile var offlinePlayback=false
    fun cacheBytes()=disk.bytes()
    fun trimCache(clear:Boolean=false)=disk.trim(clear)
    fun pinMedia(paths:Collection<String>)=disk.pin(paths.mapNotNull{url(it)})
    fun cachedAudio(path:String?):String?=url(path)?.let{disk.cached(it)?.absolutePath?:if(offlinePlayback)null else it}
    fun prefetch(path:String,cancelled:()->Boolean={false}){url(path)?.let{disk.download(it,cancelled)}}
    init { require(LocalServer.allowed(base)) { "Only HTTPS MiniVR servers are supported" } }

    fun url(path: String?): String? {
        if (path.isNullOrBlank() || path == "null") return null
        val resolved = URL(base, path)
        require(LocalServer.allowed(resolved)&&(!LocalServer.local(base.toString())||LocalServer.sameOrigin(base,resolved))) { "Media must use HTTPS" }
        return resolved.toString()
    }

    private fun connection(path: String): HttpURLConnection {
        val target = URL(base, path)
        require(LocalServer.allowed(target)&&(!LocalServer.local(base.toString())||LocalServer.sameOrigin(base,target)))
        return (target.openConnection() as HttpURLConnection).apply {
            connectTimeout = 15000
            readTimeout = 60000
            instanceFollowRedirects = false
            setRequestProperty("Accept", "application/json, image/*")
        }
    }

    private fun json(path: String, offline: Boolean = false, requireNetwork: Boolean = false): JSONObject {
        if (!imageCache.exists()) imageCache.mkdirs()
        val key = digest(path)
        val cached = File(imageCache, "$key.json")
        if (offline||offlinePlayback) return JSONObject(cached.readText())
        try {
            val request = connection(path).apply { if (requireNetwork) { useCaches = false; setRequestProperty("Cache-Control", "no-cache") } }
            val content = try {
                check(request.responseCode == 200) { "HTTP ${request.responseCode}" }
                request.inputStream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            } finally { request.disconnect() }
            val result = JSONObject(content)
            val tmp = File.createTempFile("minivr-json-", ".part", imageCache)
            try {
                tmp.writeText(content)
                if (!tmp.renameTo(cached)) { cached.delete(); tmp.renameTo(cached) }
            } finally { tmp.delete() }
            return result
        } catch (network: IOException) {
            if (!requireNetwork && cached.exists()) return JSONObject(cached.readText())
            throw network
        }
    }

    private fun digest(value: String): String = MessageDigest.getInstance("SHA-256")
        .digest(value.toByteArray()).joinToString("") { "%02x".format(it) }

    fun catalog(requireNetwork: Boolean = false): List<CatalogEntry> {
        val data = json("api/mobile.php?action=catalog", requireNetwork = requireNetwork)
        require(data.optJSONArray("tours") != null && data.optJSONArray("panoramas") != null) { "Некорректный каталог" }
        val entries = mutableListOf<CatalogEntry>()
        for ((field, isTour) in listOf("tours" to true, "panoramas" to false)) {
            val items = data.optJSONArray(field) ?: continue
            for (index in 0 until items.length()) {
                val row = items.getJSONObject(index)
                val thumbnail = if (isTour) row.optString("cover")
                    else row.optString("preview")
                val projection = if (isTour) "TOUR" else row.optString("projection", "360")
                entries.add(CatalogEntry(row.getInt("id"), row.getString("title"), isTour,
                    row.optString("description", ""),
                    thumbnail.takeIf { it.isNotBlank() && it != "null" }, projection,
                    if (isTour && !row.isNull("category_id")) row.optInt("category_id") else null,
                    if (isTour) row.optString("category_title", "").takeIf { it != "null" } ?: "" else ""))
            }
        }
        return entries
    }

    private fun hasImage(path: String): Boolean = runCatching {
        val file = disk.file(url(path) ?: return false)
        if (!file.isFile || file.length() == 0L) return false
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, bounds)
        bounds.outWidth > 0 && bounds.outHeight > 0
    }.getOrDefault(false)

    private fun hasBase(scene: SceneEntry): Boolean {
        if (hasImage(scene.image)) return true
        val path = scene.tilesManifest ?: return false
        return runCatching {
            val manifest = tileManifest(path, true)
            val low = manifest.levels.minByOrNull { it.width } ?: return false
            low.width <= 4096 && low.height <= 4096 &&
                (0 until low.rows).all { y -> (0 until low.columns).all { x ->
                    hasImage(manifest.imagePath(low, x, y))
                } }
        }.getOrDefault(false)
    }

    /** Discover existing cached standalone panoramas without contacting the server. */
    fun cachedPanoramas(): List<CatalogEntry> =
        imageCache.listFiles { f -> f.extension == "json" }.orEmpty().mapNotNull { file ->
            runCatching {
                val row = JSONObject(file.readText()).optJSONObject("panorama") ?: return@runCatching null
                val id = row.getInt("id")
                if (file.name != "${digest("api/mobile.php?action=panorama&id=$id")}.json") return@runCatching null
                val scene = panorama(id, true)
                if (!hasBase(scene)) return@runCatching null
                CatalogEntry(id, scene.title, false, scene.description, scene.preview, scene.projection)
            }.getOrNull()
        }.sortedBy { it.title.lowercase() }

    fun music(savedTour:Int?=null): List<MusicTrack> {
        val tracks = (if(savedTour!=null)offlineTours.snapshot(savedTour)?.optJSONArray("offline_music") else json("api/mobile.php?action=music").optJSONArray("tracks")) ?: return emptyList()
        return (0 until tracks.length()).map { i ->
            val item = tracks.getJSONObject(i)
            MusicTrack(item.getInt("id"), item.getString("title"),
                item.optString("artist", ""), item.getString("file_path"))
        }
    }

    private fun JSONObject.audioUrl(name: String): String? = optString(name).takeIf { it.isNotBlank() && it != "null" }

    private fun scene(row: JSONObject): SceneEntry = SceneEntry(
        row.getInt("id"),
        row.getInt("panorama_id"),
        row.optString("title", "Панорама"),
        row.optString("description", ""),
        row.getString("image"),
        row.optString("projection", "360"),
        row.optString("stereo", "mono"),
        row.optJSONObject("effects") ?: JSONObject(),
        if (row.isNull("duration_seconds")) null else row.optInt("duration_seconds"),
        row.audioUrl("scene_audio"),
        row.optJSONArray("guided_points") ?: JSONArray(),
        if (row.isNull("geo_lat")) null else row.optDouble("geo_lat"),
        if (row.isNull("geo_lng")) null else row.optDouble("geo_lng"),
        row.audioUrl("tiles_manifest"),
        row.audioUrl("preview"),
        parseObjects(row.optJSONArray("objects")),
        row.optDouble("start_yaw").takeIf { it.isFinite() && it in -180.0..180.0 }?.toFloat(),
        row.optDouble("start_pitch").takeIf { it.isFinite() && it in -85.0..85.0 }?.toFloat(),
        row.optDouble("start_fov").takeIf { it.isFinite() && it in 30.0..95.0 }?.toFloat(),
        row.optJSONArray("camera_keyframes") ?: JSONArray()
    )

    fun panorama(id: Int, offline: Boolean = false): SceneEntry {
        val row = json("api/mobile.php?action=panorama&id=$id", offline).getJSONObject("panorama")
        return SceneEntry(
            id, id, row.getString("title"), row.optString("description", ""),
            row.getString("image"), row.optString("projection", "360"),
            row.optString("stereo", "mono"), row.optJSONObject("effects") ?: JSONObject(),
            null, null, JSONArray(), null, null, row.audioUrl("tiles_manifest"),
            row.audioUrl("preview"), parseObjects(row.optJSONArray("objects"))
        )
    }

    private fun parseObjects(array: JSONArray?): List<Panorama3DObject> {
        if (array == null) return emptyList()
        return (0 until array.length()).mapNotNull { i ->
            val row=array.optJSONObject(i) ?: return@mapNotNull null
            val path=row.optString("url").takeIf { it.isNotBlank() && it!="null" } ?: return@mapNotNull null
            Panorama3DObject(row.optInt("id"),row.optString("name","3D object"),
                path,row.optString("format","glb"),row.optJSONObject("settings") ?: JSONObject())
        }
    }

    /** Downloads published model files to app cache; playback only. */
    fun modelFile(path:String): File {
        val resolved=url(path) ?: error("3D model URL is empty")
        return if(offlinePlayback)disk.cached(resolved)?:error("Модель не скачана") else disk.download(resolved)
    }

    fun tileManifest(path: String, offline: Boolean = false): TileManifest {
        val result = json(path, offline)
        require(result.optString("projection") == "360") { "Unsupported tiled projection" }
        val size = result.optInt("tileSize", 512)
        require(size in 128..1024) { "Invalid tile size" }
        val array = result.getJSONArray("levels")
        val levels = (0 until array.length()).map { index ->
            val level = array.getJSONObject(index)
            TileLevel(level.getInt("level"), level.getInt("width"), level.getInt("height"),
                level.getInt("cols"), level.getInt("rows"))
        }
        require(levels.isNotEmpty() && levels.size <= 20 && levels.all {
            it.width > 0 && it.height > 0 && it.columns > 0 && it.rows > 0 &&
                it.width <= 131072 && it.height <= 65536 && it.columns <= 256 && it.rows <= 128
        }) { "Invalid tile manifest" }
        return TileManifest(path, size, levels)
    }

    fun tour(id: Int, saved:Boolean=false): TourEntry {
        val data = if(saved)offlineTours.snapshot(id)?:error("Экскурсия не скачана") else json("api/mobile.php?action=tour&id=$id")
        return parseTour(id,data)
    }
    private fun parseTour(id:Int,data:JSONObject):TourEntry {
        val row = data.getJSONObject("tour")
        val sceneRows = data.getJSONArray("scenes")
        val scenes = (0 until sceneRows.length()).map { scene(sceneRows.getJSONObject(it)) }
        val hotspotRows = data.getJSONArray("hotspots")
        val hotspots = (0 until hotspotRows.length()).map { index ->
            val item = hotspotRows.getJSONObject(index)
            HotspotEntry(
                item.getInt("scene_id"), item.optString("type", "info"),
                item.optString("label"), item.optDouble("yaw", 0.0).toFloat(),
                item.optDouble("pitch", 0.0).toFloat(), item.audioUrl("content"),
                if (item.isNull("target_scene_id")) null else item.optInt("target_scene_id"),
                item.optString("image_stereo", "mono")
            )
        }
        return TourEntry(
            id, row.optString("title", "Экскурсия"),
            if (row.isNull("start_scene_id")) null else row.optInt("start_scene_id"),
            scenes, hotspots
        )
    }

    fun saveOffline(id:Int,cancelled:()->Boolean,progress:(Int,Int)->Unit){
        val data=json("api/mobile.php?action=tour&id=$id",requireNetwork=true)
        val t=parseTour(id,data)
        val paths=mutableListOf<String>()
        val musicData=json("api/mobile.php?action=music",requireNetwork=true).optJSONArray("tracks")?:JSONArray()
        data.put("offline_music",musicData)
        val tracks=(0 until musicData.length()).map{val m=musicData.getJSONObject(it);MusicTrack(m.getInt("id"),m.optString("title"),m.optString("artist"),m.getString("file_path"))}
        for(scene in t.scenes){
            // Original image guarantees a usable base without requiring high-resolution tile streaming.
            paths.add(scene.image)
            paths.addAll(sceneResources(scene))
            scene.tilesManifest?.let{manifest->
                val m=runCatching{tileManifest(manifest)}.getOrNull()
                if(m!=null)paths.add(manifest)
            }
            val track=scene.effects.optInt("musicTrackId")
            tracks.firstOrNull{it.id==track}?.let{paths.add(it.path)}
            for(i in 0 until scene.guidedPoints.length()){
                val p=scene.guidedPoints.optJSONObject(i)?:continue
                for(k in listOf("audio","audio_path","audio_url"))p.audioUrl(k)?.let{paths.add(it)}
            }
        }
        t.hotspots.filter{it.type=="image"}.mapNotNull{it.content}.forEach{paths.add(it)}
        offlineTours.save(id,data,paths.mapNotNull{url(it)},cancelled,progress)
    }
    fun sceneResources(scene:SceneEntry):List<String>{
        val paths=mutableListOf<String>()
        val manifest=scene.tilesManifest
        if(manifest!=null&&scene.projection=="360"&&scene.stereo=="mono"){
            val low=runCatching{tileManifest(manifest)}.getOrNull()
            val level=low?.levels?.minByOrNull{it.width}
            if(low!=null&&level!=null&&level.width<=4096&&level.height<=4096){
                for(y in 0 until level.rows)for(x in 0 until level.columns)paths.add(low.imagePath(level,x,y))
            }else paths.add(scene.image)
        }else paths.add(scene.image)
        scene.audio?.let{paths.add(it)}
        for(key in listOf("parallaxDepth","waterMask","foliageMask","manualWaterMask","manualFoliageMask","environmentMask")){
            scene.effects.optString(key).takeIf{it.startsWith("/")||it.startsWith("https://")||it.startsWith("http://")}?.let{paths.add(it)}
        }
        scene.objects.forEach{paths.add(it.url)}
        return paths.distinct()
    }

    /**
     * Images are cached on disk, and decoded to <= 4096 pixels per axis.
     * This keeps 8K panoramas from exhausting the GPU or Java heap.
     */
    fun bitmap(path: String, maxDimension: Int = 4096): Bitmap {
        require(maxDimension in 256..4096)
        val mediaUrl = url(path) ?: error("Image URL is empty")
        val cached=if(offlinePlayback)disk.cached(mediaUrl)?:error("Ресурс не скачан") else disk.download(mediaUrl)
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(cached.path, bounds)
        require(bounds.outWidth > 0 && bounds.outHeight > 0) { "Unsupported image format" }
        var sample = 1
        while (bounds.outWidth / sample > maxDimension || bounds.outHeight / sample > maxDimension) sample *= 2
        val options = BitmapFactory.Options().apply {
            inSampleSize = sample
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        return BitmapFactory.decodeFile(cached.path, options) ?: error("Image decode failed")
    }
}
