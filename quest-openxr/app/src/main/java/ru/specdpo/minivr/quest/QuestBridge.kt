package ru.specdpo.minivr.quest

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

/**
 * Small HTTPS bridge used by the native OpenXR renderer.
 * It deliberately reads only published entries returned by the existing MiniVR mobile API.
 */
object QuestBridge {
    private const val BASE = "https://vr.specdpo.ru/"

    private fun get(url: URL): ByteArray {
        require(url.protocol == "https") { "MiniVR media must use HTTPS" }
        val connection = (url.openConnection() as HttpURLConnection).apply {
            connectTimeout = 12000
            readTimeout = 45000
            instanceFollowRedirects = true
            setRequestProperty("User-Agent", "MiniVR-Quest/0.1")
        }
        try {
            check(connection.responseCode == 200) { "MiniVR HTTP ${connection.responseCode}" }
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

    @JvmStatic
    fun loadFirstPanorama(context: Context): Bitmap? {
        val catalogBytes = get(URL(BASE + "api/mobile.php?action=catalog"))
        val catalog = JSONObject(catalogBytes.toString(Charsets.UTF_8))
        val panoramas = catalog.optJSONArray("panoramas") ?: return null
        if (panoramas.length() == 0) return null
        val selected = (0 until panoramas.length()).asSequence()
            .map { panoramas.getJSONObject(it) }
            .firstOrNull {
                it.optString("projection", "360") == "360" &&
                    it.optString("stereo", "mono") == "mono"
            } ?: return null
        val id = selected.getInt("id")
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
        val options = BitmapFactory.Options().apply { inSampleSize = sample; inPreferredConfig = Bitmap.Config.ARGB_8888 }
        return BitmapFactory.decodeFile(cached.absolutePath, options)
    }
}
