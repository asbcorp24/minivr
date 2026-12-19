package ru.specdpo.minivr

import android.graphics.Bitmap
import android.opengl.GLES20
import android.opengl.GLSurfaceView
import android.opengl.GLUtils
import android.os.SystemClock
import android.util.Log
import java.nio.ByteBuffer
import java.nio.ByteOrder
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.tan

/** MiniVR angles: yaw 0 looks along +X, yaw 90 along +Z. */
data class PanoramaFormat(
    val projection: String = "360",
    val stereo: String = "mono",
    val mirror: Boolean = false,
    val imageAspect: Float = 2f
)

/** Pure OpenGL ES GPU renderer: no WebView or JavaScript. */
class PanoramaRenderer : GLSurfaceView.Renderer {
    @Volatile var gyroTracking = false
    @Volatile var yaw = 0f
    @Volatile var pitch = 0f
    @Volatile var fieldOfView = 75f
    @Volatile var cardboard = false
    @Volatile var cardboardProfile = CardboardProfile()
    @Volatile var screenWidthMm=0f
    @Volatile var screenHeightMm=0f
    private val optics=CardboardOptics()
    private val waitingClock=NativeWaitingClock()
    internal val education=NativeEducationRenderer()
    @Volatile var classroomWaiting=false
    @Volatile var depthEnabled = true
    @Volatile var rayDepthEnabled=true
    @Volatile var cardboardRaySteps=12
    @Volatile var cardboardStereoStrength=1f
    @Volatile var cardboardRaySupported=false
        private set
    @Volatile var cardboardHasDepth=false
        private set
    @Volatile var effectsEnabled = true
    @Volatile var quality = 2 // 0 economy, 1 balanced, 2 original quality
    @Volatile var advancedSupported = true
        private set
    @Volatile var environmentSupported = false
        private set
    @Volatile var particleSpritesSupported = false
        private set
    @Volatile var automaticRotation = false
    @Volatile var motionX = 0f
    @Volatile var motionY = 0f
    @Volatile var viewportWidth = 1080
        private set
    @Volatile var viewportHeight = 1920
        private set
    @Volatile var sceneEffects = NativeSceneEffects()
        private set
    @Volatile var format = PanoramaFormat()
        private set

