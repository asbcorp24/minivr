package ru.specdpo.minivr

import android.app.Activity
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ActivityInfo
import android.graphics.Bitmap
import android.graphics.Color
import android.graphics.Typeface
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import org.json.JSONObject
import java.io.File
import java.util.concurrent.atomic.AtomicInteger
import kotlin.concurrent.thread

/** Native Android UI and GPU panorama player. Never creates a WebView. */
class MainActivity : Activity(), SensorEventListener {
    private lateinit var surface: GLSurfaceView
    private lateinit var overlay: HotspotOverlay
    private lateinit var sensors: SensorManager
    private lateinit var topBar: LinearLayout
    private lateinit var bottomBar: LinearLayout
    private lateinit var title: TextView
    private lateinit var notice: TextView
    private lateinit var previousButton: Button
    private lateinit var nextButton: Button
    private lateinit var scenesButton: Button
    private lateinit var vrPreviousButton: Button
    private lateinit var vrNextButton: Button
    private lateinit var musicButton: Button
    private lateinit var exitVr: Button
    private lateinit var batteryWarning: TextView
    private var batteryPercent:Int?=null
    private var batteryReceiverRegistered=false
    private val batteryReceiver=object:BroadcastReceiver(){
        override fun onReceive(context:Context?,intent:Intent?){
            if(intent?.action!=Intent.ACTION_BATTERY_CHANGED)return
            val level=intent.getIntExtra(android.os.BatteryManager.EXTRA_LEVEL,-1)
            val scale=intent.getIntExtra(android.os.BatteryManager.EXTRA_SCALE,-1)
            updateBatteryWarning(if(level>=0&&scale>0)(level*100/scale).coerceIn(0,100) else null)
        }
    }
    private lateinit var vrOpticsButton: Button
    private val qualityPrefs by lazy { getSharedPreferences("graphics_quality",MODE_PRIVATE) }
    private val stereoPrefs by lazy{getSharedPreferences("cardboard_depth",MODE_PRIVATE)}
    private val studentModePrefs by lazy{getSharedPreferences("student_mode",MODE_PRIVATE)}
    private val studentMode:Boolean get()=studentModePrefs.getBoolean("enabled",false)
    private lateinit var interfaceToggle: Button
    private var interfaceHidden=false
    private val thumbnails by lazy { NativeThumbnailLoader(this, api) }
    private val menus by lazy { NativeMenuDialogs(this, thumbnails) }
    private val renderer = PanoramaRenderer()
    private val headsetProfiles by lazy { CardboardProfiles(this) }
    private val ui = Handler(Looper.getMainLooper())
    private val cachePrefs by lazy{getSharedPreferences("media_cache",MODE_PRIVATE)}
    private val serverBase by lazy { LocalServer.base(this) }
    private val api by lazy { MiniVrApi(serverBase, File(if(serverBase==BuildConfig.API_BASE)filesDir else File(filesDir,"servers/"+LocalServer.scope(serverBase)), "minivr-media")) { cachePrefs.getLong("limit",NativeMediaCache.DEFAULT_LIMIT) } }
    private val prefetchWorker=java.util.concurrent.Executors.newSingleThreadExecutor()
    private val prefetchEpoch=AtomicInteger()
    private var prefetchKey=""
    private var preparedTour:TourEntry?=null
    private fun prepareTour(id:Int,key:String,sceneId:Int=0){
        if(prefetchKey==key)return
        prefetchKey=key
        val token=prefetchEpoch.incrementAndGet()
        prefetchWorker.execute{
            val cancelled={token!=prefetchEpoch.get()||Thread.currentThread().isInterrupted}
            try{
                if(cancelled())return@execute
                val loaded=api.tour(id)
                if(cancelled())return@execute
                val at=loaded.scenes.indexOfFirst{it.id==sceneId}.coerceAtLeast(0)
                val order=loaded.scenes.drop(at)+loaded.scenes.take(at)
                val resources=order.map{api.sceneResources(it)}
                if(cancelled())return@execute
                api.pinMedia(resources.flatten())
                runOnUiThread{if(!cancelled())preparedTour=loaded}
                for((i,paths) in resources.withIndex()){
                    if(cancelled())return@execute
                    for(path in paths){if(cancelled())return@execute;api.prefetch(path,cancelled)}
                    runOnUiThread{if(!cancelled()&&groupId!=0&&lessonState?.optString("status")=="ready")classroomLabel.text="Подготовка экскурсии: ${i+1}/${resources.size}"}
                }
            }catch(e:Exception){if(!cancelled())runOnUiThread{if(prefetchKey==key)prefetchKey=""}}
        }
    }
    private var offlineDownload=false
    private fun showOfflineTours(){
        if(groupId!=0){notifyUser("Сначала завершите групповое занятие");return}
        val entries=api.offlineTours.entries()
        val labels=entries.map{(if(it.categoryTitle.isBlank())"" else it.categoryTitle+" · ")+it.title+" · "+it.scenes+" сцен · %.1f МБ".format(it.bytes/1048576.0)+if(it.complete)"" else " · неполная"}
        android.app.AlertDialog.Builder(this).setTitle("Скачанные экскурсии")
            .setItems(labels.toTypedArray()){_,i->
                val item=entries[i]
                android.app.AlertDialog.Builder(this).setTitle(item.title)
                    .setItems(arrayOf("Открыть офлайн","Обновить / скачать заново","Удалить")){_,action->
                        when(action){
                            0->if(item.complete){leaveClassroom();classroomCover.visibility=View.GONE;openTour(item.id,true)}else notifyUser("Скачайте недостающие материалы")
                            1->downloadOffline(item.id)
                            2->if(tour?.id==item.id)notifyUser("Сначала закройте экскурсию") else {api.offlineTours.remove(item.id);showOfflineTours()}
                        }
                    }.setNegativeButton("Назад"){_,_->showOfflineTours()}.show()
            }.setPositiveButton("Скачать из каталога"){_,_->chooseOfflineDownload()}
            .setNegativeButton("Закрыть",null).show()
    }
    private fun chooseOfflineDownload(){
        if(offlineDownload)return
        thread{
            val result=runCatching{api.catalog(requireNetwork=true).filter{it.isTour}}
            runOnUiThread{
                if(isDestroyed||isFinishing)return@runOnUiThread
                result.onSuccess{rows->android.app.AlertDialog.Builder(this).setTitle("Скачать экскурсию").setItems(rows.map{(if(it.categoryTitle.isBlank())"" else it.categoryTitle+" · ")+it.title}.toTypedArray()){_,i->downloadOffline(rows[i].id)}.setNegativeButton("Отмена",null).show()}
                    .onFailure{notifyUser("Нет связи: "+it.message)}
            }
        }
    }
    private fun downloadOffline(id:Int){
        if(offlineDownload||groupId!=0||api.offlinePlayback){notifyUser("Закройте офлайн-просмотр перед загрузкой");return}
        offlineDownload=true
        val cancel=java.util.concurrent.atomic.AtomicBoolean(false)
        val d=android.app.ProgressDialog(this).apply{setTitle("Скачивание экскурсии");setMessage("Подготовка…");setProgressStyle(android.app.ProgressDialog.STYLE_HORIZONTAL);setCancelable(false);setButton(android.content.DialogInterface.BUTTON_NEGATIVE,"Отмена"){_,_->cancel.set(true)};show()}
        thread(name="MiniVR-offline"){
            val old=api.offlinePlayback
            val result=runCatching{api.offlinePlayback=false;api.saveOffline(id,{cancel.get()||isDestroyed}){n,total->runOnUiThread{d.max=total;d.progress=n}}}
            api.offlinePlayback=old
            runOnUiThread{
                offlineDownload=false
                if(isDestroyed||isFinishing)return@runOnUiThread
                d.dismiss();notifyUser(if(result.isSuccess)"Экскурсия скачана" else "Загрузка не завершена: "+result.exceptionOrNull()?.message)
                showOfflineTours()
            }
        }
    }
    private fun cacheSettings(){
        val labels=arrayOf("2 ГБ","5 ГБ","10 ГБ","Без лимита")
        val limits=longArrayOf(2L shl 30,5L shl 30,10L shl 30,0L)
        val selected=limits.indexOf(cachePrefs.getLong("limit",NativeMediaCache.DEFAULT_LIMIT)).coerceAtLeast(0)
        android.app.AlertDialog.Builder(this).setTitle("Кэш · %.2f ГБ".format(api.cacheBytes()/1073741824.0))
            .setSingleChoiceItems(labels,selected){_,i->cachePrefs.edit().putLong("limit",limits[i]).apply();thread{api.trimCache()}}
            .setNeutralButton("Очистить свободный кэш"){_,_->thread{api.trimCache(true)}}
            .setPositiveButton("Закрыть",null).show()
    }
    private val music by lazy { NativeMusicPlayer { api.cachedAudio(it) } }
    private val audio by lazy { NativeAudioGuide({ api.cachedAudio(it) }) { guideSpeaking=it;music.duck(it||teacherSpeaking) } }
    private val student by lazy { StudentSession(serverBase, applicationContext) }
    private var signedIn=false
    private var localConnecting=false
    private var studentGroupsLoading=false
    private var localRetry=true
    private val retryLocal=Runnable { if(foreground&&localRetry&&groupId==0) connectLocal() }
    private val retryStudentGroups=Runnable {
        if(foreground&&studentMode&&signedIn&&groupId==0&&!student.localMode)loadStudentGroupsForStartup()
    }
    private var groupId=0
    private var groupEpoch=0
    private var foreground=false
    private var pollBusy=false
    private var lessonState:JSONObject?=null
    private var lessonKey=""
    private var requestedScene=0
    private var loadedLessonTour=0
    private var classroomLoading=false
    private var inkSignature=""
    private var viewStamp=""
    private var viewMotion:FloatArray?=null
    private var viewStart=0L
    private var viewDuration=800f
    private var teacherSpeaking=false
    private var guideSpeaking=false
    private var voiceBusy=false
    private var voiceEpoch=0
    private var voicePlayer:android.media.MediaPlayer?=null
    private var voiceFile:File?=null
    private val voiceSeen=mutableSetOf<Long>()
    private val voiceQueue=java.util.ArrayDeque<Long>()
    private lateinit var classroomCover:LinearLayout
    private lateinit var classroomLabel:TextView
    private lateinit var groupButton:Button
    private lateinit var studentModeButton:Button
    private val classroomPoll=object:Runnable{
        override fun run(){
            if(!foreground||groupId==0)return
            if(!pollBusy){
                pollBusy=true
                val epoch=groupEpoch;val id=groupId
                thread(name="MiniVR-classroom"){
                    val result=runCatching{student.poll(id)}
                    runOnUiThread{
                        if(epoch!=groupEpoch)return@runOnUiThread
                        pollBusy=false
                        if(!foreground)return@runOnUiThread
                        result.onSuccess{applyLesson(it)}.onFailure{
                            stopVoice(false);audio.pause();renderer.classroomWaiting=true;classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE;classroomLabel.text="Связь потеряна. Повторное подключение…"
                            if(it is StudentSession.Failure&&it.sessionInvalid){
                                leaveClassroom();classroomCover.visibility=View.GONE;signedIn=false;student.forget();if(student.localMode)connectLocal() else notifyUser("Сессия завершена. Войдите через Группы.")
                            }else if(it is StudentSession.Failure&&it.code==403){
                                leaveClassroom();classroomCover.visibility=View.GONE;notifyUser("Группа недоступна. Выберите другую группу.")
                            }
                        }
                    }
                }
            }
            ui.postDelayed(this,750)
        }
    }
    private val generation = AtomicInteger()
    private var catalog: List<CatalogEntry> = emptyList()
    private var cachedPanoramaEntries: List<CatalogEntry> = emptyList()
    private var tour: TourEntry? = null
    private var index = -1
    private var current: SceneEntry? = null
    private var selectedMaterialId: Int? = null
    private var selectedMaterialIsTour = false
    private var tileStreamer: NativeTileStreamer? = null
    private var gyro = false
    private var gyroSensor: Sensor? = null
    private var gravitySample: FloatArray? = null
    private var magneticSample: FloatArray? = null
    private var tiltOnly = false
    private var orientationSource = ""
    private val rotationTypes = intArrayOf(Sensor.TYPE_GAME_ROTATION_VECTOR, Sensor.TYPE_ROTATION_VECTOR, Sensor.TYPE_GEOMAGNETIC_ROTATION_VECTOR)
    private fun sensorInfo(): String {
        val types = listOf(Sensor.TYPE_GAME_ROTATION_VECTOR to "Game Rotation", Sensor.TYPE_ROTATION_VECTOR to "Rotation Vector",
            Sensor.TYPE_GEOMAGNETIC_ROTATION_VECTOR to "Geomagnetic Rotation", Sensor.TYPE_GYROSCOPE to "Гироскоп",
            Sensor.TYPE_ACCELEROMETER to "Акселерометр", Sensor.TYPE_MAGNETIC_FIELD to "Магнитометр")
        return types.joinToString("\n") { (type, label) ->
            "$label: " + (sensors.getDefaultSensor(type)?.name ?: "нет")
        }
    }
    private fun orientationHint(): String {
        if (gyro) return orientationSource
        for (type in rotationTypes) {
            val sensor = sensors.getDefaultSensor(type)
            if (sensor != null) return sensor.name
        }
        if (sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER) == null) return "Нет датчика ориентации"
        return if (sensors.getDefaultSensor(Sensor.TYPE_MAGNETIC_FIELD) != null)
            "Акселерометр + магнитометр"
        else "Только наклон; горизонтально — пальцем"
    }
    private var baseline: NativeViewOrientation.GyroAngles? = null
    private var latestGyro: NativeViewOrientation.GyroAngles? = null
    private var baselineView = Pair(0f, 0f)
    private var lastTouchX = 0f
    private var lastTouchY = 0f
    private var guidedIndex = -1
    private var narrationPaused = false
    private var rotationReady = false
    private var rotationDirection = 1
    private var touchingPanorama = false
    private var rotationClock = 0L
    private var lastCameraPose:FloatArray?=null
    private var cameraTrackSensorStart:NativeViewOrientation.GyroAngles?=null
    private var cameraTrackInterrupted=false
    private data class GuidedCameraTransition(
        val fromYaw:Float,
        val toYaw:Float,
        val fromPitch:Float,
        val toPitch:Float,
        val startedAt:Long,
        val durationMs:Long,
        val fromBaseline:Pair<Float,Float>?,
        val toBaseline:Pair<Float,Float>?,
        val sensorStart:NativeViewOrientation.GyroAngles?
    )
    private var guidedCameraTransition:GuidedCameraTransition?=null

    private fun animateGuidedCamera(yaw:Float,pitch:Float){
        val safePitch=pitch.coerceIn(-89f,89f)
        val sensorDelta=if(gyro&&baseline!=null&&latestGyro!=null)
            NativeViewOrientation.relativeView(baseline!!,latestGyro!!) else null
        val fromBase=if(gyro){
            if(baseline!=null&&latestGyro!=null)baselineView else Pair(renderer.yaw,renderer.pitch)
        }else null
        val toBase=sensorDelta?.let{
            Pair(if(tiltOnly)baselineView.first else yaw-it.yaw,safePitch-it.pitch)
        }
        guidedCameraTransition=GuidedCameraTransition(
            renderer.yaw,yaw,renderer.pitch,safePitch,
            android.os.SystemClock.uptimeMillis(),1600L,
            fromBase,toBase,if(gyro)latestGyro else null
        )
    }

    private fun tickGuidedCamera(now:Long){
        val transition=guidedCameraTransition?:return
        val sensorStart=transition.sensorStart
        if(gyro&&sensorStart!=null&&latestGyro!=null){
            val movement=NativeViewOrientation.relativeView(sensorStart,latestGyro!!)
            // A deliberate head/phone turn takes control immediately.
            if(kotlin.math.abs(movement.yaw)>3f||kotlin.math.abs(movement.pitch)>3f){
                guidedCameraTransition=null
                return
            }
        }
        val progress=((now-transition.startedAt).toFloat()/transition.durationMs.coerceAtLeast(1L))
            .coerceIn(0f,1f)
        val eased=progress*progress*(3f-2f*progress)
        val sensorDelta=if(gyro&&baseline!=null&&latestGyro!=null)
            NativeViewOrientation.relativeView(baseline!!,latestGyro!!) else NativeViewOrientation.ViewDelta(0f,0f)
        val yaw:Float
        val pitch:Float
        if(gyro&&transition.fromBaseline!=null){
            val targetBase=transition.toBaseline
                ?:Pair(transition.toYaw-sensorDelta.yaw,transition.toPitch-sensorDelta.pitch)
            val baseYaw=NativeViewOrientation.interpolateYaw(transition.fromBaseline.first,targetBase.first,eased)
            val basePitch=NativeViewOrientation.interpolateLinear(transition.fromBaseline.second,targetBase.second,eased)
            baselineView=Pair(baseYaw,basePitch)
            yaw=if(tiltOnly)NativeViewOrientation.interpolateYaw(transition.fromYaw,transition.toYaw,eased)
                else baseYaw+sensorDelta.yaw
            pitch=basePitch+sensorDelta.pitch
        }else{
            yaw=NativeViewOrientation.interpolateYaw(transition.fromYaw,transition.toYaw,eased)
            pitch=NativeViewOrientation.interpolateLinear(transition.fromPitch,transition.toPitch,eased)
        }
        val limited=limitSeamMovement(yaw,pitch)
        renderer.yaw=limited.yaw
        renderer.pitch=limited.pitch
        if(gyro&&transition.fromBaseline!=null&&baseline!=null&&latestGyro!=null){
            val delta=NativeViewOrientation.relativeView(baseline!!,latestGyro!!)
            baselineView=Pair(if(tiltOnly)baselineView.first else limited.yaw-delta.yaw,limited.pitch-delta.pitch)
        }
        if(progress>=1f)guidedCameraTransition=null
    }

    private fun limitSeamMovement(candidateYaw:Float,candidatePitch:Float):NativeSeamGuard.Result {
        val scene=current
        if(!rotationReady||scene==null||scene.projection!="360"||scene.stereo!="mono"||
            !scene.effects.optBoolean("hideSeamDuringRotation")){
            return NativeSeamGuard.Result(candidateYaw,candidatePitch,false,"disabled")
        }
        // Cardboard renders two side-by-side eye viewports. The web guard uses
        // the dimensions of one rendered view, so use the same per-eye aspect.
        val eyeCount=if(renderer.cardboard)2 else 1
        val width=(renderer.viewportWidth/eyeCount).coerceAtLeast(1)
        val height=renderer.viewportHeight.coerceAtLeast(1)
        val fov=if(renderer.cardboard&&renderer.cardboardProfile.name!="Без коррекции")
            renderer.cardboardProfile.fov else renderer.fieldOfView
        val marginPx=15f*resources.displayMetrics.density
        return NativeSeamGuard.limit(
            renderer.yaw,renderer.pitch,candidateYaw,candidatePitch,
            width,height,fov,enabled=true,safeMarginPx=marginPx
        )
    }

    private val rotationTick = object : Runnable {
        override fun run() {
            val now = android.os.SystemClock.uptimeMillis()
            val dt = ((now - rotationClock).coerceIn(0L, 100L)) / 1000f
            rotationClock = now
            val scene = current
            tickClassroomView(now)
            val time=if(groupId==0)audio.sceneTime() else null
            if(time==null){
                cameraTrackSensorStart=null
                cameraTrackInterrupted=false
                lastCameraPose=null
            }
            tickGuidedCamera(now)
            val pose=if(scene!=null&&time!=null&&!cameraTrackInterrupted) sampleCameraTrack(scene,time) else null
            if(pose!=null&&rotationReady&&guidedCameraTransition==null){
                if(gyro&&cameraTrackSensorStart==null)cameraTrackSensorStart=latestGyro
                val prev=lastCameraPose?:floatArrayOf(scene?.startYaw?:0f,scene?.startPitch?:0f,scene?.startFov?:75f)
                val yawDelta=((pose[0]-prev[0]+540f)%360f)-180f
                val pitchDelta=pose[1]-prev[1]
                val targetYaw:Float
                val targetPitch:Float
                if(gyro&&baseline!=null&&latestGyro!=null){
                    baselineView=Pair(baselineView.first+yawDelta,baselineView.second+pitchDelta)
                    val sensorDelta=NativeViewOrientation.relativeView(baseline!!,latestGyro!!)
                    targetYaw=if(tiltOnly)renderer.yaw+yawDelta else baselineView.first+sensorDelta.yaw
                    targetPitch=baselineView.second+sensorDelta.pitch
                }else{
                    targetYaw=renderer.yaw+yawDelta
                    targetPitch=(renderer.pitch+pitchDelta).coerceIn(-85f,85f)
                }
                val limited=limitSeamMovement(targetYaw,targetPitch)
                renderer.yaw=limited.yaw
                renderer.pitch=limited.pitch
                if(gyro&&baseline!=null&&latestGyro!=null){
                    val sensorDelta=NativeViewOrientation.relativeView(baseline!!,latestGyro!!)
                    baselineView=Pair(if(tiltOnly)baselineView.first else limited.yaw-sensorDelta.yaw,limited.pitch-sensorDelta.pitch)
                }
                renderer.fieldOfView=(renderer.fieldOfView+pose[2]-prev[2]).coerceIn(30f,95f)
                lastCameraPose=pose
            }
            if (groupId==0 && rotationReady && scene != null && scene.projection == "360" &&
                scene.stereo == "mono" && !gyro && !touchingPanorama && guidedCameraTransition==null) {
                val fx = scene.effects
                val speed = fx.optDouble("rotationSpeed", 1.0).toFloat().coerceIn(0f, 10f)
                if (fx.optBoolean("rotation") && speed > 0f) {
                    val directedStep=speed*dt*rotationDirection
                    if(fx.optBoolean("hideSeamDuringRotation")){
                        val limited=limitSeamMovement(renderer.yaw+directedStep,renderer.pitch)
                        renderer.yaw=limited.yaw
                        if(limited.blocked)rotationDirection*=-1
                    }else{
                        renderer.yaw+=directedStep
                    }
                }
            }
            ui.postDelayed(this, 16L)
        }
    }
    private fun sampleCameraTrack(scene:SceneEntry,time:Double):FloatArray? {
        val frames=scene.cameraFrames
        if(frames.length()==0)return null
        var at=0.0;var a=floatArrayOf(scene.startYaw?:0f,scene.startPitch?:0f,scene.startFov?:75f)
        var bt=0.0;var b=a
        for(i in 0 until frames.length()){
            val row=frames.optJSONObject(i)?:continue
            val t=row.optDouble("time");val p=floatArrayOf(row.optDouble("yaw").toFloat(),row.optDouble("pitch").toFloat(),row.optDouble("fov").toFloat())
            if(!t.isFinite()||t<0||p.any{!it.isFinite()})continue
            bt=t;b=p
            if(t>time)break
            at=t;a=p
        }
        if(bt<=at)return a
        var u=((time-at)/(bt-at)).toFloat().coerceIn(0f,1f);u=u*u*(3-2*u)
        val delta=((b[0]-a[0]+540f)%360f)-180f
        return floatArrayOf(((a[0]+delta*u+540f)%360f)-180f,a[1]+(b[1]-a[1])*u,a[2]+(b[2]-a[2])*u)
    }
    private var autoplay = false
    private var sceneNarrationAvailable = false
    private val nextScene = Runnable { if (autoplay) { sceneEducationDue=true; if(sceneEducationBlocksNext()){sceneEducationAdvancePending=true;maybeStartSceneEducation()} else moveScene(1) } }
    private fun onSceneNarrationFinished(token:Int){
        if(token!=generation.get()||!renderer.cardboard)return
        sceneEducationDue=true
        if(groupId==0&&autoplay)sceneEducationAdvancePending=true
        if(sceneEducationBlocksNext())maybeStartSceneEducation()
        else if(groupId==0&&autoplay)moveScene(1)
    }

    private fun dp(n: Int) = (n * resources.displayMetrics.density).toInt()

    private fun button(label: String, action: () -> Unit): Button = Button(this).apply {
        text = label
        textSize = 13f
        isAllCaps = false
        minWidth = dp(52)
        minHeight = dp(56)
        typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
        setTextColor(MiniVrStyle.text)
        background = MiniVrStyle.touchBackground(this@MainActivity)
        setPadding(dp(10), 0, dp(10), 0)
        setOnClickListener { action() }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        renderer.quality=qualityPrefs.getInt("level",2).coerceIn(0,2)
        renderer.depthEnabled=stereoPrefs.getBoolean("enabled",true)
        renderer.cardboardRaySteps=stereoPrefs.getInt("steps",12).coerceIn(8,32)
        renderer.cardboardStereoStrength=stereoPrefs.getFloat("strength",1f).coerceIn(0f,1.5f)
        window.statusBarColor = MiniVrStyle.background
        window.navigationBarColor = MiniVrStyle.background
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        sensors = getSystemService(SENSOR_SERVICE) as SensorManager
        val root = FrameLayout(this).apply { setBackgroundColor(Color.BLACK) }
        val scale = ScaleGestureDetector(this, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
            override fun onScale(detector: ScaleGestureDetector): Boolean {
                renderer.fieldOfView = (renderer.fieldOfView / detector.scaleFactor).coerceIn(35f, 100f)
                return true
            }
        })
        renderer.onContextRestored={
            val token=generation.get()
            ui.post{
                if(!isDestroyed&&!isFinishing&&token==generation.get()&&rotationReady){
                    current?.let{loadDepthAndMasks(it,token)}
                }
            }
        }
        surface = GLSurfaceView(this).apply {
            setEGLContextClientVersion(2)
            setPreserveEGLContextOnPause(true)
            setRenderer(renderer)
            renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
            setOnTouchListener { _, event ->
                if (renderer.cardboard) return@setOnTouchListener true
                scale.onTouchEvent(event)
                when (event.actionMasked) {
                    MotionEvent.ACTION_DOWN -> {
                        touchingPanorama = true
                        guidedCameraTransition=null
                        if(audio.sceneTime()!=null){cameraTrackInterrupted=true;cameraTrackSensorStart=null;lastCameraPose=null}
                        lastTouchX = event.x; lastTouchY = event.y
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { touchingPanorama = false }
                    MotionEvent.ACTION_MOVE -> if (event.pointerCount == 1 && (!gyro || tiltOnly) && !scale.isInProgress) {
                        val dx = event.x - lastTouchX
                        val dy = event.y - lastTouchY
                        val targetYaw=renderer.yaw-dx*.18f
                        val targetPitch=if(!gyro)
                            (renderer.pitch+NativeViewOrientation.dragPitchDelta(dy)).coerceIn(-89f,89f)
                            else renderer.pitch
                        val limited=limitSeamMovement(targetYaw,targetPitch)
                        renderer.yaw=limited.yaw
                        renderer.pitch=limited.pitch
                        // Match MiniVR web dragging: the panorama follows the finger.
                        renderer.motionX = (renderer.motionX + dx * .004f).coerceIn(-.8f, .8f)
                        renderer.motionY = (renderer.motionY + dy * .004f).coerceIn(-.8f, .8f)
                    }
                }
                lastTouchX = event.x; lastTouchY = event.y
                true
            }
        }
        root.addView(surface, FrameLayout.LayoutParams(-1, -1))
        surface.addOnLayoutChangeListener { _,l,t,r,b,ol,ot,or,ob -> if(r-l!=or-ol || b-t!=ob-ot) applyRenderResolution() }
        overlay = HotspotOverlay(this, renderer) { onHotspot(it) }
        root.addView(overlay, FrameLayout.LayoutParams(-1, -1))

        topBar = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(10), dp(7), dp(10), dp(6))
            background = MiniVrStyle.border(this@MainActivity, MiniVrStyle.glass,
                0x883A8294.toInt(), 10)
        }
        val topRow = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
        topRow.addView(MiniVrStyle.brand(this), LinearLayout.LayoutParams(-2, dp(55)))
        title = TextView(this).apply {
            text = "Панорамы 360°"
            setTextColor(MiniVrStyle.text)
            textSize = 14f
            setTypeface(null, Typeface.BOLD)
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(10), 0, dp(6), 0)
            maxLines = 1
            ellipsize = android.text.TextUtils.TruncateAt.END
        }
        topRow.addView(title, LinearLayout.LayoutParams(0, dp(55), 1f))
        musicButton = button("♫ Музыка") {
            if (!music.hasTracks()) {
                Toast.makeText(this, "В каталоге нет музыкальных треков", Toast.LENGTH_SHORT).show()
            } else {
                showMusicPlayer()
            }
        }.apply {
            textSize = 10.5f
            setPadding(dp(7), 0, dp(7), 0)
        }
        topRow.addView(musicButton, LinearLayout.LayoutParams(-2, dp(46)))
        topRow.addView(button("ⓘ") { showDescription() }, LinearLayout.LayoutParams(dp(42), dp(46)))
        groupButton=button("Группы") { showStudentGroups() }
        topRow.addView(groupButton, LinearLayout.LayoutParams(-2, dp(46)))
        studentModeButton=button("Ученик") { setStudentMode(!studentMode) }.apply {
            textSize=10.5f
            setPadding(dp(6),0,dp(6),0)
            contentDescription="Включить или выключить режим учащегося"
        }
        topRow.addView(studentModeButton, LinearLayout.LayoutParams(-2, dp(46)))
        topRow.addView(button("☰ МАТЕРИАЛЫ") { if(groupId==0)openCatalog() }.apply {
            textSize = 10.5f
            setPadding(dp(7), 0, dp(7), 0)
        }, LinearLayout.LayoutParams(-2, dp(46)))
        topBar.addView(topRow)
        notice = TextView(this).apply {
            textSize = 11f
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL)
            setTextColor(MiniVrStyle.cyan)
            letterSpacing = .06f
            setPadding(dp(5), dp(2), dp(5), dp(5))
            maxLines = 2
        }
        topBar.addView(notice)
        root.addView(topBar, FrameLayout.LayoutParams(-1, -2, Gravity.TOP).apply {
            leftMargin = dp(10)
            rightMargin = dp(10)
            topMargin = dp(8)
        })

        bottomBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(dp(5), dp(5), dp(5), dp(5))
            background = MiniVrStyle.border(this@MainActivity,
                MiniVrStyle.glass, 0xAA3FDCED.toInt(), 12)
        }
        fun addPrimary(button: Button, weight: Float = 1f) {
            bottomBar.addView(button, LinearLayout.LayoutParams(0, dp(54), weight).apply {
                leftMargin = dp(2)
                rightMargin = dp(2)
            })
        }
        previousButton = button("◀ Назад") { moveScene(-1) }
        scenesButton = button("▦ Каталог") { if(tour!=null)openScenes() else openCatalog() }
        nextButton = button("Далее ▶") { moveScene(1) }
        addPrimary(previousButton)
        addPrimary(scenesButton, 1.25f)
        addPrimary(nextButton)
        addPrimary(button("⚙ МЕНЮ") { openControls() })
        for (i in 0 until bottomBar.childCount) {
            (bottomBar.getChildAt(i) as Button).apply {
                textSize = 12f
                setPadding(dp(3), 0, dp(3), 0)
                setSingleLine(true)
            }
        }
        updateNavigationButtons()
        root.addView(bottomBar, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM).apply {
            leftMargin = dp(9)
            rightMargin = dp(9)
            bottomMargin = dp(10)
        })
        exitVr = button("×") {
            Toast.makeText(this,"Удерживайте крестик для выхода из VR",Toast.LENGTH_SHORT).show()
        }.apply {
            visibility = View.GONE
            textSize=18f
            minWidth=0
            minHeight=0
            minimumWidth=0
            minimumHeight=0
            setPadding(0,0,0,0)
            contentDescription="Выход из VR: удерживайте крестик"
            setOnLongClickListener {
                if(renderer.cardboard && !isFinishing){
                    android.app.AlertDialog.Builder(this@MainActivity)
                        .setTitle("Выйти из Cardboard?")
                        .setMessage("Вернуться к обычному просмотру панорамы?")
                        .setNegativeButton("Остаться в VR",null)
                        .setPositiveButton(if(studentMode)"Выключить режим ученика" else "Выйти"){_,_->
                            if(studentMode)setStudentMode(false) else setCardboard(false)
                        }
                        .show()
                }
                true
            }
        }
        root.addView(exitVr, FrameLayout.LayoutParams(dp(32), dp(32), Gravity.TOP or Gravity.RIGHT).apply {
            topMargin = dp(7)
            rightMargin = dp(7)
        })
        vrPreviousButton=button("‹"){moveScene(-1)}.apply{
            visibility=View.GONE;textSize=25f;minWidth=0;minHeight=0;minimumWidth=0;minimumHeight=0
            setPadding(0,0,0,0);alpha=.62f;contentDescription="Предыдущая панорама"
        }
        root.addView(vrPreviousButton,FrameLayout.LayoutParams(dp(38),dp(52),Gravity.CENTER_VERTICAL or Gravity.LEFT).apply{leftMargin=dp(2)})
        vrNextButton=button("›"){moveScene(1)}.apply{
            visibility=View.GONE;textSize=25f;minWidth=0;minHeight=0;minimumWidth=0;minimumHeight=0
            setPadding(0,0,0,0);alpha=.62f;contentDescription="Следующая панорама"
        }
        root.addView(vrNextButton,FrameLayout.LayoutParams(dp(38),dp(52),Gravity.CENTER_VERTICAL or Gravity.RIGHT).apply{rightMargin=dp(2)})
        batteryWarning=TextView(this).apply{
            visibility=View.GONE
            textSize=11f
            typeface=Typeface.create(Typeface.MONOSPACE,Typeface.BOLD)
            setTextColor(0xffff625d.toInt())
            setPadding(dp(4),dp(2),dp(4),dp(2))
            setBackgroundColor(0xaa101820.toInt())
            gravity=Gravity.CENTER
            contentDescription="Низкий заряд батареи"
        }
        root.addView(batteryWarning,FrameLayout.LayoutParams(-2,dp(24),Gravity.TOP or Gravity.RIGHT).apply{
            topMargin=dp(11)
            rightMargin=dp(45)
        })
        vrOpticsButton=button("⚙ VR"){Toast.makeText(this,"Удерживайте для настроек VR",Toast.LENGTH_SHORT).show()}.apply{
            visibility=View.GONE
            setOnLongClickListener{if(renderer.cardboard&&groupId==0)showCardboardControls();true}
        }
        root.addView(vrOpticsButton,FrameLayout.LayoutParams(-2,dp(42),Gravity.TOP or Gravity.LEFT).apply{topMargin=dp(10);leftMargin=dp(10)})
        interfaceToggle=button("−"){interfaceHidden=!interfaceHidden;syncViewerInterface()}.apply{textSize=18f;setPadding(0,0,0,0);alpha=.78f;contentDescription="Скрыть интерфейс"}
        root.addView(interfaceToggle,FrameLayout.LayoutParams(dp(40),dp(40),Gravity.CENTER_VERTICAL or Gravity.LEFT).apply{leftMargin=dp(6)})
        classroomCover=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL;gravity=Gravity.CENTER;setBackgroundColor(0xff091923.toInt());setPadding(dp(24),dp(24),dp(24),dp(24))}
        classroomLabel=TextView(this).apply{setTextColor(Color.WHITE);textSize=18f;gravity=Gravity.CENTER;text="Вход учащегося"}
        classroomCover.addView(classroomLabel)
        classroomCover.addView(button("Выбрать группу") { if(signedIn)showStudentGroups() else showStudentLogin() })
        classroomCover.addView(button("Настройки сервера") { serverSettings() })
        classroomCover.addView(button("Скачанные экскурсии") { showOfflineTours() })
        classroomCover.addView(button("Выйти из аккаунта") { logoutStudent() })
        root.addView(classroomCover,FrameLayout.LayoutParams(-1,-1))
        setContentView(root)
        signedIn=student.hasLogin()
        classroomCover.visibility=View.GONE
        syncStudentModeButton()
        if(studentMode)startStudentMode()
        else if(student.localMode)connectLocal() else openCatalog()
    }

    private fun syncStudentModeButton(){
        if(!::studentModeButton.isInitialized)return
        studentModeButton.text=if(studentMode)"Ученик ✓" else "Ученик"
        studentModeButton.alpha=if(studentMode)1f else .78f
    }
    private fun setStudentMode(enabled:Boolean){
        if(studentMode==enabled){if(enabled)startStudentMode();return}
        studentModePrefs.edit().putBoolean("enabled",enabled).apply()
        syncStudentModeButton()
        if(enabled){
            renderer.classroomWaiting=true
            if(!renderer.cardboard)setCardboard(true)
            startStudentMode()
        }else{
            localRetry=false;ui.removeCallbacks(retryLocal);ui.removeCallbacks(retryStudentGroups)
            if(groupId!=0)leaveClassroom()
            renderer.classroomWaiting=false
            if(renderer.cardboard)setCardboard(false)
            classroomCover.visibility=View.GONE
            openCatalog()
        }
    }
    private fun startStudentMode(){
        if(!studentMode||isFinishing||isDestroyed)return
        renderer.classroomWaiting=true
        if(!renderer.cardboard)setCardboard(true)
        if(student.localMode){localRetry=true;connectLocal();return}
        if(!signedIn){showStudentLogin();return}
        loadStudentGroupsForStartup()
    }
    private fun loadStudentGroupsForStartup(){
        if(studentGroupsLoading)return
        studentGroupsLoading=true
        val epoch=groupEpoch
        thread(name="MiniVR-student-start"){
            val result=runCatching{student.groups()}
            runOnUiThread{
                studentGroupsLoading=false
                if(isDestroyed||isFinishing||!studentMode||epoch!=groupEpoch)return@runOnUiThread
                result.onSuccess{presentGroups(it)}.onFailure{
                    if(it is StudentSession.Failure&&it.sessionInvalid){
                        signedIn=false;student.forget();showStudentLogin()
                    }else{
                        notifyUser("Не удалось загрузить учебные группы: "+(it.message?:"Нет связи"))
                        Toast.makeText(this,"Проверьте подключение к серверу учащихся",Toast.LENGTH_LONG).show()
                        ui.removeCallbacks(retryStudentGroups);ui.postDelayed(retryStudentGroups,8000)
                    }
                }
            }
        }
    }

    private fun serverSettings(){
        val input=android.widget.EditText(this).apply{setSingleLine(true);setText(serverBase);hint="192.168.1.100:8080"}
        val dialog=android.app.AlertDialog.Builder(this).setTitle("Адрес сервера MiniVR").setMessage("Локальный IP — автоматический вход ученика. Для смены сервера приложение перезапустит просмотр.").setView(input).setNegativeButton("Отмена",null).setNeutralButton("Основной сервер",null).setPositiveButton("Сохранить",null).create()
        dialog.setOnShowListener{
            fun change(value:String){runCatching{LocalServer.save(this,value)}.onSuccess{localRetry=false;ui.removeCallbacks(retryLocal);dialog.dismiss();leaveClassroom();recreate()}.onFailure{input.error=it.message?:"Неверный адрес"}}
            dialog.getButton(-1).setOnClickListener{change(input.text.toString())};dialog.getButton(-3).setOnClickListener{change(BuildConfig.API_BASE)}
        };dialog.show()
    }
    private fun connectLocal(){
        if(!student.localMode||localConnecting||isDestroyed||isFinishing)return
        localRetry=true;localConnecting=true;val epoch=groupEpoch
        classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE
        classroomLabel.text="Подключение к "+serverBase
        thread(name="MiniVR-local-login"){
            val result=runCatching{student.localLogin()}
            runOnUiThread{localConnecting=false;if(isDestroyed||isFinishing||epoch!=groupEpoch||!localRetry)return@runOnUiThread
                result.onSuccess{data->signedIn=true;val group=data.getJSONArray("groups").getJSONObject(0);joinClassroom(group.getInt("id"),data.optString("name")+" · "+group.optString("name"))}.onFailure{classroomLabel.text="Нет подключения: "+(it.message?:"Ошибка");ui.removeCallbacks(retryLocal);if(foreground)ui.postDelayed(retryLocal,5000)}
            }
        }
    }
    private fun showStudentLogin(){
        if(student.localMode){connectLocal();return}
        if(isFinishing||isDestroyed)return
        val form=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL;setPadding(dp(20),0,dp(20),0)}
        val user=android.widget.EditText(this).apply{hint="Логин";isSingleLine=true}
        val pass=android.widget.EditText(this).apply{hint="Пароль";inputType=129;isSingleLine=true}
        form.addView(user);form.addView(pass)
        val dialog=android.app.AlertDialog.Builder(this).setTitle("MiniVR — учащийся").setView(form).setCancelable(false)
            .setNegativeButton("Отмена",null).setPositiveButton("Войти",null).create()
        dialog.setOnShowListener{
            val login=dialog.getButton(android.app.AlertDialog.BUTTON_POSITIVE)
            login.setOnClickListener{
                val name=user.text.toString().trim();val password=pass.text.toString()
                if(name.isBlank()||password.isBlank()){pass.error="Введите логин и пароль";return@setOnClickListener}
                login.isEnabled=false
                thread(name="MiniVR-login"){
                    val result=runCatching{student.login(name,password)}
                    runOnUiThread{
                        if(isDestroyed||isFinishing||!dialog.isShowing)return@runOnUiThread
                        login.isEnabled=true
                        result.onSuccess{signedIn=true;pass.text.clear();dialog.dismiss();presentGroups(it)}
                            .onFailure{pass.error=it.message?:"Ошибка входа"}
                    }
                }
            }
        };dialog.show()
    }
    private fun showStudentGroups(){
        if(student.localMode){connectLocal();return}
        if(!signedIn){showStudentLogin();return}
        val epoch=groupEpoch
        thread(name="MiniVR-groups"){
            val result=runCatching{student.groups()}
            runOnUiThread{
                if(isDestroyed||isFinishing||epoch!=groupEpoch)return@runOnUiThread
                result.onSuccess{presentGroups(it)}.onFailure{notifyUser(if(it is StudentSession.Failure&&it.reason=="authorization_missing")"Сервер не получил токен авторизации" else it.message?:"Нет связи с преподавателем");if(it is StudentSession.Failure&&it.sessionInvalid){leaveClassroom();signedIn=false;student.forget();showStudentLogin()}}
            }
        }
    }
    private fun presentGroups(data:JSONObject){
        val groups=data.optJSONArray("groups")?:org.json.JSONArray()
        if(studentMode){
            val remembered=studentModePrefs.getInt("last_group_id",0)
            val selected=(0 until groups.length()).mapNotNull{groups.optJSONObject(it)}
                .firstOrNull{it.optInt("id")==remembered}
                ?:if(groups.length()==1)groups.optJSONObject(0) else null
            if(selected!=null){
                if(groupId!=selected.optInt("id"))joinClassroom(selected.optInt("id"),selected.optString("name"))
                return
            }
            if(groups.length()==0){
                classroomLabel.text="Вы пока не добавлены в учебную группу"
                Toast.makeText(this,"Ожидание добавления в учебную группу",Toast.LENGTH_LONG).show()
                ui.removeCallbacks(retryStudentGroups);ui.postDelayed(retryStudentGroups,8000)
                return
            }
            ui.removeCallbacks(retryStudentGroups)
        }
        val labels=(0 until groups.length()).map{groups.getJSONObject(it).optString("name")}
        android.app.AlertDialog.Builder(this).setTitle(data.optString("name")+" — учебные группы")
            .setItems(labels.toTypedArray()){_,i->joinClassroom(groups.getJSONObject(i).getInt("id"),labels[i])}
            .setPositiveButton("Самостоятельный просмотр"){_,_->leaveClassroom();classroomCover.visibility=View.GONE;openCatalog()}
            .setNegativeButton("Выйти"){_,_->logoutStudent()}.show()
        if(labels.isEmpty())classroomLabel.text="Вы пока не добавлены в учебную группу"
    }
    private fun logoutStudent(){
        localRetry=false;ui.removeCallbacks(retryLocal);ui.removeCallbacks(retryStudentGroups);leaveClassroom();signedIn=false;classroomCover.visibility=View.GONE
        thread(name="MiniVR-logout"){
            runCatching{student.logout()}
            runOnUiThread{
                if(studentMode){renderer.classroomWaiting=true;if(!renderer.cardboard)setCardboard(true);showStudentLogin()}
                else openCatalog()
            }
        }
    }
    private fun joinClassroom(id:Int,name:String){
        ui.removeCallbacks(retryStudentGroups)
        leaveClassroom();groupId=id;groupEpoch++;groupButton.text="Группы";autoplay=false
        if(studentMode){
            studentModePrefs.edit().putInt("last_group_id",id).apply()
            renderer.classroomWaiting=true
            if(!renderer.cardboard)setCardboard(true)
        }
        syncViewerInterface()
        classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE
        classroomLabel.text="Группа: $name\nОжидание экскурсии…"
        updateNavigationButtons();ui.post(classroomPoll)
        thread(name="MiniVR-classroom-music"){
            val tracks=runCatching{api.music()}.getOrDefault(emptyList())
            runOnUiThread{if(groupId==id){music.setTracks(tracks);current?.effects?.optInt("musicTrackId",0)?.let{music.selectTrack(it)};updateMusicButton()}}
        }
    }
    private var educationKey=""
    private var educationRun=0
    private var educationDialog:android.app.AlertDialog?=null
    private var soloQuizCompletedTour=0
    private var sceneEducationEpoch=0
    private var sceneEducationViewToken=0
    private var sceneEducationKey=""
    private var sceneEducationDue=false
    private var sceneEducationAdvancePending=false
    private var sceneEducationLoading=false
    private var sceneEducationFinished=false
    private var sceneEducationDeadline=0L
    private val sceneEducationTimer=Runnable { sceneEducationDue=true; maybeStartSceneEducation() }
    private var sceneEducationItems:List<JSONObject> = emptyList()
    private var sceneEducationLesson=""
    private var sceneEducationTour=0
    private var sceneEducationScene=0
    private var sceneEducationIndex=0
    private var sceneEducationMenuPage=0
    private var sceneEducationPoints=0
    private var sceneEducationCorrect=0
    private var sceneEducationSkipped=0
    private var sceneEducationActive=false
    private var sceneEducationBusy=false
    private var sceneEducationCurrentItem:JSONObject?=null
    private val sceneEducationCompleted=mutableSetOf<Int>()

    private fun sceneEducationValid(epoch:Int,group:Int,tourId:Int,sceneId:Int,lesson:String):Boolean{
        if(epoch!=sceneEducationEpoch||groupId!=group||tour?.id!=tourId||current?.id!=sceneId)return false
        return group==0||lessonState?.optString("lesson")==lesson
    }
    private fun syncSceneEducationButton(){ maybeStartSceneEducation() }
    private fun maybeStartSceneEducation(){
        if(!foreground||!renderer.cardboard||!rotationReady||!sceneEducationDue||sceneEducationLoading||sceneEducationFinished||sceneEducationActive||educationKey.isNotEmpty())return
        if(sceneEducationItems.isEmpty()||(groupId!=0&&lessonState?.optString("status")!="running"))return
        ui.removeCallbacks(nextScene)
        audio.stop()
        sceneEducationActive=true
        setSceneEducationPage(NativeEducationRenderer.Page(
            "Учебные задания",options=listOf("Начать задания","Пропустить все"),subtitle="Удерживайте взгляд на кнопке 2 секунды",
            overlay=true,select={choice->runOnUiThread{if(sceneEducationActive){if(choice==0)openSceneEducationTask(0)else skipSceneEducation(true)}}}
        ))
    }
    private fun sceneEducationBlocksNext():Boolean =
        renderer.cardboard&&!sceneEducationFinished&&(sceneEducationLoading||sceneEducationItems.isNotEmpty()||sceneEducationActive)
    private fun armSceneEducation(scene:SceneEntry){
        ui.removeCallbacks(sceneEducationTimer)
        val seconds=scene.durationSeconds?:scene.effects.optInt("tourDuration",30)
        if(seconds>0){
            sceneEducationDeadline=android.os.SystemClock.uptimeMillis()+seconds.coerceIn(1,3600)*1000L
            ui.postDelayed(sceneEducationTimer,seconds.coerceIn(1,3600)*1000L)
        }
    }
    private fun setSceneEducationPage(page:NativeEducationRenderer.Page){
        sceneEducationViewToken++
        renderer.education.page=page
        surface.requestRender()
        syncSceneEducationButton()
    }
    private fun dismissSceneEducation(){
        sceneEducationViewToken++
        sceneEducationActive=false
        sceneEducationBusy=false
        sceneEducationCurrentItem=null
        audio.playPoint(null)
        renderer.education.page=null
        surface.requestRender()
        syncSceneEducationButton()
    }
    private fun clearSceneEducation(){
        val clearPage=sceneEducationActive
        ui.removeCallbacks(sceneEducationTimer)
        sceneEducationDue=false;sceneEducationAdvancePending=false;sceneEducationLoading=false;sceneEducationFinished=false;sceneEducationDeadline=0L
        sceneEducationEpoch++
        sceneEducationViewToken++
        sceneEducationKey=""
        sceneEducationItems=emptyList()
        sceneEducationLesson=""
        sceneEducationTour=0
        sceneEducationScene=0
        sceneEducationIndex=0
        sceneEducationMenuPage=0
        sceneEducationPoints=0
        sceneEducationCorrect=0
        sceneEducationSkipped=0
        sceneEducationActive=false
        sceneEducationBusy=false
        sceneEducationCurrentItem=null
        sceneEducationCompleted.clear()
        audio.playPoint(null)
        if(clearPage&&educationKey.isEmpty())renderer.education.page=null
        surface.requestRender()
        syncSceneEducationButton()
    }
    private fun loadSceneEducation(scene:SceneEntry,tourId:Int){
        clearSceneEducation()
        if(tourId<=0||api.offlinePlayback)return
        sceneEducationLoading=true
        val epoch=sceneEducationEpoch
        val group=groupId
        val sceneId=scene.id
        thread(name="MiniVR-scene-education"){
            val result=runCatching{student.educationItems(group,tourId)}
            runOnUiThread{
                if(epoch!=sceneEducationEpoch||groupId!=group||tour?.id!=tourId||current?.id!=sceneId)return@runOnUiThread
                sceneEducationLoading=false
                val payload=result.getOrNull()
                if(payload==null){if(renderer.cardboard&&sceneEducationAdvancePending&&autoplay&&groupId==0)moveScene(1);return@runOnUiThread}
                val lesson=payload.optString("lesson")
                if(group>0&&lesson.isBlank())return@runOnUiThread
                val raw=payload.optJSONArray("items")
                sceneEducationItems=(0 until (raw?.length()?:0)).mapNotNull{raw?.optJSONObject(it)}
                    .filter{it.optInt("scene_id")==sceneId&&it.optString("kind") in listOf("find","quiz","label")}
                sceneEducationLesson=lesson
                sceneEducationTour=tourId
                sceneEducationScene=sceneId
                sceneEducationKey="$group:$tourId:$lesson:$sceneId"
                sceneEducationIndex=0
                sceneEducationMenuPage=0
                sceneEducationPoints=0
                sceneEducationCorrect=0
                sceneEducationCompleted.clear()
                syncSceneEducationButton()
                if(renderer.cardboard&&sceneEducationAdvancePending&&sceneEducationItems.isEmpty()&&autoplay&&groupId==0){moveScene(1)}
            }
        }
    }
    private fun showSceneEducationMenu(){
        if(sceneEducationActive)openSceneEducationTask(sceneEducationIndex)
        else maybeStartSceneEducation()
    }
    private fun openSceneEducationTask(index:Int){
        if(index !in sceneEducationItems.indices||!renderer.cardboard)return
        sceneEducationActive=true
        sceneEducationBusy=false
        sceneEducationIndex=index
        val item=sceneEducationItems[index]
        sceneEducationCurrentItem=item
        val voice=item.optString("audio").takeIf{it.isNotBlank()&&it!="null"}
        audio.playPoint(voice)
        val replay:(()->Unit)?=voice?.let{path->{runOnUiThread{if(sceneEducationActive)audio.playPoint(path)}}}
        val prompt=item.optString("prompt")
        when(item.optString("kind")){
            "find"->startSceneFind(item)
            "quiz"->{
                val values=item.optJSONArray("options")
                val choices=(0 until (values?.length()?:0)).map{values?.optString(it).orEmpty()}
                if(choices.size !in 2..8){advanceSceneEducation();return}
                setSceneEducationPage(NativeEducationRenderer.Page(
                    title="Вопрос ${index+1} из ${sceneEducationItems.size}\n\n$prompt",
                    options=choices,
                    subtitle="Удерживайте взгляд на выбранном ответе 2 секунды.",
                    select={answer->runOnUiThread{submitSceneQuiz(item,answer)}},
                    replay=replay,skip={runOnUiThread{skipSceneEducation(false)}}
                ))
            }
            else->{
                val description=item.optString("description").takeIf{it.isNotBlank()}
                val title=if(description==null)prompt else "$prompt\n\n$description"
                setSceneEducationPage(NativeEducationRenderer.Page(
                    title=title,
                    options=listOf("Продолжить"),
                    subtitle="Информационное задание",
                    select={choice->runOnUiThread{if(sceneEducationActive){if(choice==0)advanceSceneEducation()else skipSceneEducation(false)}}},
                    replay=replay
                ))
            }
        }
    }
    private fun startSceneFind(item:JSONObject){
        if(!renderer.cardboard||!sceneEducationActive)return
        sceneEducationBusy=false
        val voice=item.optString("audio").takeIf{it.isNotBlank()&&it!="null"}
        val replay:(()->Unit)?=voice?.let{path->{runOnUiThread{if(sceneEducationActive)audio.playPoint(path)}}}
        setSceneEducationPage(NativeEducationRenderer.Page(
            title=item.optString("prompt"),
            subtitle="Задание "+(sceneEducationIndex+1)+" / "+sceneEducationItems.size+" · Удерживайте взгляд 2 с",
            replay=replay,
            overlay=true,
            skip={runOnUiThread{skipSceneEducation(false)}},
            gaze={yaw,pitch->runOnUiThread{submitSceneFind(item,yaw,pitch)}}
        ))
    }
    private fun submitSceneFind(item:JSONObject,yaw:Float,pitch:Float){
        if(sceneEducationBusy||!sceneEducationActive)return
        audio.playPoint(null)
        val epoch=sceneEducationEpoch
        val group=groupId
        val tourId=sceneEducationTour
        val sceneId=sceneEducationScene
        val lesson=sceneEducationLesson
        sceneEducationBusy=true
        setSceneEducationPage(NativeEducationRenderer.Page("Проверяем попадание…",overlay=true))
        val requestToken=sceneEducationViewToken
        thread(name="MiniVR-find-answer"){
            val response=runCatching{student.educationFindAnswer(group,tourId,lesson,item.optInt("id"),((yaw%360f+540f)%360f)-180f,pitch.coerceIn(-90f,90f))}
            runOnUiThread{
                if(!sceneEducationValid(epoch,group,tourId,sceneId,lesson)||requestToken!=sceneEducationViewToken)return@runOnUiThread
                sceneEducationBusy=false
                val data=response.getOrNull()
                if(data==null){
                    setSceneEducationPage(NativeEducationRenderer.Page(
                        "Не удалось проверить ответ",
                        options=listOf("Повторить поиск","Пропустить"),
                        subtitle=response.exceptionOrNull()?.message?:"Проверьте соединение с сервером.",
                        color=0xffffcc66.toInt(),
                        select={choice->runOnUiThread{if(sceneEducationActive){if(choice==0)startSceneFind(item)else skipSceneEducation(false)}}}
                    ))
                    return@runOnUiThread
                }
                if(data.optBoolean("correct")){
                    val itemId=item.optInt("id")
                    if(sceneEducationCompleted.add(itemId)){
                        sceneEducationCorrect++
                        sceneEducationPoints+=data.optInt("points")
                    }
                    setSceneEducationPage(NativeEducationRenderer.Page(
                        "Правильно!",
                        subtitle="+${data.optInt("points")} балл. Всего: $sceneEducationPoints · Верно: $sceneEducationCorrect",
                        color=0xff65ebbb.toInt(),
                        progress=1f,overlay=true
                    ))
                    val feedbackToken=sceneEducationViewToken
                    ui.postDelayed({if(sceneEducationValid(epoch,group,tourId,sceneId,lesson)&&sceneEducationViewToken==feedbackToken)advanceSceneEducation()},1400)
                }else{
                    setSceneEducationPage(NativeEducationRenderer.Page(
                        "Попробуй ещё",
                        subtitle="Объект не попал в отмеченную область. Наведите прицел точнее.",
                        color=0xffffcc77.toInt(),overlay=true
                    ))
                    val feedbackToken=sceneEducationViewToken
                    ui.postDelayed({if(sceneEducationValid(epoch,group,tourId,sceneId,lesson)&&sceneEducationViewToken==feedbackToken)startSceneFind(item)},1400)
                }
            }
        }
    }
    private fun submitSceneQuiz(item:JSONObject,answer:Int){
        if(sceneEducationBusy||!sceneEducationActive)return
        val epoch=sceneEducationEpoch
        val group=groupId
        val tourId=sceneEducationTour
        val sceneId=sceneEducationScene
        val lesson=sceneEducationLesson
        sceneEducationBusy=true
        audio.playPoint(null)
        setSceneEducationPage(NativeEducationRenderer.Page("Проверяем ответ…",subtitle="Сохраняем результат задания"))
        val requestToken=sceneEducationViewToken
        thread(name="MiniVR-quiz-answer"){
            val response=runCatching{student.educationAnswer(group,tourId,lesson,item.optInt("id"),answer)}
            runOnUiThread{
                if(!sceneEducationValid(epoch,group,tourId,sceneId,lesson)||requestToken!=sceneEducationViewToken)return@runOnUiThread
                sceneEducationBusy=false
                val data=response.getOrNull()
                if(data==null){
                    setSceneEducationPage(NativeEducationRenderer.Page(
                        "Не удалось проверить ответ",
                        options=listOf("Повторить","Пропустить"),
                        subtitle=response.exceptionOrNull()?.message?:"Проверьте соединение с сервером.",
                        color=0xffffcc66.toInt(),
                        select={choice->runOnUiThread{if(sceneEducationActive){if(choice==0)openSceneEducationTask(sceneEducationIndex)else skipSceneEducation(false)}}}
                    ))
                    return@runOnUiThread
                }
                if(data.optBoolean("correct")){
                    if(sceneEducationCompleted.add(item.optInt("id"))){
                        sceneEducationCorrect++
                        sceneEducationPoints+=data.optInt("points")
                    }
                    setSceneEducationPage(NativeEducationRenderer.Page(
                        "Правильно!",
                        subtitle="+${data.optInt("points")} балл. Всего: $sceneEducationPoints · Верно: $sceneEducationCorrect",
                        color=0xff65ebbb.toInt(),
                        progress=1f
                    ))
                    val feedbackToken=sceneEducationViewToken
                    ui.postDelayed({if(sceneEducationValid(epoch,group,tourId,sceneId,lesson)&&sceneEducationViewToken==feedbackToken)advanceSceneEducation()},1400)
                }else{
                    setSceneEducationPage(NativeEducationRenderer.Page(
                        "Попробуй ещё",
                        subtitle="Выберите правильный ответ. Попытка сохранена.",
                        color=0xffffcc77.toInt()
                    ))
                    val feedbackToken=sceneEducationViewToken
                    ui.postDelayed({if(sceneEducationValid(epoch,group,tourId,sceneId,lesson)&&sceneEducationViewToken==feedbackToken)openSceneEducationTask(sceneEducationIndex)},1400)
                }
            }
        }
    }
    private fun skipSceneEducation(all:Boolean){
        if(!sceneEducationActive||sceneEducationBusy||sceneEducationFinished)return
        audio.playPoint(null)
        sceneEducationSkipped+=if(all)sceneEducationItems.size-sceneEducationIndex else 1
        if(all)sceneEducationIndex=sceneEducationItems.lastIndex
        advanceSceneEducation()
    }
    private fun advanceSceneEducation(){
        if(!sceneEducationActive)return
        val next=sceneEducationIndex+1
        if(next>=sceneEducationItems.size){
            sceneEducationFinished=true
            setSceneEducationPage(NativeEducationRenderer.Page(
                "Задания завершены",subtitle="Баллы: $sceneEducationPoints · Пропущено: $sceneEducationSkipped",color=0xff65ebbb.toInt(),overlay=true))
            val doneToken=sceneEducationViewToken
            ui.postDelayed({
                if(sceneEducationViewToken==doneToken){
                    dismissSceneEducation()
                    if(groupId==0&&autoplay)moveScene(1)
                }
            },1500)
        }else openSceneEducationTask(next)
    }

    private fun clearEducation(){
        clearSceneEducation()
        educationRun++;educationKey=""
        educationDialog?.dismiss();educationDialog=null
        audio.playPoint(null)
        renderer.education.page=null
        surface.requestRender()
    }
    private fun startStandaloneEducation(force:Boolean=false){
        if(groupId!=0)return
        val activeTour=tour?:run{Toast.makeText(this,"Итоговый тест доступен в экскурсиях",Toast.LENGTH_SHORT).show();return}
        if(api.offlinePlayback){Toast.makeText(this,"Для итогового теста подключитесь к серверу",Toast.LENGTH_LONG).show();return}
        if(!force&&soloQuizCompletedTour==activeTour.id){Toast.makeText(this,"Тест уже пройден. Для повтора откройте его в меню.",Toast.LENGTH_SHORT).show();return}
        runEducationTest(activeTour.id,0,"","solo:${activeTour.id}")
    }
    private fun finishEducation(s:JSONObject){
        val group=groupId;val tourId=s.optInt("tour");val lesson=s.optString("lesson")
        if(group==0||tourId==0||lesson.isEmpty())return
        runEducationTest(tourId,group,lesson,"$group:$tourId:$lesson")
    }
    private fun runEducationTest(tourId:Int,group:Int,lesson:String,key:String){
        if(educationKey==key)return
        clearSceneEducation()
        educationKey=key
        autoplay=false;ui.removeCallbacks(nextScene)
        val run=++educationRun
        fun valid()=run==educationRun&&groupId==group&&(group>0||tour?.id==tourId)
        val useGl=renderer.cardboard
        if(useGl){
            renderer.education.page=NativeEducationRenderer.Page("Загрузка итогового теста…",subtitle=if(group>0)"Занятие с преподавателем" else "Самостоятельная экскурсия")
            surface.requestRender()
        }else{
            educationDialog=android.app.AlertDialog.Builder(this).setTitle("Итоговый тест").setMessage("Загрузка вопросов…").setCancelable(false).create().also{it.show()}
        }
        thread(name="MiniVR-education"){
            val result=runCatching{student.educationItems(group,tourId)}
            runOnUiThread{
                if(!valid())return@runOnUiThread
                val items=result.getOrNull()?.optJSONArray("items")
                if(items==null){
                    val error=result.exceptionOrNull()?.message?:"Тест недоступен"
                    if(useGl){
                        renderer.education.page=NativeEducationRenderer.Page("Тест недоступен",subtitle=error,color=0xffffcc66.toInt())
                        ui.postDelayed({if(valid()){renderer.education.page=null;surface.requestRender()}},3500)
                    }else{
                        educationDialog?.dismiss()
                        educationDialog=android.app.AlertDialog.Builder(this).setTitle("Тест недоступен").setMessage(error)
                            .setPositiveButton("Закрыть"){_,_->educationDialog=null;if(group==0)educationKey=""}
                            .setOnCancelListener{educationDialog=null;if(group==0)educationKey=""}.show()
                    }
                    if(group==0)educationKey=""
                    return@runOnUiThread
                }
                val questions=(0 until items.length()).mapNotNull{items.optJSONObject(it)}
                    .filter{it.optInt("scene_id")==0&&it.optString("kind")=="quiz"&&(it.optJSONArray("options")?.length()?:0) in 2..8}
                if(questions.isEmpty()){
                    if(useGl){
                        renderer.education.page=NativeEducationRenderer.Page("Тест не создан",subtitle="Добавьте вопросы в конструкторе экскурсии",color=0xffffcc66.toInt())
                        ui.postDelayed({if(valid()){renderer.education.page=null;surface.requestRender()}},3500)
                    }else{
                        educationDialog?.dismiss()
                        educationDialog=android.app.AlertDialog.Builder(this).setTitle("Нет итоговых вопросов")
                            .setMessage("Добавьте вопросы во вкладке «Тестирование» конструктора экскурсии.")
                            .setPositiveButton("Понятно"){_,_->educationDialog=null}.show()
                    }
                    if(group==0)educationKey=""
                    return@runOnUiThread
                }
                var correct=0;var points=0;var failed=0
                fun finishResult(){
                    if(group==0){soloQuizCompletedTour=tourId;educationKey=""}
                }
                if(useGl){
                    fun show(i:Int){
                        if(!valid())return
                        if(i>=questions.size){
                            audio.playPoint(null)
                            finishResult()
                            renderer.education.page=NativeEducationRenderer.Page("Тест завершён",
                                subtitle="Правильных ответов: $correct из ${questions.size} · Баллы: $points"+if(failed>0)" · Не отправлено: $failed" else "",
                                progress=1f)
                            ui.postDelayed({if(valid()){renderer.education.page=null;surface.requestRender()}},5000)
                            return
                        }
                        val q=questions[i];val options=q.getJSONArray("options")
                        val voice=q.optString("audio").takeIf{it.isNotBlank()&&it!="null"}
                        val replay={audio.playPoint(voice)}
                        audio.playPoint(voice)
                        val title=q.optString("prompt")+(q.optString("description").takeIf{it.isNotBlank()}?.let{"\n\n$it"}?:"")
                        renderer.education.page=NativeEducationRenderer.Page(title,
                            (0 until options.length()).map{options.optString(it)},
                            select={answer->
                                runOnUiThread{
                                    if(valid()){
                                        audio.playPoint(null)
                                        renderer.education.page=NativeEducationRenderer.Page("Проверка ответа…",subtitle="Пожалуйста, подождите",progress=i.toFloat()/questions.size)
                                        surface.requestRender()
                                        thread(name="MiniVR-education-answer"){
                                            val response=runCatching{student.educationAnswer(group,tourId,lesson,q.optInt("id"),answer)}
                                            runOnUiThread{
                                                if(valid()){
                                                    val data=response.getOrNull()
                                                    val ok=data?.optBoolean("correct")==true
                                                    if(ok)correct++
                                                    if(data==null)failed++ else points+=data.optInt("points")
                                                    renderer.education.page=NativeEducationRenderer.Page(
                                                        if(data==null)"Ответ не отправлен" else if(ok)"Правильно" else "Неправильно",
                                                        color=if(data==null)0xffffcc66.toInt() else if(ok)0xff65ebbb.toInt() else 0xffff7777.toInt(),
                                                        subtitle=if(data==null)(response.exceptionOrNull()?.message?:"Проверьте подключение") else "Баллы: $points · Правильных: $correct",
                                                        progress=(i+1).toFloat()/questions.size)
                                                    surface.requestRender()
                                                    ui.postDelayed({show(i+1)},1500)
                                                }
                                            }
                                        }
                                    }
                                }
                            },
                            subtitle="Вопрос ${i+1} из ${questions.size} · Баллы: $points",
                            progress=i.toFloat()/questions.size,
                            replay=if(voice!=null)replay else null)
                        surface.requestRender()
                    }
                    show(0)
                }else{
                    educationDialog?.dismiss();educationDialog=null
                    fun showTouchQuestion(i:Int){
                        if(!valid())return
                        if(i>=questions.size){
                            audio.playPoint(null)
                            finishResult()
                            educationDialog=android.app.AlertDialog.Builder(this)
                                .setTitle("Тест завершён")
                                .setMessage("Правильных ответов: $correct из ${questions.size} ( ${(correct*100/questions.size)}% )\nНабрано баллов: $points"+if(failed>0)"\nНе отправлено ответов: $failed" else "")
                                .setCancelable(false)
                                .setPositiveButton("Готово"){_,_->educationDialog=null}
                                .show()
                            return
                        }
                        val q=questions[i];val options=q.getJSONArray("options")
                        val choices=Array(options.length()){n->options.optString(n)}
                        val voice=q.optString("audio").takeIf{it.isNotBlank()&&it!="null"}
                        audio.playPoint(voice)
                        val message=q.optString("prompt")+(q.optString("description").takeIf{it.isNotBlank()}?.let{"\n\n$it"}?:"")
                        val builder=android.app.AlertDialog.Builder(this)
                            .setTitle("Итоговый тест · Вопрос ${i+1} из ${questions.size}")
                            .setMessage(message)
                            .setItems(choices){_,answer->
                                audio.playPoint(null)
                                educationDialog=null
                                val loading=android.app.AlertDialog.Builder(this).setTitle("Проверка ответа")
                                    .setMessage("Пожалуйста, подождите…").setCancelable(false).create()
                                educationDialog=loading;loading.show()
                                thread(name="MiniVR-education-answer"){
                                    val response=runCatching{student.educationAnswer(group,tourId,lesson,q.optInt("id"),answer)}
                                    runOnUiThread{
                                        if(!valid()){loading.dismiss();return@runOnUiThread}
                                        loading.dismiss();if(educationDialog===loading)educationDialog=null
                                        val data=response.getOrNull()
                                        if(data==null){
                                            val retry=android.app.AlertDialog.Builder(this).setTitle("Не удалось проверить ответ")
                                                .setMessage(response.exceptionOrNull()?.message?:"Проверьте подключение к серверу.")
                                                .setPositiveButton("Повторить"){_,_->showTouchQuestion(i)}
                                                .setNegativeButton("Завершить"){_,_->if(group==0)educationKey=""}
                                                .setOnCancelListener{if(group==0)educationKey=""}.show()
                                            educationDialog=retry
                                        }else{
                                            val ok=data.optBoolean("correct")
                                            if(ok)correct++
                                            points+=data.optInt("points")
                                            val feedback=android.app.AlertDialog.Builder(this)
                                                .setTitle(if(ok)"Правильно" else "Неправильно")
                                                .setMessage((if(ok)"Ответ верный." else "Ответ неверный.")+"\nБаллы: $points · Правильных: $correct")
                                                .setPositiveButton(if(i+1==questions.size)"Результат" else "Далее"){_,_->showTouchQuestion(i+1)}
                                                .setNegativeButton("Завершить"){_,_->if(group==0)educationKey=""}
                                                .setOnCancelListener{if(group==0)educationKey=""}.show()
                                            educationDialog=feedback
                                        }
                                    }
                                }
                            }
                            .setNegativeButton("Завершить"){_,_->audio.playPoint(null);if(group==0)educationKey=""}
                            .setOnCancelListener{audio.playPoint(null);if(group==0)educationKey=""}
                        if(voice!=null)builder.setNeutralButton("🔊 Повторить озвучку"){_,_->audio.playPoint(voice)}
                        val dialog=builder.create()
                        educationDialog=dialog;dialog.show()
                    }
                    showTouchQuestion(0)
                }
            }
        }
    }
    private fun leaveClassroom(){
        clearEducation()

        api.offlinePlayback=false
        prefetchEpoch.incrementAndGet();prefetchKey="";preparedTour=null;api.pinMedia(emptyList())
        groupEpoch++;groupId=0;renderer.classroomWaiting=false;pollBusy=false;ui.removeCallbacks(classroomPoll);generation.incrementAndGet()
        cardboardRequested=null;lessonKey="";lessonState=null;requestedScene=0;loadedLessonTour=0;classroomLoading=false;viewMotion=null;viewStamp="";inkSignature=""
        renderer.classroomInk.setStrokes(null);stopVoice(true);audio.stop();music.stop()
        tour=null;current=null;index=-1;rotationReady=false;tileStreamer?.stop();tileStreamer=null;overlay.hotspots=emptyList()
        if(renderer.cardboard&&!studentMode)setCardboard(false)
        if(studentMode)renderer.classroomWaiting=true
        interfaceHidden=false;syncViewerInterface();classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE
        updateNavigationButtons()
    }
    private fun applyLesson(data:JSONObject){
        val s=data.optJSONObject("state")
        if(s!=null&&s.optString("status") in listOf("ready","running","paused"))prepareTour(s.optInt("tour"),s.optString("lesson"),s.optJSONArray("scenes")?.optJSONObject(s.optInt("index"))?.optInt("id")?:0)
        if(s==null||s.optString("status") !in listOf("running","paused")){
            clearSceneEducation()
            if(requestedScene!=0||classroomLoading){generation.incrementAndGet();classroomLoading=false;requestedScene=0;rotationReady=false;audio.stop();music.stop();tileStreamer?.stop();tileStreamer=null;renderer.classroomInk.setStrokes(null)}
            lessonState=s;stopVoice(true);cardboardRequested=null;lessonKey="";loadedLessonTour=0;viewStamp="";viewMotion=null;inkSignature=""
            if(s?.optString("status")=="finished"&&s.optBoolean("has_final_quiz",true)&&(s.optString("test_mode","auto")!="manual"||s.optBoolean("quiz_started")))finishEducation(s) else if(educationKey.isNotEmpty())clearEducation()
            // Show a stereo clock while waiting for the next lesson.
            renderer.classroomWaiting=true
            classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE;classroomLabel.text=if(s?.optString("status")=="finished")"Экскурсия завершена" else "Ожидание начала экскурсии…"
            return
        }
        if(educationKey.isNotEmpty())clearEducation()
        lessonState=s
        val key=s.optString("lesson")+":"+s.optInt("tour")
        if(key!=lessonKey){lessonKey=key;cardboardRequested=null;requestedScene=0;loadedLessonTour=0;viewStamp="";viewMotion=null;inkSignature="";stopVoice(true);generation.incrementAndGet();classroomLoading=false}
        val scene=s.optJSONArray("scenes")?.optJSONObject(s.optInt("index"))?:return
        val sceneId=scene.optInt("id");val tourId=s.optInt("tour")
        if(sceneId!=requestedScene&&!classroomLoading){
            renderer.classroomWaiting=true
            requestedScene=sceneId;rotationReady=false;audio.stop();viewStamp="";viewMotion=null;inkSignature="";renderer.classroomInk.setStrokes(null);classroomLoading=true
            val epoch=groupEpoch;val token=generation.incrementAndGet()
            val cached=tour?.takeIf{loadedLessonTour==tourId}?:preparedTour?.takeIf{it.id==tourId}
            classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE;classroomLabel.text="Загрузка панорамы…"
            thread(name="MiniVR-classroom-scene"){
                val result=runCatching{cached?:api.tour(tourId)}
                runOnUiThread{
                    if(epoch!=groupEpoch||token!=generation.get())return@runOnUiThread
                    classroomLoading=false
                    result.onSuccess{loaded->
                        val i=loaded.scenes.indexOfFirst{it.id==sceneId}
                        if(i<0){requestedScene=0;classroomLabel.text="Панорама недоступна";return@onSuccess}
                        tour=loaded;loadedLessonTour=tourId;index=i;displayScene(loaded.scenes[i],token)
                    }.onFailure{requestedScene=0;classroomLabel.text="Ошибка загрузки: "+it.message}
                }
            }
        }
        if(rotationReady&&current?.id==sceneId&&!classroomLoading)applyClassroomSettings()
        val now=data.optLong("now")
        val list=data.optJSONArray("voice")
        if(list!=null)for(i in 0 until list.length()){
            val v=list.optJSONObject(i)?:continue;val id=v.optLong("id")
            if(id>0&&voiceSeen.add(id)&&now-v.optLong("created")<=120000)voiceQueue.add(id)
        }
        pumpVoice()
    }
    private var cardboardRequested:Boolean?=null
    private fun applyClassroomSettings(){
        val s=lessonState?:return
        if(s.optString("status") !in listOf("running","paused"))return
        val scene=s.optJSONArray("scenes")?.optJSONObject(s.optInt("index"))?:return
        if(current?.id!=scene.optInt("id")||!rotationReady)return
        renderer.classroomWaiting=false
        classroomCover.visibility=View.GONE
        syncViewerInterface()
        audio.setPaused((!sceneEducationActive&&!s.optBoolean("audio"))||s.optString("status")!="running"||teacherSpeaking)
        val vr=s.optBoolean("cardboard")
        val previousVr=cardboardRequested
        cardboardRequested=vr
        // A new lesson's default false is not an instruction to leave an existing headset session.
        if(studentMode){
            if(!renderer.cardboard)setCardboard(true)
        }else{
            if(vr && previousVr!=true && !renderer.cardboard)setCardboard(true)
            if(!vr && previousVr==true && renderer.cardboard)setCardboard(false)
        }
        val ink=s.optJSONObject("ink")?.optJSONArray(current!!.id.toString())
        val sig=ink?.toString().orEmpty()
        if(sig!=inkSignature){inkSignature=sig;renderer.classroomInk.setStrokes(ink)}
        val v=s.optJSONObject("view")
        if(v==null){viewStamp="";viewMotion=null}
        else if(v.optString("stamp")!=viewStamp){
            viewStamp=v.optString("stamp")
            val dy=(((v.optDouble("yaw").toFloat()-renderer.yaw+180f)%360f+360f)%360f)-180f
            val dp=v.optDouble("pitch").toFloat()-renderer.pitch
            viewMotion=floatArrayOf(renderer.yaw,renderer.pitch,renderer.fieldOfView,dy,dp,v.optDouble("fov",75.0).toFloat())
            viewStart=android.os.SystemClock.uptimeMillis()
            viewDuration=(450f+6f*kotlin.math.sqrt(dy*dy+dp*dp)).coerceIn(450f,1600f)
        }
    }
    private fun tickClassroomView(now:Long){
        val m=viewMotion?:return
        val t=((now-viewStart).toFloat()/viewDuration).coerceIn(0f,1f);val e=t*t*(3-2*t)
        renderer.yaw=m[0]+m[3]*e;renderer.pitch=m[1]+m[4]*e;renderer.fieldOfView=m[2]+(m[5]-m[2])*e
        if(gyro){baseline=latestGyro;baselineView=Pair(renderer.yaw,renderer.pitch)}
        if(t>=1f)viewMotion=null
    }
    private fun stopVoice(clear:Boolean){
        voiceEpoch++;voiceBusy=false
        voicePlayer?.release();voicePlayer=null;voiceFile?.delete();voiceFile=null
        voiceQueue.clear();if(clear)voiceSeen.clear()
        teacherSpeaking=false;music.duck(guideSpeaking)
    }
    private fun pumpVoice(){
        if(!foreground||groupId==0||voiceBusy||voiceQueue.isEmpty())return
        val id=voiceQueue.removeFirst();val epoch=voiceEpoch;val group=groupId
        voiceBusy=true
        thread(name="MiniVR-teacher-voice"){
            val result=runCatching{student.downloadVoice(group,id,cacheDir)}
            runOnUiThread{
                if(epoch!=voiceEpoch||!foreground||group!=groupId){result.getOrNull()?.delete();return@runOnUiThread}
                result.onSuccess{file->
                    voiceFile=file
                    val player=android.media.MediaPlayer();voicePlayer=player
                    fun done(){
                        if(voicePlayer!==player)return
                        player.release();voicePlayer=null;voiceFile?.delete();voiceFile=null;voiceBusy=false;teacherSpeaking=false
                        music.duck(guideSpeaking);applyClassroomSettings();pumpVoice()
                    }
                    try{
                        player.setDataSource(file.absolutePath)
                        player.setOnPreparedListener{if(voicePlayer===player){teacherSpeaking=true;audio.pause();music.duck(true);runCatching{player.start()}.onFailure{done()}}}
                        player.setOnCompletionListener{done()};player.setOnErrorListener{_,_,_->done();true};player.prepareAsync()
                    }catch(_:Exception){done()}
                }.onFailure{voiceBusy=false;pumpVoice()}
            }
        }
    }

    private fun updateMusicButton() {
        if (!::musicButton.isInitialized) return
        musicButton.text = "♫ Музыка"
        musicButton.isEnabled = music.hasTracks()
        musicButton.alpha = if (music.hasTracks()) 1f else .45f
        musicButton.contentDescription = if (music.isPlayingRequested())
            "Приостановить музыку: " + music.currentTitle()
        else "Включить музыку: " + music.currentTitle()
    }

    private fun notifyUser(message: String) {
        notice.text = message
    }

    private fun loadCatalog() {
        notifyUser("Получение каталога…")
        thread(name = "MiniVR-catalog") {
            try {
                val entries = api.catalog()
                val tracks = runCatching { api.music() }.getOrDefault(emptyList())
                runOnUiThread {
                    catalog = entries
                    music.setTracks(tracks)
                    updateMusicButton()
                    notifyUser("${entries.size} материалов · ${tracks.size} музыкальных треков")
                    showCatalogDialog()
                }
            } catch (error: Exception) {
                runOnUiThread { notifyUser("Ошибка каталога: ${error.message}"); showCatalogDialog() }
            }
        }
    }

    private fun openCatalog() {
        if(groupId!=0)return
        api.offlinePlayback=false
        if (catalog.isEmpty()) loadCatalog() else showCatalogDialog()
    }

    private fun showCatalogDialog() {
        thread(name = "MiniVR-cache-list") {
            val cached = api.cachedPanoramas()
            runOnUiThread {
                if (!isFinishing && !isDestroyed) {
                    cachedPanoramaEntries = cached
                    showCatalogEntries(cached)
                    updateNavigationButtons()
                }
            }
        }
    }

    private fun catalogItems(cached: List<CatalogEntry>): List<NativeMenuDialogs.Item> {
        val entries = catalog.map { item ->
            NativeMenuDialogs.Item(
                item.id, item.title,
                item.description.ifBlank {
                    if (item.isTour) "Интерактивная виртуальная экскурсия" else "Иммерсивный VR-материал"
                },
                if (item.isTour) "TOUR" else item.format.uppercase(),
                if (item.isTour) "tour" else "panorama",
                selectedMaterialId == item.id && selectedMaterialIsTour == item.isTour,
                item.thumbnail,
                item.categoryId,
                item.categoryTitle
            )
        }
        val offline = cached.map { item ->
            NativeMenuDialogs.Item(item.id, item.title, item.description.ifBlank { "Сохранённая панорама" },
                "КЭШ", "cache", false, null)
        }
        return entries + offline
    }

    private fun showCatalogEntries(cached: List<CatalogEntry>) {
        menus.showCatalog(catalogItems(cached), onRefresh = { complete ->
            thread(name = "MiniVR-catalog-refresh") {
                val result = runCatching { api.catalog(requireNetwork = true) }
                val refreshedCache = runCatching { api.cachedPanoramas() }.getOrDefault(cached)
                runOnUiThread {
                    if (isFinishing || isDestroyed) return@runOnUiThread
                    cachedPanoramaEntries = refreshedCache
                    result.onSuccess { catalog = it }
                    updateNavigationButtons()
                    complete(result.map { catalogItems(refreshedCache) })
                }
            }
        }) { item ->
            if (item.group == "tour") openTour(item.id) else openPanorama(item.id, item.group == "cache")
        }
    }

    private fun openPanorama(id: Int, offline: Boolean = false) {
        if(groupId!=0)return
        api.offlinePlayback=false
        val token = generation.incrementAndGet()
        ui.removeCallbacks(nextScene)
        notifyUser("Загрузка панорамы…")
        thread(name = "MiniVR-panorama") {
            try {
                val scene = api.panorama(id, offline)
                runOnUiThread {
                    if (token != generation.get()) return@runOnUiThread
                    tour = null
                    index = -1
                    selectedMaterialId = id
                    selectedMaterialIsTour = false
                    displayScene(scene, token)
                }
            } catch (e: Exception) { showLoadError(token, e) }
        }
    }

    private fun openTour(id: Int, saved:Boolean=false) {
        if(groupId!=0)return
        api.offlinePlayback=saved
        val token = generation.incrementAndGet()
        ui.removeCallbacks(nextScene)
        notifyUser("Загрузка экскурсии…")
        thread(name = "MiniVR-tour") {
            try {
                val loaded = api.tour(id,saved)
                val savedTracks=if(saved)api.music(id) else null
                check(loaded.scenes.isNotEmpty()) { "В экскурсии нет опубликованных сцен" }
                runOnUiThread {
                    if (token != generation.get()) return@runOnUiThread
                    tour = loaded
                    if(savedTracks!=null){music.setTracks(savedTracks);updateMusicButton()}
                    if(!saved)prepareTour(id,"solo:$id",loaded.startSceneId?:0)
                    selectedMaterialId = id
                    selectedMaterialIsTour = true
                    val start = loaded.scenes.indexOfFirst { it.id == loaded.startSceneId }
                    index = if (start < 0) 0 else start
                    displayScene(loaded.scenes[index], token)
                }
            } catch (e: Exception) { showLoadError(token, e) }
        }
    }

    private fun displayScene(scene: SceneEntry, token: Int = generation.incrementAndGet()) {
        clearSceneEducation()
        ui.removeCallbacks(nextScene)
        tileStreamer?.stop()
        tileStreamer = null
        audio.stop()
        rotationReady = false
        rotationDirection = 1
        current = scene
        lastCameraPose=null
        cameraTrackSensorStart=null
        cameraTrackInterrupted=false
        guidedCameraTransition=null
        renderer.native3DObjects.setModels(emptyList())
        guidedIndex = -1
        overlay.hotspots = emptyList()
        val hasStart = scene.startYaw != null && scene.startPitch != null && scene.startFov != null
        renderer.yaw = if (hasStart) scene.startYaw!! else 0f
        renderer.pitch = if (hasStart) scene.startPitch!! else 0f
        renderer.fieldOfView = if (hasStart) scene.startFov!! else 75f
        renderer.motionX = 0f
        renderer.motionY = 0f
        updateNavigationButtons()
        baseline = null
        title.text = scene.title
        notifyUser("Загрузка изображения…")
        thread(name = "MiniVR-image") {
            try {
                var tiles: NativeTileStreamer? = null
                val tiled = scene.tilesManifest.takeIf {
                    !api.offlinePlayback &&
                    scene.projection == "360" && scene.stereo == "mono"
                }
                val bitmap = if (tiled != null) {
                    runCatching {
                        val streamer = NativeTileStreamer(api, renderer, api.tileManifest(tiled))
                        val low = streamer.baseBitmap()
                        tiles = streamer
                        low
                    }.getOrElse { api.bitmap(scene.image) }
                } else api.bitmap(scene.image)
                if (token != generation.get()) { bitmap.recycle(); return@thread }
                val aspect = if (scene.stereo.equals("sbs", true)) bitmap.width / 2f / bitmap.height
                    else if (scene.stereo.equals("tb", true)) bitmap.width * 2f / bitmap.height
                    else bitmap.width.toFloat() / bitmap.height
                val spec = PanoramaFormat(
                    scene.projection, scene.stereo,
                    scene.effects.optBoolean("mirrorHorizontal", false), aspect
                )
                renderer.offerImage(bitmap, spec, NativeSceneEffects.from(scene.effects))
                val nativeModels = scene.objects.mapNotNull { item ->
                    runCatching {
                        val file = api.modelFile(item.url)
                        val mesh = Native3DModelLoader.load(file.readBytes(), item.format)
                        Native3DObjectRenderer.Model(mesh, item.settings)
                    }.onFailure { android.util.Log.w("MiniVR", "3D object skipped: ${item.name}", it) }.getOrNull()
                }
                if (token == generation.get()) renderer.native3DObjects.setModels(nativeModels)
                loadDepthAndMasks(scene, token)
                runOnUiThread {
                    if (token != generation.get()) { tiles?.stop(); return@runOnUiThread }
                    rotationReady = true
                    tileStreamer = tiles
                    tiles?.start()
                    val stops = tour?.hotspots?.filter { it.sceneId == scene.id } ?: emptyList()
                    overlay.hotspots = stops
                    loadSceneEducation(scene,tour?.id?:0)
                    sceneNarrationAvailable=audio.enterScene(scene.audio){
                        onSceneNarrationFinished(token)
                    }
                    if(!sceneNarrationAvailable)armSceneEducation(scene)
                    narrationPaused = false
                    if(groupId!=0){overlay.hotspots=emptyList();applyClassroomSettings()}
                    val trackId = scene.effects.optInt("musicTrackId", 0)
                    if (trackId > 0) music.selectTrack(trackId)
                    updateMusicButton()
                    notice.text = scene.title
                    if (autoplay) scheduleNext(scene)
                }
            } catch (e: Exception) { showLoadError(token, e) }
        }
    }

    private fun loadDepthAndMasks(scene: SceneEntry, token: Int) {
        val settings = scene.effects
        if (scene.projection != "360" || scene.stereo != "mono") return
        thread(name = "MiniVR-environment-masks") {
            runCatching { NativeEffectMasks.from(settings) }.getOrNull()?.let { masks ->
                if (token == generation.get()) renderer.offerEnvironmentMasks(masks)
                else masks.recycle()
            }
        }
        val depth = settings.optString("parallaxDepth").takeIf {
            settings.optBoolean("parallaxEnabled") && it.isNotBlank() && it != "null"
        }
        if (depth != null) thread(name = "MiniVR-depth") {
            runCatching {
                val map = api.bitmap(depth, 2048)
                val fx=NativeSceneEffects.from(settings)
                val raw=IntArray(map.width*map.height)
                map.getPixels(raw,0,map.width,0,0,map.width,map.height)
                val histogram=IntArray(256)
                for(i in raw.indices){raw[i]=(raw[i] ushr 16) and 255;histogram[raw[i]]++}
                val thresholds=NativeDepthShells.thresholds(fx.depthThresholds,fx.depthGroups,fx.skySeparate,histogram)
                val atlas=Bitmap.createBitmap(NativeDepthShells.ownershipAtlas(raw,map.width,map.height,thresholds),map.width,map.height,Bitmap.Config.ARGB_8888)
                if (token == generation.get()) renderer.offerDepth(map,atlas,NativeDepthShells.centers(thresholds),thresholds.size+1) else {map.recycle();atlas.recycle()}
            }
        }
        thread(name = "MiniVR-masks") {
            (NativeSceneEffects.decodeMask(settings, "parallaxWaterMask")
                ?: NativeSceneEffects.polygonMask(settings, "water"))?.let {
                if (token == generation.get()) renderer.offerWaterMask(it) else it.recycle()
            }
            (NativeSceneEffects.decodeMask(settings, "parallaxFoliageMask")
                ?: NativeSceneEffects.polygonMask(settings, "vegetation"))?.let {
                if (token == generation.get()) renderer.offerFoliageMask(it) else it.recycle()
            }
        }
    }

    private fun showLoadError(token: Int, error: Exception) {
        if(groupId!=0&&token==generation.get())runOnUiThread{if(token==generation.get()){requestedScene=0;rotationReady=false;classroomLabel.text="Ошибка загрузки панорамы: "+error.message;classroomCover.visibility=if(renderer.cardboard)View.GONE else View.VISIBLE}}
        runOnUiThread {
            if (token == generation.get()) notifyUser("Ошибка: ${error.message}")
        }
    }

    private fun indexLabel(): String {
        val t = tour ?: return "Панорама"
        return "Сцена ${index + 1} из ${t.scenes.size}"
    }

    private fun standaloneNavigationEntries(): List<CatalogEntry> {
        val published = catalog.filter { !it.isTour }
        val cached = cachedPanoramaEntries
        val selected = selectedMaterialId
        // Keep the server's catalogue order for published panoramas. If the
        // current item exists only in the offline cache, browse that cache list.
        if (selected != null && published.any { it.id == selected }) return published
        if (selected != null && cached.any { it.id == selected }) return cached
        return published.ifEmpty { cached }
    }

    private fun updateNavigationButtons() {
        if (!::previousButton.isInitialized) return
        val scenes = tour?.scenes
        val standalone = if (scenes == null) standaloneNavigationEntries() else emptyList()
        val size = if (groupId != 0) 0 else scenes?.size ?: standalone.size
        val position = when {
            groupId != 0 -> -1
            scenes != null -> index
            else -> standalone.indexOfFirst { it.id == selectedMaterialId }
        }
        previousButton.isEnabled = size > 0 && position > 0
        nextButton.isEnabled = size > 0 && position >= 0 && position < size - 1
        scenesButton.isEnabled = groupId == 0 && (scenes?.isNotEmpty() ?: standalone.isNotEmpty())
        previousButton.alpha = if (previousButton.isEnabled) 1f else .4f
        nextButton.alpha = if (nextButton.isEnabled) 1f else .4f
        scenesButton.alpha = if (scenesButton.isEnabled) 1f else .4f
        scenesButton.text = when {
            scenes != null && size > 0 -> "▦ ${position + 1}/$size"
            standalone.isNotEmpty() && position >= 0 -> "▦ ${position + 1}/$size"
            else -> "▦ Каталог"
        }
        syncCardboardNavigation()
    }

    private fun syncCardboardNavigation() {
        if (!::vrPreviousButton.isInitialized || !::vrNextButton.isInitialized) return
        val items = if (groupId == 0 && tour == null) standaloneNavigationEntries() else emptyList()
        val position = items.indexOfFirst { it.id == selectedMaterialId }
        val visible = renderer.cardboard && !interfaceHidden && items.size > 1 && position >= 0
        vrPreviousButton.visibility = if (visible && position > 0) View.VISIBLE else View.GONE
        vrNextButton.visibility = if (visible && position < items.lastIndex) View.VISIBLE else View.GONE
    }

    private fun depthAvailable(): Boolean {
        val scene = current ?: return false
        return scene.projection == "360" && scene.stereo == "mono" &&
            scene.effects.optBoolean("parallaxEnabled") &&
            scene.effects.optString("parallaxDepth").let { it.isNotBlank() && it != "null" }
    }

    private fun openControls() {
        fun option(title: String, detail: String, icon: String, section: String,
                   enabled: () -> Boolean = { true }, active: () -> Boolean = { false },
                   close: Boolean = false, toggle: Boolean = false,
                   tap: () -> Unit) = NativeMenuDialogs.Control(
            title, detail, icon, section, enabled, active, close, tap, toggle)

        menus.showControls(listOf(
            option("Режим учащегося",if(studentMode)"При запуске сразу открывается Cardboard" else "Обычный запуск приложения","VR","Подключение",
                active={studentMode},toggle=true){setStudentMode(!studentMode)},
            option("Сервер MiniVR",serverBase,"⚙","Подключение",close=true){serverSettings()},
            option("Скачанные экскурсии", "Офлайн-библиотека", "↓", "Хранилище", enabled={groupId==0},close=true) { showOfflineTours() },
            option("Скачать экскурсию", "Сохранить все материалы", "↓", "Хранилище", enabled={groupId==0&&tour!=null&&!api.offlinePlayback},close=true) { tour?.let{downloadOffline(it.id)} },
            option("Кэш материалов", "Лимит и очистка", "↓", "Хранилище", close=true) { cacheSettings() },
            option("Гироскоп / GYRO", orientationHint(), "◉", "Просмотр",
                active = { gyro }, toggle = true) { setGyro(!gyro) },
            option("Датчики устройства", "Диагностика ориентации", "i", "Просмотр") {
                android.app.AlertDialog.Builder(this).setTitle("Датчики ориентации")
                    .setMessage(sensorInfo() + "\n\nАктивный режим: " + (if (gyro) orientationSource else "выключен"))
                    .setPositiveButton("OK", null).show()
            },
            option("Качество графики",qualityLabel(),"HD","Просмотр",close=true){showGraphicsQuality()},
            option("Карта глубины (Ray Marching)",cardboardDepthLabel(),"3D","Просмотр",close=true){showCardboardDepth()},
            option("Графические эффекты", "Вода, частицы, освещение", "FX", "Просмотр",
                active = { renderer.effectsEnabled }, toggle = true) {
                renderer.effectsEnabled = !renderer.effectsEnabled
            },
            option("VR-очки", headsetProfiles.active().name, "⚙", "Просмотр", close = true) { showHeadsetProfiles() },
            option("Cardboard VR / SBS", "Два изображения для гарнитуры", "▣", "Просмотр",
                enabled = { current != null && rotationReady }, active = { renderer.cardboard }, close = true, toggle = true) {
                setCardboard(!renderer.cardboard)
            },
            option("Приблизить", "Уменьшить угол обзора", "+", "Просмотр") {
                renderer.fieldOfView = (renderer.fieldOfView - 8).coerceAtLeast(35f)
            },
            option("Отдалить", "Увеличить угол обзора", "−", "Просмотр") {
                renderer.fieldOfView = (renderer.fieldOfView + 8).coerceAtMost(100f)
            },
            option("Вернуть направление", "Сбросить поворот камеры", "⟳", "Просмотр") {
                resetView()
            },
            option("Аудиогид", "Приостановить или продолжить речь", "🎙", "Звук",
                enabled = { groupId==0 && current != null }, active = { !narrationPaused }, toggle = true) {
                narrationPaused = audio.togglePause()
            },
            option("Музыка", "Воспроизведение / пауза", "♫", "Звук",
                enabled = { music.hasTracks() }, active = { music.isPlayingRequested() }, toggle = true) {
                music.toggle()
                updateMusicButton()
            },
            option("Предыдущий трек", "Переключить музыку назад", "◀", "Звук",
                enabled = { music.hasTracks() }) {
                music.skip(-1)?.let { Toast.makeText(this, it, Toast.LENGTH_SHORT).show() }
                updateMusicButton()
            },
            option("Следующий трек", "Переключить музыку вперёд", "▶", "Звук",
                enabled = { music.hasTracks() }) {
                music.skip(1)?.let { Toast.makeText(this, it, Toast.LENGTH_SHORT).show() }
                updateMusicButton()
            },
            option("Список сцен", "Открыть маршрут экскурсии", "▦", "Экскурсия",
                enabled = { tour != null }, close = true) {
                openScenes()
            },
            option("Точки рассказа", "Выбрать комментарий и прослушать", "◎", "Экскурсия",
                enabled = { (current?.guidedPoints?.length() ?: 0) > 0 }, close = true) {
                openGuidedPoints()
            },
            option("Описание", "Информация о панораме", "ⓘ", "Экскурсия",
                enabled = { current != null }, close = true) {
                showDescription()
            },
            option("Итоговый тест", "Пройти вопросы по экскурсии", "✓", "Обучение",
                enabled = { groupId==0 && tour!=null && !api.offlinePlayback }, close = true) {
                startStandaloneEducation(force=true)
            },
            option("Автомаршрут", "Автоматическая смена сцен", "↻", "Экскурсия",
                enabled = { groupId==0 && tour != null }, active = { autoplay }, toggle = true) {
                autoplay = !autoplay
                ui.removeCallbacks(nextScene)
                if (autoplay) current?.let { scheduleNext(it) }
            }
        ))
    }

    private fun scheduleNext(scene: SceneEntry) {
        if(groupId!=0||sceneEducationActive)return
        if(renderer.cardboard&&sceneNarrationAvailable)return
        val seconds = (scene.durationSeconds ?: scene.effects.optInt("tourDuration", 30))
        if (seconds > 0 && tour != null)
            ui.postDelayed(nextScene, seconds.coerceIn(1, 3600) * 1000L)
    }

    private fun moveScene(direction: Int) {
        if(groupId!=0||sceneEducationActive)return
        val activeTour = tour
        if (activeTour == null) {
            val panoramas = standaloneNavigationEntries()
            val position = panoramas.indexOfFirst { it.id == selectedMaterialId }
            val target = position + direction
            if (target in panoramas.indices) {
                val item = panoramas[target]
                val cachedOnly = catalog.none { !it.isTour && it.id == item.id }
                openPanorama(item.id, cachedOnly)
            } else {
                Toast.makeText(this, if(direction > 0) "Конец каталога" else "Начало каталога", Toast.LENGTH_SHORT).show()
            }
            return
        }
        val scenes = activeTour.scenes
        val next = index + direction
        if (next in scenes.indices) {
            index = next
            displayScene(scenes[next])
        } else if(direction>0) {
            if(soloQuizCompletedTour!=activeTour.id)startStandaloneEducation() else Toast.makeText(this,"Конец маршрута · тест уже пройден",Toast.LENGTH_SHORT).show()
        } else Toast.makeText(this, "Начало маршрута", Toast.LENGTH_SHORT).show()
    }

    private fun openScenes() {
        if(groupId!=0)return
        val t = tour ?: return
        val items = t.scenes.mapIndexed { i, scene ->
            NativeMenuDialogs.Item(i, scene.title,
                "Сцена ${i + 1} из ${t.scenes.size}",
                "%02d".format(i + 1), group = "scene", selected = i == index,
                thumbnail = scene.preview)
        }
        menus.showList("Сцены экскурсии", t.title, items,
            footerText = if (autoplay) "⏸ Отключить автомаршрут" else "▶ Включить автомаршрут",
            onFooter = {
                autoplay = !autoplay
                ui.removeCallbacks(nextScene)
                if (autoplay) current?.let { scheduleNext(it) }
                if (autoplay) "⏸ Отключить автомаршрут" else "▶ Включить автомаршрут"
            }) { selected ->
                index = selected.id
                displayScene(t.scenes[index])
            }
    }

    private fun onHotspot(h: HotspotEntry) {
        if(groupId!=0)return
        when (h.type) {
            "scene" -> {
                val t = tour ?: return
                val destination = t.scenes.indexOfFirst { it.id == h.targetSceneId }
                if (destination >= 0) { index = destination; displayScene(t.scenes[destination]) }
            }
            "image" -> {
                val target = h.content ?: return
                if (h.imageStereo.equals("sbs", true) || h.imageStereo.equals("tb", true)) {
                    NativeStereoPhotoDialog(this, api).show(target, h.imageStereo, h.label)
                    return
                }
                menus.showImage(h.label) { view, dialog ->
                    thread(name = "MiniVR-hotspot-image") {
                        try {
                            val bmp = api.bitmap(target)
                            runOnUiThread {
                                if (dialog.isShowing) view.setImageBitmap(bmp) else bmp.recycle()
                            }
                        } catch (e: Exception) {
                            runOnUiThread { Toast.makeText(this, e.message, Toast.LENGTH_SHORT).show() }
                        }
                    }
                }
            }
            else -> menus.showInfo(h.label, h.content.orEmpty(), "MINIVR / ТОЧКА ИНТЕРЕСА")
        }
    }

    private fun openGuidedPoints() {
        if(groupId!=0)return
        val scene = current ?: return
        val points = scene.guidedPoints
        if (points.length() == 0) {
            Toast.makeText(this, "В этой сцене нет точек рассказа", Toast.LENGTH_SHORT).show()
            return
        }
        val items = (0 until points.length()).map { i ->
            val point = points.getJSONObject(i)
            NativeMenuDialogs.Item(i,
                point.optString("title", "Точка рассказа"),
                "Аудиоточка ${i + 1} из ${points.length()}",
                "%02d".format(i + 1), group = "point", selected = i == guidedIndex)
        }
        menus.showList("Точки рассказа", current?.title.orEmpty(), items) { selected ->
            showGuidedPoint(selected.id)
        }
    }

    private fun showMusicPlayer() {
        val tracks=music.playlist()
        val choices=listOf(if(music.isPlayingRequested()) "Пауза" else "Воспроизвести","Предыдущий трек","Следующий трек")+tracks.map { it.title + if(it.artist.isBlank()) "" else " · "+it.artist }
        android.app.AlertDialog.Builder(this).setTitle("Музыка · "+music.currentTitle())
            .setItems(choices.toTypedArray()) { _, i ->
                when(i){0->music.toggle();1->music.skip(-1);2->music.skip(1);else->music.playTrack(tracks[i-3].id)}
                updateMusicButton()
            }.setNegativeButton("Закрыть",null).show()
    }

    private fun showDescription() {
        val scene = current ?: return
        val message = scene.description.ifBlank { "Описание для этой панорамы не задано" }
        menus.showInfo(scene.title, message, "MINIVR / ОПИСАНИЕ")
    }

    private fun showGuidedPoint(i: Int) {
        val points = current?.guidedPoints ?: return
        if (i !in 0 until points.length()) return
        val point: JSONObject = points.getJSONObject(i)
        guidedIndex = i
        animateGuidedCamera(
            point.optDouble("yaw", 0.0).toFloat(),
            point.optDouble("pitch", 0.0).toFloat()
        )
        val pointAudio = point.optString("audio").takeIf { it.isNotBlank() && it != "null" }
        audio.playPoint(pointAudio)
        menus.showInfo(point.optString("title", "Точка ${i + 1}"),
            point.optString("text", ""), "MINIVR / АУДИОТОЧКА ${i + 1}",
            nextLabel = if (i == points.length() - 1) null else "СЛЕДУЮЩАЯ →",
            onNext = if (i + 1 < points.length()) ({ showGuidedPoint(i + 1) }) else null)
    }

    private fun resetView() {
        guidedCameraTransition=null
        renderer.yaw = 0f; renderer.pitch = 0f
        renderer.motionX = 0f; renderer.motionY = 0f
        baseline = null
        latestGyro = null
        baselineView = Pair(0f, 0f)
    }

    private fun qualityLabel()=arrayOf("Низкое","Среднее","Высокое")[renderer.quality.coerceIn(0,2)]

    private fun applyRenderResolution(){
        if(!::surface.isInitialized)return
        val scale=when(renderer.quality){0->.55f;1->.75f;else->1f}
        if(scale==1f){surface.holder.setSizeFromLayout();return}
        if(surface.width>0&&surface.height>0)surface.holder.setFixedSize(
            (surface.width*scale).toInt().coerceAtLeast(1),
            (surface.height*scale).toInt().coerceAtLeast(1))
    }

    private fun showGraphicsQuality(){
        val labels=arrayOf("Низкое — старые телефоны (55% разрешения, без тяжёлых эффектов)","Среднее — 75% разрешения, эффекты и параллакс","Высокое — исходное качество, все эффекты и HD-тайлы")
        android.app.AlertDialog.Builder(this).setTitle("Качество графики")
            .setSingleChoiceItems(labels,renderer.quality){dialog,which->
                renderer.quality=which
                qualityPrefs.edit().putInt("level",which).apply()
                applyRenderResolution()
                surface.requestRender()
                dialog.dismiss()
                Toast.makeText(this,"Качество: "+qualityLabel(),Toast.LENGTH_SHORT).show()
            }.setNegativeButton("Отмена",null).show()
    }

    private fun cardboardDepthLabel()=if(renderer.depthEnabled)"Включено · Ray Marching" else "Выключено"
    private fun showCardboardControls(){
        val entries=mutableListOf("Объём: "+cardboardDepthLabel(),"Оптика: "+headsetProfiles.active().name)
        if(groupId==0&&tour!=null&&!api.offlinePlayback)entries.add("Итоговый тест")
        android.app.AlertDialog.Builder(this).setTitle("Cardboard VR")
            .setItems(entries.toTypedArray()){_,i->
                when(i){0->showCardboardDepth();1->showHeadsetProfiles();else->startStandaloneEducation(force=true)}
            }.setNegativeButton("Закрыть",null).show()
    }
    private fun showCardboardDepth(){
        val content=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL;setPadding(dp(18),dp(8),dp(18),dp(8))}
        val enabled=android.widget.CheckBox(this).apply{text="Включить объём по карте глубины";isChecked=renderer.depthEnabled}
        content.addView(enabled)
        val info=TextView(this).apply{text=when{
            !renderer.cardboardRaySupported->"GPU: Ray Marching недоступен, используется совместимый режим."
            !renderer.cardboardHasDepth->"Для объёма нужна загруженная карта глубины моно-панорамы 360°."
            else->"Карта глубины загружена. Начните с низкого качества и небольшой силы."
        }}
        content.addView(info)
        fun slider(label:String,max:Int,value:Int,min:Int=0,onChange:(Int)->Unit){
            val caption=TextView(this);caption.text="$label: ${value+min}";content.addView(caption)
            content.addView(android.widget.SeekBar(this).apply{
                this.max=max;progress=value
                setOnSeekBarChangeListener(object:android.widget.SeekBar.OnSeekBarChangeListener{
                    override fun onStartTrackingTouch(bar:android.widget.SeekBar){}
                    override fun onStopTrackingTouch(bar:android.widget.SeekBar){}
                    override fun onProgressChanged(bar:android.widget.SeekBar,p:Int,fromUser:Boolean){caption.text="$label: ${p+min}";onChange(p)}
                })
            })
        }
        fun persist(){stereoPrefs.edit().putBoolean("enabled",renderer.depthEnabled).putInt("steps",renderer.cardboardRaySteps).putFloat("strength",renderer.cardboardStereoStrength).apply();surface.requestRender()}
        enabled.setOnCheckedChangeListener{_,checked->renderer.depthEnabled=checked;persist()}
        slider("Качество (шаги)",24,renderer.cardboardRaySteps-8,8){renderer.cardboardRaySteps=it+8;persist()}
        slider("Сила объёма, %",150,(renderer.cardboardStereoStrength*100).toInt()){renderer.cardboardStereoStrength=it/100f;persist()}
        val scroll=android.widget.ScrollView(this).apply{addView(content)}
        android.app.AlertDialog.Builder(this).setTitle("Карта глубины (Ray Marching)").setView(scroll).setPositiveButton("Готово",null).show()
    }

    private fun showHeadsetProfiles() {
        val saved=headsetProfiles.all()
        val options=listOf("Shinecon — выбрать модель","Сканировать QR-код","Вставить ссылку QR","Ручная настройка","Без коррекции")+saved.map{it.name}
        android.app.AlertDialog.Builder(this).setTitle("VR-очки").setItems(options.toTypedArray()){_,i->
            when(i){
                0 -> showShineconProfiles()
                1 -> openQrScanner()
                2 -> {val edit=android.widget.EditText(this);edit.hint="https://…?p=…"
                    android.app.AlertDialog.Builder(this).setTitle("Ссылка Cardboard").setView(edit)
                        .setPositiveButton("Импорт"){_,_->importHeadset(edit.text.toString())}.setNegativeButton("Отмена",null).show()}
                3 -> editHeadset(headsetProfiles.active())
                4 -> applyHeadset(CardboardProfile())
                else -> applyHeadset(saved[i-5])
            }
        }.setNegativeButton("Закрыть",null).show()
    }

    private fun showShineconProfiles(){
        val saved=headsetProfiles.all().associateBy{it.name}
        val presets=ShineconProfiles.all.map{saved[it.name]?:it}
        android.app.AlertDialog.Builder(this).setTitle("Shinecon — модель очков")
            .setItems(presets.map{it.name}.toTypedArray()){_,i->
                val p=presets[i]
                android.app.AlertDialog.Builder(this).setTitle(p.name)
                    .setMessage("Начальный профиль, не заводская калибровка. Проверьте совмещение изображений и при необходимости настройте линзы под свой телефон.")
                    .setPositiveButton("Выбрать"){_,_->applyHeadset(p)}
                    .setNeutralButton("Настроить"){_,_->editHeadset(p)}
                    .setNegativeButton("Отмена",null).show()
            }.setNegativeButton("Назад"){_,_->showHeadsetProfiles()}.show()
    }

    private fun applyHeadset(p:CardboardProfile){
        headsetProfiles.select(p);renderer.cardboardProfile=p;surface.requestRender()
        Toast.makeText(this,p.name+(if(p.physical)" · оптика включена" else " · без физической коррекции"),Toast.LENGTH_SHORT).show()
    }

    private fun openQrScanner(){
        try{
            startActivityForResult(android.content.Intent(this,CardboardQrActivity::class.java),742)
        }catch(error:Exception){
            android.util.Log.e("MiniVR","QR launch",error)
            Toast.makeText(this,"Не удалось запустить сканер. Вставьте ссылку QR вручную.",Toast.LENGTH_LONG).show()
        }
    }
    @Deprecated("Scanner result")
    override fun onActivityResult(requestCode:Int,resultCode:Int,data:android.content.Intent?) {
        super.onActivityResult(requestCode,resultCode,data)
        if(requestCode==742&&resultCode==RESULT_OK)data?.getStringExtra(CardboardQrActivity.RESULT_QR)?.let{importHeadset(it)}
    }

    private fun importHeadset(raw:String) {
        // Resolve only known Cardboard short-link hosts, never arbitrary scanned URLs.
        thread(name="Cardboard-QR"){
            val result=runCatching {
                var url=raw.trim()
                if(url.startsWith("wwgc.page.link/"))url="https://"+url
                if(android.net.Uri.parse(url).host?.endsWith(".page.link")==true)error("Ссылка Google устарела. Выберите модель в разделе Shinecon или настройте оптику вручную.")
                repeat(5){
                    val uri=android.net.Uri.parse(url)
                    if(uri.getQueryParameter("p")!=null)return@runCatching CardboardProfile.parseQr(url)
                    require(uri.scheme=="https"&&uri.host in listOf("goo.gl","g.co","google.com","www.google.com","arvr.google.com")){"Нужна ссылка Cardboard"}
                    val connection=java.net.URL(url).openConnection() as java.net.HttpURLConnection
                    try{connection.instanceFollowRedirects=false;connection.connectTimeout=5000;connection.readTimeout=5000
                        require(connection.responseCode in 300..399){"Короткая ссылка недоступна"}
                        val location=connection.getHeaderField("Location")?:error("Нет адреса профиля")
                        url=java.net.URL(java.net.URL(url),location).toString()
                    }finally{connection.disconnect()}
                }
                CardboardProfile.parseQr(url)
            }
            runOnUiThread{if(!isFinishing&&!isDestroyed)result.onSuccess{editHeadset(it)}.onFailure{Toast.makeText(this,it.message?:"Неверный QR",Toast.LENGTH_LONG).show()}}
        }
    }

    private fun editHeadset(p:CardboardProfile) {
        val content=LinearLayout(this).apply{orientation=LinearLayout.VERTICAL;setPadding(dp(18),dp(8),dp(18),dp(8))}
        val name=android.widget.EditText(this).apply{setText(if(p.name=="Без коррекции")"Мои очки" else p.name);hint="Название профиля"}
        content.addView(name)
        fun field(label:String,value:Float):android.widget.EditText {
            content.addView(TextView(this).apply{text=label})
            return android.widget.EditText(this).apply{inputType=android.text.InputType.TYPE_CLASS_NUMBER or android.text.InputType.TYPE_NUMBER_FLAG_DECIMAL or android.text.InputType.TYPE_NUMBER_FLAG_SIGNED;setText(value.toString());content.addView(this)}
        }
        val lens=field("Межлинзовое расстояние, мм",p.lensMm)
        val distance=field("Экран — линзы, мм",p.screenMm)
        val fov=field("Вертикальный угол обзора, °",p.fov)
        val k1=field("Дисторсия K1",p.k1)
        val k2=field("Дисторсия K2",p.k2)
        val scale=field("Масштаб",p.scale)
        val sx=field("Смещение центров X (доля половины экрана)",p.shiftX)
        val sy=field("Смещение Y (доля экрана)",p.shiftY)
        val physical=android.widget.CheckBox(this).apply{text="Учитывать физический размер экрана";isChecked=p.physical};content.addView(physical)
        val scroll=android.widget.ScrollView(this).apply{addView(content)}
        val dialog=android.app.AlertDialog.Builder(this).setTitle("Настройка оптики").setView(scroll).setPositiveButton("Сохранить",null).setNegativeButton("Отмена",null).create()
        dialog.setOnShowListener{dialog.getButton(android.app.AlertDialog.BUTTON_POSITIVE).setOnClickListener{
            fun read(e:android.widget.EditText,min:Float,max:Float):Float {
                val v=e.text.toString().replace(',','.').toFloatOrNull()?:error("Введите число")
                require(v in min..max){"Число вне диапазона "+min+"…"+max};return v
            }
            runCatching {
                val label=name.text.toString().trim().take(100);require(label.isNotBlank()&&label!="Без коррекции")
                CardboardProfile(label,read(lens,35f,95f),read(distance,15f,100f),read(fov,40f,150f),
                    read(k1,-10f,10f),read(k2,-10f,10f),read(scale,.5f,1.5f),read(sx,-.3f,.3f),read(sy,-.3f,.3f),physical.isChecked)
            }.onSuccess{headsetProfiles.save(it);applyHeadset(it);dialog.dismiss()}
             .onFailure{Toast.makeText(this,it.message?:"Проверьте параметры",Toast.LENGTH_LONG).show()}
        }}
        dialog.show()
    }

    private fun updateBatteryWarning(percent:Int?=batteryPercent){
        batteryPercent=percent
        if(!::batteryWarning.isInitialized)return
        val low=percent!=null&&percent<10
        batteryWarning.text=if(low)"${percent}%" else ""
        batteryWarning.visibility=if(renderer.cardboard&&low)View.VISIBLE else View.GONE
    }

    private fun syncViewerInterface(){
        val vr=renderer.cardboard
        val classroom=groupId!=0
        val hide=if(classroom)lessonState?.optBoolean("hide")==true else interfaceHidden
        topBar.visibility=if(vr||hide)View.GONE else View.VISIBLE
        bottomBar.visibility=if(vr||hide)View.GONE else View.VISIBLE
        exitVr.visibility=if(vr)View.VISIBLE else View.GONE
        vrOpticsButton.visibility=if(vr&&!hide&&!classroom)View.VISIBLE else View.GONE
        interfaceToggle.visibility=if(classroom||vr)View.GONE else View.VISIBLE
        interfaceToggle.text=if(interfaceHidden)"☰" else "−"
        interfaceToggle.contentDescription=if(interfaceHidden)"Показать интерфейс" else "Скрыть интерфейс"
        syncCardboardNavigation()
        syncSceneEducationButton()
        syncStudentModeButton()
        updateBatteryWarning()
    }

    private fun setCardboard(active: Boolean) {
        if(active&&current==null&&!studentMode){
            Toast.makeText(this,"Сначала откройте панораму",Toast.LENGTH_SHORT).show()
            return
        }
        if(active&&current==null)renderer.classroomWaiting=true
        renderer.cardboardProfile=headsetProfiles.active()
        val dm=android.util.DisplayMetrics();windowManager.defaultDisplay.getRealMetrics(dm)
        val xdpi=dm.xdpi.takeIf{it.isFinite()&&it>0f}?:dm.densityDpi.toFloat().coerceAtLeast(1f)
        val ydpi=dm.ydpi.takeIf{it.isFinite()&&it>0f}?:dm.densityDpi.toFloat().coerceAtLeast(1f)
        val a=dm.widthPixels/xdpi*25.4f;val b=dm.heightPixels/ydpi*25.4f
        renderer.screenWidthMm=maxOf(a,b);renderer.screenHeightMm=minOf(a,b)
        renderer.cardboard = active
        // Enter Cardboard with the camera looking straight ahead. The next
        // sensor sample becomes the new gyro baseline, so the current phone
        // orientation is treated as the user's forward direction.
        if(active) resetView()
        if(groupId!=0){
            val waiting=lessonState?.optString("status") !in listOf("running","paused") || !rotationReady || classroomLoading
            renderer.classroomWaiting=waiting
            classroomCover.visibility=if(!active&&waiting)View.VISIBLE else View.GONE
        }else if(active&&studentMode){
            renderer.classroomWaiting=true
        }
        touchingPanorama=false
        if(active){renderer.motionX=0f;renderer.motionY=0f}
        window.decorView.systemUiVisibility=if(active)
            (View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY)
            else 0
        surface.requestRender()
        requestedOrientation = if (active) ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
            else ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        syncViewerInterface()
        if (active && !gyro) setGyro(true)
        if(active)maybeStartSceneEducation()
        syncSceneEducationButton()
        overlay.visibility=if(active) View.GONE else View.VISIBLE
        overlay.invalidate()
        // If the user leaves Cardboard during a quiz, continue the same test
        // in the native touch UI instead of leaving an invisible OpenGL page.
        if(!active&&sceneEducationActive&&educationKey.isEmpty())dismissSceneEducation()
        if(!active&&renderer.education.page!=null&&educationKey.isNotEmpty()){
            val standalone=groupId==0
            val state=lessonState
            clearEducation()
            if(standalone)startStandaloneEducation(force=true) else state?.let{finishEducation(it)}
        }else if(!active&&renderer.education.page!=null&&educationKey.isEmpty()){
            renderer.education.page=null
            surface.requestRender()
            syncSceneEducationButton()
        }
    }

    private fun setGyro(active: Boolean) {
        sensors.unregisterListener(this)
        gyro = false
        gyroSensor = null
        tiltOnly = false
        baseline = null
        latestGyro = null
        gravitySample = null
        magneticSample = null
        orientationSource = ""
        renderer.gyroTracking = false
        if (!active) return
        renderer.motionX = 0f
        renderer.motionY = 0f
        for (type in rotationTypes) {
            val sensor = sensors.getDefaultSensor(type) ?: continue
            if (runCatching { sensors.registerListener(this, sensor, SensorManager.SENSOR_DELAY_FASTEST, 0) }.getOrDefault(false)) {
                gyroSensor = sensor
                orientationSource = sensor.name
                gyro = true
                break
            }
        }
        if (!gyro) {
            val accelerometer = sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
            val magnetometer = sensors.getDefaultSensor(Sensor.TYPE_MAGNETIC_FIELD)
            if (accelerometer != null && runCatching { sensors.registerListener(this, accelerometer, SensorManager.SENSOR_DELAY_FASTEST, 0) }.getOrDefault(false)) {
                gyroSensor = accelerometer
                val magnetic = magnetometer != null && runCatching { sensors.registerListener(this, magnetometer, SensorManager.SENSOR_DELAY_FASTEST, 0) }.getOrDefault(false)
                tiltOnly = !magnetic
                orientationSource = if (magnetic) "Акселерометр + магнитометр" else "Только наклоны; горизонтально — пальцем"
                gyro = true
            }
        }
        renderer.gyroTracking = gyro
        Toast.makeText(this, if (gyro) "GYRO: $orientationSource" else "Нет доступных датчиков ориентации", Toast.LENGTH_LONG).show()
    }

    override fun onSensorChanged(event: SensorEvent) {
        if (!gyro) return
        val sample: NativeViewOrientation.GyroAngles
        if (rotationTypes.any { it == gyroSensor?.type }) {
            if (event.sensor.type != gyroSensor?.type) return
            val matrix = FloatArray(9)
            SensorManager.getRotationMatrixFromVector(matrix, event.values)
            sample = NativeViewOrientation.fromRotationMatrix(matrix) ?: return
        } else {
            when(event.sensor.type) {
                Sensor.TYPE_ACCELEROMETER -> {
                    if(event.values.size < 3) return
                    val old = gravitySample
                    gravitySample = FloatArray(3) { i -> if(old == null) event.values[i] else old[i] * .25f + event.values[i] * .75f }
                }
                Sensor.TYPE_MAGNETIC_FIELD -> magneticSample = event.values.copyOf()
                else -> return
            }
            val gravity = gravitySample ?: return
            if (tiltOnly) {
                val horizontal = kotlin.math.hypot(gravity[0].toDouble(), gravity[1].toDouble())
                val elevation = Math.toDegrees(kotlin.math.atan2(-gravity[2].toDouble(), horizontal)).toFloat()
                if (!elevation.isFinite() || horizontal + kotlin.math.abs(gravity[2]) < .1) return
                sample = NativeViewOrientation.GyroAngles(0f, elevation)
            } else {
                val magnetic = magneticSample ?: return
                val matrix = FloatArray(9)
                if (!SensorManager.getRotationMatrix(matrix, null, gravity, magnetic)) return
                sample = NativeViewOrientation.fromRotationMatrix(matrix) ?: return
            }
        }
        // Rotation vectors are already fused by Android. Do not add camera inertia.
        val direction = sample
        val previous = latestGyro
        latestGyro = direction
        val trackStart=cameraTrackSensorStart
        if(trackStart!=null&&!cameraTrackInterrupted&&audio.sceneTime()!=null){
            val movement=NativeViewOrientation.relativeView(trackStart,direction)
            if(kotlin.math.abs(movement.yaw)>3f||kotlin.math.abs(movement.pitch)>3f){
                cameraTrackInterrupted=true
                cameraTrackSensorStart=null
                lastCameraPose=null
            }
        }
        val first = baseline
        if (first == null) {
            baseline = direction
            baselineView = Pair(renderer.yaw, renderer.pitch)
        } else {
            val delta = NativeViewOrientation.relativeView(first, direction)
            val targetYaw=if(!tiltOnly)baselineView.first+delta.yaw else renderer.yaw
            val targetPitch=(baselineView.second+delta.pitch).coerceIn(-89f,89f)
            val limited=limitSeamMovement(targetYaw,targetPitch)
            renderer.yaw=limited.yaw
            renderer.pitch=limited.pitch
            // Small artistic depth offset in ordinary viewing only; never filter orientation.
            if (!renderer.cardboard && previous != null) {
                val step = NativeViewOrientation.relativeView(previous, direction)
                if (!tiltOnly) renderer.motionX = (renderer.motionX - step.yaw * .012f).coerceIn(-.45f, .45f)
                renderer.motionY = (renderer.motionY + step.pitch * .012f).coerceIn(-.45f, .45f)
            }
        }
    }
    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}
    override fun onPause() {
        if(batteryReceiverRegistered){runCatching{unregisterReceiver(batteryReceiver)};batteryReceiverRegistered=false}
        foreground=false;ui.removeCallbacks(classroomPoll);ui.removeCallbacks(retryStudentGroups);stopVoice(false)
        renderer.education.resetDwell()
        ui.removeCallbacks(nextScene)
        ui.removeCallbacks(sceneEducationTimer)
        ui.removeCallbacks(rotationTick)
        touchingPanorama = false
        sensors.unregisterListener(this)
        audio.pause()
        narrationPaused = true
        music.pause()
        tileStreamer?.setPaused(true)
        surface.onPause()
        super.onPause()
    }
    override fun onResume() {
        super.onResume()
        if(!batteryReceiverRegistered){
            runCatching{registerReceiver(batteryReceiver,IntentFilter(Intent.ACTION_BATTERY_CHANGED))}
                .onSuccess{batteryReceiverRegistered=true;it?.let{intent->batteryReceiver.onReceive(this,intent)}}
        }
        foreground=true
        if(studentMode){
            if(!renderer.cardboard)startStudentMode()
            else if(signedIn&&groupId==0&&!student.localMode)loadStudentGroupsForStartup()
        }else if(student.localMode&&localRetry&&groupId==0&&!localConnecting)ui.post(retryLocal)
        if(groupId!=0){ui.removeCallbacks(classroomPoll);ui.post(classroomPoll)}
        music.resume()
        updateMusicButton()
        surface.onResume()
        rotationClock = android.os.SystemClock.uptimeMillis()
        ui.removeCallbacks(rotationTick)
        ui.post(rotationTick)
        if(rotationReady&&sceneEducationDeadline>0&&!sceneEducationDue){ui.postDelayed(sceneEducationTimer,(sceneEducationDeadline-android.os.SystemClock.uptimeMillis()).coerceAtLeast(0L))}
        maybeStartSceneEducation()
        if (autoplay && rotationReady) current?.let { scheduleNext(it) }
        tileStreamer?.setPaused(false)
        if (gyro) setGyro(true)
    }
    override fun onDestroy() {
        if(batteryReceiverRegistered){runCatching{unregisterReceiver(batteryReceiver)};batteryReceiverRegistered=false}
        renderer.onContextRestored=null
        prefetchEpoch.incrementAndGet();prefetchWorker.shutdownNow();api.pinMedia(emptyList())
        foreground=false;groupEpoch++;ui.removeCallbacks(retryLocal);ui.removeCallbacks(retryStudentGroups);ui.removeCallbacks(classroomPoll);stopVoice(true)
        generation.incrementAndGet()
        ui.removeCallbacks(rotationTick)
        tileStreamer?.stop()
        ui.removeCallbacks(nextScene)
        sensors.unregisterListener(this)
        audio.stop()
        music.stop()
        if (this::surface.isInitialized && this::topBar.isInitialized) thumbnails.shutdown()
        super.onDestroy()
    }
    @Deprecated("Use system Back navigation")
    override fun onBackPressed() {
        if (renderer.cardboard) return // Accidental system Back must not exit VR.
        else if (interfaceHidden&&groupId==0){interfaceHidden=false;syncViewerInterface()}
        else if (groupId!=0) { leaveClassroom();classroomCover.visibility=View.GONE;openCatalog() }
        else if (tour != null) { tour = null; index = -1; updateNavigationButtons(); openCatalog() }
        else super.onBackPressed()
    }
}