    private data class NewImage(val bitmap: Bitmap, val format: PanoramaFormat, val effects: NativeSceneEffects)
    private var nextImage: NewImage? = null
    // Keep the uploaded base image until the next scene so EGL recovery needs no network.
    private var retainedImage: NewImage? = null
    @Volatile var contextRevision=0
        private set
    @Volatile var onContextRestored: (() -> Unit)? = null
    private data class DepthData(val map:Bitmap,val atlas:Bitmap,val centers:FloatArray,val count:Int){fun recycle(){map.recycle();atlas.recycle()}}
    private var nextDepth: DepthData? = null
    private var shellCenters=FloatArray(12)
    private var shellCount=0
    private var nextWater: Bitmap? = null
    private var nextFoliage: Bitmap? = null
    private var nextAtlas: Pair<Bitmap, TileAtlasInfo>? = null
    private var nextEnvironment: NativeEffectMasks? = null
    private var program = 0
    private var environmentProgram = 0
    private val particles = NativeParticleLayer()
    private val emitters = NativeEmitterLayer()
    val native3DObjects = Native3DObjectRenderer()
    val classroomInk = NativeClassroomInk()
    private val environmentTextures = IntArray(4)
    private var hasEnvironment = false
    private val environmentLocations = mutableMapOf<String, Int>()
    private var texture = 0
    private var depthTexture = 0
    private var shellTexture = 0
    private var waterTexture = 0
    private var foliageTexture = 0
    private var atlasTexture = 0
    private var hasTexture = false
    private var hasDepth = false
    private var hasWater = false
    private var hasFoliage = false
    private var hasAtlas = false
    private var depthTexelX = 1f / 256f
    private var depthTexelY = 1f / 128f
    private var sourceImageWidth = 1
    private var atlasInfo = TileAtlasInfo(0f, 0f, 1f, 1f)
    private val uniformCache = mutableMapOf<String, Int>()
    private var width = 1
    private var height = 1
    private val quad = ByteBuffer.allocateDirect(12 * 4)
        .order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
            put(floatArrayOf(-1f, -1f, 1f, -1f, -1f, 1f, 1f, -1f, 1f, 1f, -1f, 1f))
            position(0)
        }

    @Synchronized fun offerImage(bitmap: Bitmap, spec: PanoramaFormat, effects: NativeSceneEffects = NativeSceneEffects()) {
        nextImage?.bitmap?.recycle()
        nextDepth?.recycle(); nextDepth = null
        nextWater?.recycle(); nextWater = null
        nextFoliage?.recycle(); nextFoliage = null
        nextAtlas?.first?.recycle(); nextAtlas = null
        nextEnvironment?.recycle(); nextEnvironment = null
        nextImage = NewImage(bitmap, spec, effects)
    }
    @Synchronized fun discardPendingImage() {
        nextImage?.bitmap?.recycle()
        nextImage = null
    }
    @Synchronized private fun takeImage(): NewImage? = nextImage.also { nextImage = null }
    @Synchronized fun offerDepth(bitmap: Bitmap,atlas:Bitmap,centers:FloatArray,count:Int) { nextDepth?.recycle(); nextDepth = DepthData(bitmap,atlas,centers,count) }
    @Synchronized fun offerWaterMask(bitmap: Bitmap) { nextWater?.recycle(); nextWater = bitmap }
    @Synchronized fun offerFoliageMask(bitmap: Bitmap) { nextFoliage?.recycle(); nextFoliage = bitmap }
    @Synchronized fun offerTileAtlas(bitmap: Bitmap, info: TileAtlasInfo) {
        nextAtlas?.first?.recycle()
        nextAtlas = bitmap to info
    }
    @Synchronized fun offerEnvironmentMasks(masks: NativeEffectMasks) {
        nextEnvironment?.recycle()
        nextEnvironment = masks
    }
    @Synchronized private fun takeDepth(): DepthData? = nextDepth.also { nextDepth = null }
    @Synchronized private fun takeWater(): Bitmap? = nextWater.also { nextWater = null }
    @Synchronized private fun takeFoliage(): Bitmap? = nextFoliage.also { nextFoliage = null }
    @Synchronized private fun takeAtlas(): Pair<Bitmap, TileAtlasInfo>? = nextAtlas.also { nextAtlas = null }
    @Synchronized private fun takeEnvironment(): NativeEffectMasks? = nextEnvironment.also { nextEnvironment = null }

    private val vertexShader = """
        attribute vec2 position;
        varying vec2 screenPoint;
        void main() {
            screenPoint = position;
            gl_Position = vec4(position, 0.0, 1.0);
        }
    """.trimIndent()

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        val restoring=contextRevision>0
        contextRevision++
        optics.resetContext()
        waitingClock.resetContext();education.resetContext()
        native3DObjects.onSurfaceCreated()
        classroomInk.initialize()
        GLES20.glClearColor(0f, 0f, 0f, 1f)
        GLES20.glDisable(GLES20.GL_DEPTH_TEST)
        fun compile(type: Int, source: String): Int {
            val shader = GLES20.glCreateShader(type)
            GLES20.glShaderSource(shader, source)
            GLES20.glCompileShader(shader)
            val result = IntArray(1)
            GLES20.glGetShaderiv(shader, GLES20.GL_COMPILE_STATUS, result, 0)
            check(result[0] != 0) { GLES20.glGetShaderInfoLog(shader) }
            return shader
        }
        val vertex = compile(GLES20.GL_VERTEX_SHADER, vertexShader)
        fun link(source:String):Int {
            val fragment=compile(GLES20.GL_FRAGMENT_SHADER,source)
            val p=GLES20.glCreateProgram()
            GLES20.glAttachShader(p,vertex);GLES20.glAttachShader(p,fragment);GLES20.glLinkProgram(p)
            GLES20.glDeleteShader(fragment)
            val ok=IntArray(1);GLES20.glGetProgramiv(p,GLES20.GL_LINK_STATUS,ok,0)
            if(ok[0]==0){val log=GLES20.glGetProgramInfoLog(p);GLES20.glDeleteProgram(p);error(log)}
            return p
        }
        cardboardRaySupported=true
        advancedSupported=true
        program=runCatching{link(NativePanoramaShader.rayMarchFragment)}.getOrElse{
            Log.w("MiniVR","Cardboard ray marching unavailable",it)
            cardboardRaySupported=false
            runCatching{link(NativePanoramaShader.fragment)}.getOrElse{
                advancedSupported=false
                link(NativePanoramaShader.fallback)
            }
        }
        GLES20.glDeleteShader(vertex)
        environmentProgram = runCatching {
            val ev = compile(GLES20.GL_VERTEX_SHADER, vertexShader)
            val ef = compile(GLES20.GL_FRAGMENT_SHADER, NativeEnvironmentShader.fragment)
            val extra = GLES20.glCreateProgram()
            GLES20.glAttachShader(extra, ev)
            GLES20.glAttachShader(extra, ef)
            GLES20.glLinkProgram(extra)
            val linked = IntArray(1)
            GLES20.glGetProgramiv(extra, GLES20.GL_LINK_STATUS, linked, 0)
            check(linked[0] != 0) { GLES20.glGetProgramInfoLog(extra) }
            GLES20.glDeleteShader(ev)
            GLES20.glDeleteShader(ef)
            extra
        }.getOrElse { Log.w("MiniVR", "Environment GLES2 shader not supported", it); 0 }
        environmentSupported = environmentProgram != 0
        environmentLocations.clear()
        particles.initialize()
        emitters.initialize()
        particleSpritesSupported = particles.supported
        uniformCache.clear()
        val textures = IntArray(6)
        GLES20.glGenTextures(6, textures, 0)
        texture = textures[0]
        depthTexture = textures[1]
        atlasTexture = textures[2]
        waterTexture = textures[3]
        foliageTexture = textures[4]
        shellTexture = textures[5]
        for (id in textures) {
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, id)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
        }
        GLES20.glGenTextures(4, environmentTextures, 0)
        for (id in environmentTextures) {
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, id)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
        }
        hasTexture = false
        hasDepth = false
        hasAtlas = false
        hasWater = false
        hasFoliage = false
        hasEnvironment = false
        if(restoring)onContextRestored?.invoke()
    }

    override fun onSurfaceChanged(gl: GL10?, w: Int, h: Int) {
        width = w.coerceAtLeast(1)
        height = h.coerceAtLeast(1)
        viewportWidth = width
        viewportHeight = height
    }

    override fun onDrawFrame(gl: GL10?) {
        val incoming=takeImage()
        val restore=if(!hasTexture&&incoming==null)retainedImage else null
        (incoming?:restore)?.let { image ->
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            sourceImageWidth = image.bitmap.width.coerceAtLeast(1)
            GLUtils.texImage2D(GLES20.GL_TEXTURE_2D, 0, image.bitmap, 0)
            if(incoming!=null){
                retainedImage?.bitmap?.recycle()
                retainedImage=incoming
            }
            format = image.format
            sceneEffects = image.effects
            hasDepth = false
            hasWater = false
            hasFoliage = false
            hasAtlas = false
            hasEnvironment = false
            particles.reset()
            emitters.reset()
            hasTexture = true
        }
        fun upload(bitmap: Bitmap?, id: Int, unit: Int): Boolean {
            if (bitmap == null) return false
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0 + unit)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, id)
            GLUtils.texImage2D(GLES20.GL_TEXTURE_2D, 0, bitmap, 0)
            bitmap.recycle()
            return true
        }
        takeDepth()?.let { depth ->
            depthTexelX = 1f / depth.map.width.coerceAtLeast(1)
            depthTexelY = 1f / depth.map.height.coerceAtLeast(1)
            shellCenters=depth.centers; shellCount=depth.count
            upload(depth.atlas,shellTexture,5)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D,GLES20.GL_TEXTURE_MIN_FILTER,GLES20.GL_NEAREST)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D,GLES20.GL_TEXTURE_MAG_FILTER,GLES20.GL_NEAREST)
            if (upload(depth.map, depthTexture, 1)) hasDepth = true
        }
        if (upload(takeWater(), waterTexture, 3)) hasWater = true
        if (upload(takeFoliage(), foliageTexture, 4)) hasFoliage = true
        takeAtlas()?.let {
            if (upload(it.first, atlasTexture, 2)) { atlasInfo = it.second; hasAtlas = true }
        }
        takeEnvironment()?.let { masks ->
            val loadedA = upload(masks.regions, environmentTextures[0], 0)
            val loadedB = upload(masks.atmosphere, environmentTextures[1], 1)
            val loadedC = upload(masks.sources, environmentTextures[2], 2)
            val loadedD = upload(masks.flow, environmentTextures[3], 3)
            hasEnvironment = loadedA && loadedB && loadedC && loadedD
        }
        cardboardHasDepth=hasDepth&&format.projection=="360"&&format.stereo=="mono"
        val qualityLevel=quality
        val renderEffects=effectsEnabled&&qualityLevel>0
        val stereoFrame=cardboard
        val useRay=stereoFrame&&rayDepthEnabled&&cardboardRaySupported&&cardboardHasDepth
        val profile=cardboardProfile
        val optical=stereoFrame&&(profile.physical||profile.k1!=0f||profile.k2!=0f||profile.scale!=1f||profile.shiftX!=0f||profile.shiftY!=0f)&&(hasTexture||classroomWaiting)&&optics.begin(width,height)
        val renderFov=if(stereoFrame&&profile.name!="Без коррекции")profile.fov else fieldOfView
        GLES20.glViewport(0, 0, width, height)
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT or GLES20.GL_DEPTH_BUFFER_BIT)
        // The native education screen is drawn into the stereo framebuffer before
        // Cardboard optical correction, both for standalone and teacher-led tests.
        val educationPage=education.page
        if(stereoFrame&&educationPage!=null&&!educationPage.overlay){
            education.draw(width,height,yaw,pitch)
            if(optical)optics.end(profile,screenWidthMm,screenHeightMm)
            return
        }
        if(stereoFrame&&classroomWaiting){
            waitingClock.draw(width,height)
            if(optical)optics.end(profile,screenWidthMm,screenHeightMm)
            return
        }
        if (!hasTexture) return
        GLES20.glUseProgram(program)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        fun location(name: String) = uniformCache.getOrPut(name) { GLES20.glGetUniformLocation(program, name) }
        val position = GLES20.glGetAttribLocation(program, "position")
        quad.position(0)
        GLES20.glVertexAttribPointer(position, 2, GLES20.GL_FLOAT, false, 0, quad)
        GLES20.glEnableVertexAttribArray(position)
        GLES20.glUniform1i(location("panorama"), 0)
        GLES20.glUniform1i(location("depthMap"), 1)
        GLES20.glUniform1i(location("highAtlas"), 2)
        GLES20.glUniform1i(location("waterMask"), 3)
        GLES20.glUniform1i(location("foliageMask"), 4)
        GLES20.glUniform1i(location("shellMap"),5)
        GLES20.glUniform1fv(location("shellCenters[0]"),12,shellCenters,0)
        GLES20.glUniform1i(location("shellCount"),shellCount)
        GLES20.glUniform1i(location("depthFill"),if(sceneEffects.depthFill&&qualityLevel>0)1 else 0)
        GLES20.glUniform1i(location("hasDepth"), if (hasDepth && depthEnabled && sceneEffects.depthStrength > 0f && format.stereo=="mono") 1 else 0)
        GLES20.glUniform1i(location("hasAtlas"), if (hasAtlas && qualityLevel==2) 1 else 0)
        GLES20.glUniform1i(location("hasWaterMask"), if (hasWater) 1 else 0)
        GLES20.glUniform1i(location("hasFoliageMask"), if (hasFoliage) 1 else 0)
        GLES20.glUniform4f(location("atlasCoords"), atlasInfo.originU, atlasInfo.originV,
            atlasInfo.scaleU, atlasInfo.scaleV)
        val fx = sceneEffects
        fun red(c:Int)=((c shr 16) and 255)/255f
        fun green(c:Int)=((c shr 8) and 255)/255f
        fun blue(c:Int)=(c and 255)/255f
        GLES20.glUniform4f(location("chromaKey"),red(fx.chromaColor),green(fx.chromaColor),blue(fx.chromaColor),if(stereoFrame&&fx.chromaEnabled)1f else 0f)
        GLES20.glUniform4f(location("chromaParams"),fx.chromaTolerance,fx.chromaSoftness,fx.chromaBackground.toFloat(),0f)
        GLES20.glUniform3f(location("chromaBackdrop"),red(fx.chromaBackgroundColor),green(fx.chromaBackgroundColor),blue(fx.chromaBackgroundColor))
        GLES20.glUniform1f(location("seamBlur"), fx.seamBlur)
        GLES20.glUniform1f(location("seamTexel"), 0.5f / sourceImageWidth)
        val clock = (SystemClock.uptimeMillis() % 3_600_000L) / 1000f
        GLES20.glUniform1f(location("clockTime"), clock)
        val autoX = if (!stereoFrame && fx.depthAuto > 0f) kotlin.math.sin(clock * fx.depthAutoSpeed) * fx.depthAuto * .25f else 0f
        val autoY = if (!stereoFrame && fx.depthAuto > 0f) kotlin.math.sin(clock * fx.depthAutoSpeed * .6f) * fx.depthAuto * .12f else 0f
        GLES20.glUniform2f(location("parallaxOffset"), ((if (stereoFrame) 0f else motionX) * fx.depthMotionGain + autoX * fx.depthRotationGain) * fx.depthStrength * 2.5f,
            ((if (stereoFrame) 0f else motionY) * fx.depthMotionGain + autoY * fx.depthRotationGain) * fx.depthStrength * 2.5f)
        GLES20.glUniform3f(location("depthParams"), fx.depthNonlinear, depthTexelX, depthTexelY)
        GLES20.glUniform4f(location("waterParams"), if (renderEffects) fx.waterStrength else 0f, fx.waterSpeed, 0f,
            Math.toRadians(fx.waterRadius.toDouble()).toFloat())
        GLES20.glUniform2f(location("waterCenter"), Math.toRadians(fx.waterYaw.toDouble()).toFloat(),
            Math.toRadians(fx.waterPitch.toDouble()).toFloat())
        GLES20.glUniform2f(location("foliageParams"), if (renderEffects) fx.foliageStrength else 0f, fx.foliageSpeed)
        GLES20.glUniform1i(location("particleKind"),
            if (renderEffects && !particles.supported) fx.particles else 0)
        GLES20.glUniform4f(location("particleParams"), fx.particleDensity, fx.particleSpeed,
            fx.wind, 0f)
        GLES20.glUniform4f(location("atmosphereParams"), if (renderEffects) fx.fog else 0f,
            if (renderEffects) fx.storm else 0f, fx.fogHeight, 0f)
        GLES20.glUniform3f(location("sunParams"), if (renderEffects) fx.sun else 0f,
            Math.toRadians(fx.sunYaw.toDouble()).toFloat(),
            Math.toRadians(fx.sunPitch.toDouble()).toFloat())
        GLES20.glUniform3f(location("moonParams"), if (renderEffects) fx.moon else 0f,
            Math.toRadians(fx.moonYaw.toDouble()).toFloat(),
            Math.toRadians(fx.moonPitch.toDouble()).toFloat())
        val richSky = hasEnvironment && environmentProgram != 0
        GLES20.glUniform2f(location("skyParams"), if (renderEffects && !richSky) fx.clouds else 0f,
            if (renderEffects && !richSky) fx.stars else 0f)
        for (unit in 1..5) {
            val id = when (unit) {
                1 -> depthTexture; 2 -> atlasTexture; 3 -> waterTexture; 4 -> foliageTexture; else -> shellTexture
            }
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0 + unit)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, id)
        }
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glUniform1f(location("yaw"), Math.toRadians(yaw.toDouble()).toFloat())
        GLES20.glUniform1f(location("pitch"), Math.toRadians(pitch.toDouble()).toFloat())
        GLES20.glUniform1f(location("tangent"), tan(Math.toRadians((renderFov / 2f).toDouble())).toFloat())
        GLES20.glUniform1i(location("projection"), when (format.projection.lowercase()) { "180" -> 1; "flat" -> 2; else -> 0 })
        GLES20.glUniform1i(location("sourceStereo"), when (format.stereo.lowercase()) { "sbs" -> 1; "tb", "top-bottom" -> 2; else -> 0 })
        GLES20.glUniform1f(location("imageAspect"), format.imageAspect)
        GLES20.glUniform1i(location("mirrorImage"), if (format.mirror) 1 else 0)
        GLES20.glUniform1i(location("stereoDepthMode"),if(useRay)2 else 1)
        GLES20.glUniform1i(location("raySteps"),cardboardRaySteps.coerceIn(8,if(qualityLevel==0)8 else if(qualityLevel==1)12 else 32))
        GLES20.glUniform1f(location("stereoStrength"),(cardboardStereoStrength*fx.depthStrength).coerceIn(0f,1.5f))
        val eyes = if (stereoFrame) 2 else 1
        for (eye in 0 until eyes) {
            val left = eye * width / eyes
            val right = (eye + 1) * width / eyes
            val viewWidth = right - left
            GLES20.glViewport(left, 0, viewWidth, height)
            GLES20.glUniform1f(location("aspect"), viewWidth.toFloat() / height)
            GLES20.glUniform1i(location("eye"), eye)
            GLES20.glUniform1f(location("eyeOffset"),if(useRay&&stereoFrame)(if(eye==0)-0.032f else 0.032f) else 0f)
            GLES20.glDrawArrays(GLES20.GL_TRIANGLES, 0, 6)
        }
        if (renderEffects && hasEnvironment && environmentProgram != 0 &&
            format.projection == "360" && format.stereo == "mono") {
            GLES20.glUseProgram(environmentProgram)
            fun env(name: String) = environmentLocations.getOrPut(name) {
                GLES20.glGetUniformLocation(environmentProgram, name)
            }
            val p = GLES20.glGetAttribLocation(environmentProgram, "position")
            quad.position(0)
            GLES20.glVertexAttribPointer(p, 2, GLES20.GL_FLOAT, false, 0, quad)
            GLES20.glEnableVertexAttribArray(p)
            for (unit in 0..3) {
                GLES20.glActiveTexture(GLES20.GL_TEXTURE0 + unit)
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, environmentTextures[unit])
            }
            GLES20.glUniform1i(env("regionMap"), 0)
            GLES20.glUniform1i(env("atmosphereMap"), 1)
            GLES20.glUniform1i(env("sourceMap"), 2)
            GLES20.glUniform1i(env("flowMap"), 3)
            GLES20.glUniform4f(env("surfaceFx"), fx.waterShimmer, fx.riverIntensity,
                fx.waterfallIntensity, fx.floatingDensity)
            GLES20.glUniform4f(env("surfaceSpeed"), fx.riverSpeed, fx.waterfallSpeed, 1f, fx.particleSpeed)
            GLES20.glUniform4f(env("environmentFx"), fx.clouds, fx.stars, fx.beamIntensity, fx.lampIntensity)
            GLES20.glUniform4f(env("sourceFx"), fx.bubblesIntensity, fx.steamIntensity,
                fx.floatingDensity, fx.storm)
            GLES20.glUniform1f(env("clockTime"), clock)
            GLES20.glUniform1f(env("yaw"), Math.toRadians(yaw.toDouble()).toFloat())
            GLES20.glUniform1f(env("pitch"), Math.toRadians(pitch.toDouble()).toFloat())
            GLES20.glUniform1f(env("tangent"), tan(Math.toRadians((renderFov / 2f).toDouble())).toFloat())
            val sunYaw = Math.toRadians(fx.sunYaw.toDouble()).toFloat()
            val sunPitch = Math.toRadians(fx.sunPitch.toDouble()).toFloat()
            GLES20.glUniform3f(env("sunDirection"),
                kotlin.math.cos(sunYaw) * kotlin.math.cos(sunPitch),
                kotlin.math.sin(sunPitch), -kotlin.math.sin(sunYaw) * kotlin.math.cos(sunPitch))
            GLES20.glUniform1f(env("lampCount"), fx.lampPositions.size / 2f)
            if (fx.lampPositions.isNotEmpty())
                GLES20.glUniform2fv(env("lampAngles"), fx.lampPositions.size / 2, fx.lampPositions, 0)
            GLES20.glEnable(GLES20.GL_BLEND)
            GLES20.glBlendFunc(GLES20.GL_ONE, GLES20.GL_ONE)
            for (eye in 0 until eyes) {
                val left = eye * width / eyes
                val viewWidth = (eye + 1) * width / eyes - left
                GLES20.glViewport(left, 0, viewWidth, height)
                GLES20.glUniform1f(env("aspect"), viewWidth.toFloat() / height)
                GLES20.glDrawArrays(GLES20.GL_TRIANGLES, 0, 6)
            }
            GLES20.glDisable(GLES20.GL_BLEND)
        }
        if (renderEffects) {
            particles.draw(if(fx.unifiedParticles && emitters.supported) fx.copy(particles=0,particleDensity=0f) else fx, clock, width, height, yaw, pitch, renderFov, eyes)
            emitters.draw(fx.emitters, clock, width, height, yaw, pitch, renderFov, eyes)
        }
        native3DObjects.draw(width, height, yaw, pitch, stereoFrame)
        classroomInk.draw(width,height,yaw,pitch,renderFov,eyes)
        if(stereoFrame&&education.page?.overlay==true)education.draw(width,height,yaw,pitch)
        if(optical)optics.end(profile,screenWidthMm,screenHeightMm)
        // Spring-like translation only while the user is turning or tilting.
        motionX *= .97f
        motionY *= .97f
    }
}
