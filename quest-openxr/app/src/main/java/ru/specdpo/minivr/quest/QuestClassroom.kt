package ru.specdpo.minivr.quest

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.media.MediaPlayer
import android.os.Handler
import android.os.Looper
import android.widget.EditText
import android.widget.LinearLayout
import org.json.JSONObject
import java.io.File
import java.util.concurrent.Executors

internal object QuestClassroom {
    private val ui=Handler(Looper.getMainLooper())
    private val worker=Executors.newSingleThreadExecutor()
    private val voiceWorker=Executors.newSingleThreadExecutor()
    private lateinit var session:StudentSession
    private lateinit var app:Context
    @Volatile var status="Вход учащегося"
    @Volatile var group=0
    @Volatile var signedIn=false
    @Volatile var state:JSONObject?=null
    @Volatile private var focused=false
    @Volatile private var epoch=0
    private var dialogOpen=false
    private var pollBusy=false
    private var lesson=""
    private val seen=mutableSetOf<Long>()
    private val queue=java.util.ArrayDeque<Long>()
    private var voice:MediaPlayer?=null
    private var voiceFile:File?=null
    private var voiceBusy=false
    private var voiceGeneration=0
    @Volatile var educationVisible=false
    @Volatile var educationTitle=""
    @Volatile var educationSubtitle=""
    @Volatile var educationOptions:List<String> = emptyList()
    @Volatile var educationProgress=0f
    @Volatile var educationFocus=-1
    @Volatile var educationRevision=0
    @Volatile var educationFinal=false
    @Volatile var educationPinnedScene=-1
    private var educationTour=0
    private var educationScene=0
    private var educationLesson=""
    private var educationItems=org.json.JSONArray()
    private var educationQueue=mutableListOf<JSONObject>()
    private var educationIndex=0
    private var educationLoading=false
    private var educationTriggered=false
    private var narrationSeen=false
    private var gazeOriginYaw=Float.NaN
    private var gazeOriginPitch=Float.NaN
    private var gazeSince=0L
    private var gazeLastYaw=0f
    private var gazeLastPitch=0f
    private var gazeLastSent=0L
    private var gazeBusy=false
    private var answerBusy=false
    private var feedbackUntil=0L
    private var feedbackNext:(()->Unit)?=null
    private var currentEducationItem:JSONObject?=null
    private fun educationChanged(){educationRevision++}
    private fun clearEducation(){
        educationVisible=false;educationTitle="";educationSubtitle="";educationOptions=emptyList()
        educationProgress=0f;educationFocus=-1;educationFinal=false;educationPinnedScene=-1;educationItems=org.json.JSONArray()
        educationQueue.clear();educationIndex=0;educationTriggered=false;narrationSeen=false
        currentEducationItem=null;answerBusy=false;feedbackNext=null;educationChanged()
    }
    private fun showEducation(title:String,subtitle:String="",options:List<String> = emptyList(),final:Boolean=false){
        educationVisible=true;educationTitle=title;educationSubtitle=subtitle;educationOptions=options
        educationProgress=0f;educationFocus=-1;educationFinal=final;educationPinnedScene=educationScene
        gazeSince=0L;gazeLastSent=0L;gazeOriginYaw=Float.NaN;gazeOriginPitch=Float.NaN;educationChanged()
    }
    fun init(context:Context){
        if(::session.isInitialized)return
        app=context.applicationContext
        session=StudentSession(LocalServer.base(app),app)
        if(session.localMode){ui.post{connectLocal()};return}
        signedIn=session.hasLogin()
        if(signedIn)status="Вход сохранён · выберите группу"
    }
    private var connecting=false
    private var autoLocal=true
    private val retryLocal=Runnable{if(focused&&autoLocal&&group==0)connectLocal()}
    private fun connectLocal(){
        if(!session.localMode||connecting)return
        autoLocal=true;connecting=true;val e=epoch;status="Подключение к локальному серверу"
        worker.execute{val result=runCatching{session.localLogin()};ui.post{connecting=false;if(e!=epoch||!autoLocal)return@post;result.onSuccess{data->signedIn=true;leave();group=data.getJSONArray("groups").getJSONObject(0).getInt("id");status=data.optString("name")+" · Ожидание занятия";ui.post(poll)}.onFailure{status="Нет связи: "+it.message;ui.removeCallbacks(retryLocal);if(focused)ui.postDelayed(retryLocal,5000)}}}
    }
    fun open(context:Context){
        init(context)
        val activity=context as? Activity?:return
        ui.post{
            if(dialogOpen||activity.isFinishing)return@post
            if(session.localMode){localOptions(activity);return@post};if(signedIn)groups(activity) else login(activity)
        }
    }
    private fun localOptions(activity:Activity){
        dialogOpen=true
        AlertDialog.Builder(activity).setTitle(status).setItems(arrayOf("Подключиться к классу","Настройки сервера","Самостоятельный просмотр")){_,i->when(i){0->connectLocal();1->QuestBridge.serverSettings(activity);2->{autoLocal=false;ui.removeCallbacks(retryLocal);leave();status="Самостоятельный просмотр"}}}.setNegativeButton("Закрыть",null).setOnDismissListener{dialogOpen=false}.show()
    }
    private fun login(activity:Activity){
        dialogOpen=true
        val form=LinearLayout(activity).apply{orientation=LinearLayout.VERTICAL;setPadding(32,8,32,8)}
        val user=EditText(activity).apply{hint="Логин";isSingleLine=true}
        val pass=EditText(activity).apply{hint="Пароль";inputType=129;isSingleLine=true}
        form.addView(user);form.addView(pass)
        val d=AlertDialog.Builder(activity).setTitle("MiniVR — учащийся").setView(form).setNegativeButton("Отмена",null).setPositiveButton("Войти",null).create()
        d.setOnDismissListener{dialogOpen=false}
        d.setOnShowListener{
            val b=d.getButton(AlertDialog.BUTTON_POSITIVE)
            b.setOnClickListener{
                val name=user.text.toString().trim();val password=pass.text.toString()
                if(name.isEmpty()||password.isEmpty()){pass.error="Введите логин и пароль";return@setOnClickListener}
                b.isEnabled=false
                worker.execute{
                    val result=runCatching{session.login(name,password)}
                    ui.post{
                        if(!d.isShowing)return@post
                        b.isEnabled=true
                        result.onSuccess{signedIn=true;status="Выберите группу";pass.text.clear();d.dismiss();present(activity,it)}
                            .onFailure{pass.error=it.message}
                    }
                }
            }
        };d.show()
    }
    private fun groups(activity:Activity){
        dialogOpen=true
        worker.execute{
            val result=runCatching{session.groups()}
            ui.post{
                dialogOpen=false
                if(activity.isFinishing)return@post
                result.onSuccess{present(activity,it)}.onFailure{
                    status="Нет связи · доступны скачанные экскурсии"
                    if(it is StudentSession.Failure&&it.sessionInvalid){session.forget();signedIn=false;leave();login(activity)}
                }
            }
        }
    }
    private fun present(activity:Activity,data:JSONObject){
        val rows=data.optJSONArray("groups")?:org.json.JSONArray()
        val labels=(0 until rows.length()).map{rows.getJSONObject(it).optString("name")}
        dialogOpen=true
        AlertDialog.Builder(activity).setTitle(data.optString("name")+" — группы")
            .setItems(labels.toTypedArray()){_,i->leave();group=rows.getJSONObject(i).getInt("id");status="Ожидание занятия";ui.post(poll)}
            .setPositiveButton("Самостоятельно"){_,_->leave();status="Самостоятельный просмотр"}
            .setNegativeButton("Выйти"){_,_->leave();signedIn=false;status="Вход учащегося";worker.execute{runCatching{session.logout()}}}
            .setOnDismissListener{dialogOpen=false}.show()
    }
    private fun leave(){
        epoch++;group=0;state=null;pollBusy=false;lesson="";ui.removeCallbacks(poll);stopVoice(true);clearEducation();QuestAudio.pauseByUser(false)
    }
    fun focus(value:Boolean){ui.post{
        focused=value
        ui.removeCallbacks(poll)
        if(value&&group!=0)ui.post(poll) else stopVoice(false)
        if(value&&session.localMode&&autoLocal&&group==0)ui.post(retryLocal) else ui.removeCallbacks(retryLocal)
    }}
    private val poll=object:Runnable{
        override fun run(){
            if(!focused||group==0)return
            if(!pollBusy){
                pollBusy=true;val e=epoch;val g=group
                worker.execute{
                    val result=runCatching{session.poll(g)}
                    ui.post{
                        if(e!=epoch)return@post
                        pollBusy=false
                        if(!focused)return@post
                        result.onSuccess{apply(it)}.onFailure{
                            state=null;status="Связь потеряна";stopVoice(false);QuestAudio.pauseByUser(true)
                            if(it is StudentSession.Failure&&it.sessionInvalid){session.forget();signedIn=false;leave();if(session.localMode)connectLocal() else status="Войдите снова"}else if(it is StudentSession.Failure&&it.code==403){leave();status="Группа недоступна"}
                        }
                    }
                }
            };ui.postDelayed(this,750)
        }
    }
    private fun apply(data:JSONObject){
        val s=data.optJSONObject("state")
        state=s
        val next=s?.optString("lesson").orEmpty()
        if(next!=lesson){lesson=next;stopVoice(true);clearEducation();educationLesson=next}
        val phase=s?.optString("status").orEmpty()
        status=when(phase){"ready"->"Ожидание запуска";"running"->"Экскурсия идёт";"paused"->"Пауза";"finished"->"Экскурсия завершена";else->"Ожидание экскурсии"}
        if(s==null){clearEducation();stopVoice(false);QuestAudio.pauseByUser(true);return}
        if(phase !in listOf("running","paused")){stopVoice(false);QuestAudio.pauseByUser(true)}else{
            QuestAudio.pauseByUser(phase!="running"||s.optBoolean("audio")!=true)
            val list=data.optJSONArray("voice")
            if(list!=null)for(i in 0 until list.length()){
                val v=list.optJSONObject(i)?:continue;val id=v.optLong("id")
                if(id>0&&seen.add(id)&&data.optLong("now")-v.optLong("created")<=120000)queue.add(id)
            }
            pump()
        }
        val currentScene=s.optJSONArray("scenes")?.optJSONObject(s.optInt("index"))?.optInt("id")?:0
        val tour=s.optInt("tour")
        val pinned=educationVisible&&educationPinnedScene>0&&educationTour==tour&&educationLesson==next
        if(tour!=educationTour||next!=educationLesson||(currentScene!=educationScene&&!pinned)){
            educationTour=tour;educationScene=currentScene;educationLesson=next;educationTriggered=false;narrationSeen=false
            educationVisible=false;educationPinnedScene=-1;educationOptions=emptyList();educationChanged()
            loadEducation(tour,currentScene,next)
        }
        val mode=s.optString("test_mode","auto")
        if(phase=="finished"&&s.optBoolean("has_final_quiz")&&(mode!="manual"||s.optBoolean("quiz_started"))&&!educationFinal&&!educationVisible){
            if(!educationLoading)loadFinalEducation(tour,next)
        }else if(phase=="running"||phase=="paused"){
            if(educationFinal){clearEducation();educationTour=tour;educationScene=scene;educationLesson=next;loadEducation(tour,scene,next)}
            val narration=QuestAudio.sceneTime()
            if(narration>=0f)narrationSeen=true
            val deadline=s.optLong("deadline",0L)
            val now=data.optLong("now",android.os.SystemClock.uptimeMillis())
            val endedByTimer=deadline>0L&&deadline-now in 0L..2500L
            val endedByAudio=phase=="running"&&s.optBoolean("audio")&&narrationSeen&&narration<0f&&!voiceBusy
            if(!educationTriggered&&(endedByTimer||endedByAudio)){
                educationTriggered=true
                if(educationQueue.isNotEmpty())showCurrentEducation(false)
                else if(educationLoading)showEducation("Загрузка учебных заданий…","Пожалуйста, подождите.")
            }
        }
    }
    private fun loadEducation(tour:Int,scene:Int,lessonId:String){
        if(tour<=0||group==0||lessonId.isBlank())return
        educationLoading=true;val g=group;val e=epoch
        worker.execute{
            val result=runCatching{session.educationItems(g,tour)}
            ui.post{
                if(e!=epoch||g!=group||lessonId!=lesson)return@post
                educationLoading=false
                result.onSuccess{data->
                    val rows=data.optJSONArray("items")?:org.json.JSONArray()
                    val list=mutableListOf<JSONObject>()
                    for(i in 0 until rows.length()){val item=rows.optJSONObject(i)?:continue;if(item.optInt("scene_id")==scene&&item.optString("kind") in listOf("find","quiz"))list.add(item)}
                    educationQueue=list;educationIndex=0;educationItems=rows
                    educationChanged()
                    if(educationTriggered&&educationQueue.isNotEmpty())showCurrentEducation(false)
                }.onFailure{android.util.Log.w("MiniVRQuest","Education items unavailable: ${it.message}")}
            }
        }
    }
    private fun loadFinalEducation(tour:Int,lessonId:String){
        if(tour<=0||group==0||lessonId.isBlank()||educationLoading)return
        educationLoading=true;val g=group;val e=epoch
        worker.execute{
            val result=runCatching{session.educationItems(g,tour)}
            ui.post{
                if(e!=epoch||g!=group||lessonId!=lesson)return@post
                educationLoading=false
                result.onSuccess{data->
                    val rows=data.optJSONArray("items")?:org.json.JSONArray()
                    educationQueue=mutableListOf()
                    for(i in 0 until rows.length()){val item=rows.optJSONObject(i)?:continue;if(item.optInt("scene_id")==0&&item.optString("kind")=="quiz")educationQueue.add(item)}
                    educationIndex=0;educationFinal=true;educationTriggered=true
                    if(educationQueue.isNotEmpty())showCurrentEducation(true) else showEducation("Итоговый тест","В тесте пока нет вопросов.",emptyList(),true)
                }.onFailure{showEducation("Не удалось загрузить тест",it.message.orEmpty(),listOf("Повторить"),true)}
            }
        }
    }
    private fun showCurrentEducation(final:Boolean){
        if(educationIndex>=educationQueue.size){
            currentEducationItem=null
            showEducation(if(final)"Тест завершён" else "Задания завершены",
                if(final)"Все ответы переданы преподавателю." else "Все задания этой панорамы выполнены.",listOf("Готово"),final)
            val e=epoch;val g=group;val l=educationLesson
            ui.postDelayed({if(e==epoch&&g==group&&l==educationLesson&&educationVisible&&educationIndex>=educationQueue.size)clearEducation()},5000)
            return
        }
        val item=educationQueue[educationIndex];currentEducationItem=item
        val kind=item.optString("kind")
        val prompt=item.optString("prompt","Учебное задание")
        val options=if(kind=="quiz"){
            val a=item.optJSONArray("options")?:org.json.JSONArray()
            (0 until a.length()).map{a.optString(it)}
        }else listOf("Пропустить")
        val subtitle=if(kind=="find")"Найдите объект и удерживайте взгляд на нём 2 секунды" else
            "Вопрос ${educationIndex+1} из ${educationQueue.size} · удерживайте взгляд на ответе 2 секунды"
        showEducation(if(final)"Итоговый тест · ${educationIndex+1}/${educationQueue.size}" else prompt,subtitle,options,final)
    }
    @JvmStatic fun educationSelect(index:Int){
        ui.post{
            if(!educationVisible||answerBusy)return
            if(educationIndex>=educationQueue.size){clearEducation();return@post}
            val item=educationQueue[educationIndex]
            if(index<0||index>=educationOptions.size){skipEducation();return@post}
            if(item.optString("kind")=="quiz")submitEducation(item,index,null) else skipEducation()
        }
    }
    private fun skipEducation(){
        if(answerBusy)return
        currentEducationItem=null;educationIndex++
        if(educationIndex>=educationQueue.size){showCurrentEducation(educationFinal);ui.postDelayed({if(educationIndex>=educationQueue.size&&educationVisible&&educationOptions.isNotEmpty()&&educationOptions[0]=="Готово")clearEducation()},2500)}
        else showCurrentEducation(educationFinal)
    }
    private fun submitEducation(item:JSONObject,answer:Int?,direction:Pair<Float,Float>?){
        if(answerBusy)return
        answerBusy=true;educationProgress=1f;educationSubtitle="Проверяем ответ…";educationChanged()
        val g=group;val t=educationTour;val l=educationLesson;val id=item.optInt("id");val e=epoch
        worker.execute{
            val result=runCatching{
                if(direction!=null)session.educationFindAnswer(g,t,l,id,direction.first,direction.second)
                else session.educationAnswer(g,t,l,id,answer?:-1)
            }
            ui.post{
                if(e!=epoch||g!=group)return@post
                answerBusy=false
                result.onSuccess{response->
                    val correct=response.optBoolean("correct")
                    val points=response.optInt("points")
                    educationTitle=if(correct)"Верно!" else "Неверно"
                    educationSubtitle="Баллы: $points · ${educationIndex+1}/${educationQueue.size}"
                    educationOptions=emptyList();educationProgress=0f;educationFocus=-1;educationChanged()
                    feedbackUntil=android.os.SystemClock.uptimeMillis()+1300
                    feedbackNext={educationIndex++;showCurrentEducation(educationFinal)}
                }.onFailure{
                    educationTitle="Не удалось отправить ответ";educationSubtitle=it.message.orEmpty()
                    educationOptions=if(item.optString("kind")=="quiz"){val opts=item.optJSONArray("options")?:org.json.JSONArray();(0 until opts.length()).map{opts.optString(it)}}else listOf("Пропустить")
                    educationFocus=-1;gazeSince=0L;educationChanged()
                }
            }
        }
    }
    private fun wrapAngle(v:Float):Float=((v+540f)%360f)-180f
    @JvmStatic fun educationGaze(yaw:Float,pitch:Float){ui.post{educationGazeOnUi(yaw,pitch)}}
    private fun educationGazeOnUi(yaw:Float,pitch:Float){
        if(!educationVisible||answerBusy||educationOptions.isEmpty())return
        val now=android.os.SystemClock.uptimeMillis()
        if(feedbackNext!=null){if(now>=feedbackUntil){val f=feedbackNext;feedbackNext=null;f?.invoke()};return}
        if(educationIndex>=educationQueue.size){return}
        val item=currentEducationItem?:return
        if(!gazeOriginYaw.isFinite()||!gazeOriginPitch.isFinite()){gazeOriginYaw=yaw;gazeOriginPitch=pitch}
        val dx=wrapAngle(yaw-gazeOriginYaw);val dy=pitch-gazeOriginPitch
        val x=(512f+dx*23f).coerceIn(0f,1024f);val y=(256f-dy*23f).coerceIn(0f,512f)
        val hit=if(item.optString("kind")=="find"){
            if(gazeSince==0L){gazeSince=now;gazeLastYaw=yaw;gazeLastPitch=pitch}
            val move=kotlin.math.hypot(wrapAngle(yaw-gazeLastYaw).toDouble(),(pitch-gazeLastPitch).toDouble())
            if(move>2.75){gazeSince=now;gazeLastYaw=yaw;gazeLastPitch=pitch}
            educationFocus=-1;educationProgress=((now-gazeSince)/2000f).coerceIn(0f,1f)
            if(educationProgress>=1f){submitEducation(item,null,Pair(yaw,pitch));return}
            0
        }else{
            val options=educationOptions
            val found=options.indices.firstOrNull{idx->
                val col=idx%2;val row=idx/2
                val bx=if(col==0)100f else 524f;val by=270f+row*88f
                x in bx..(bx+390f)&&y in by..(by+64f)
            }?:-1
            if(found!=educationFocus){educationFocus=found;gazeSince=if(found>=0)now else 0L;gazeLastYaw=yaw;gazeLastPitch=pitch}
            if(found>=0){
                val move=kotlin.math.hypot(wrapAngle(yaw-gazeLastYaw).toDouble(),(pitch-gazeLastPitch).toDouble())
                if(move>2.75){gazeSince=now;gazeLastYaw=yaw;gazeLastPitch=pitch}
                educationProgress=((now-gazeSince)/2000f).coerceIn(0f,1f)
                if(educationProgress>=1f){submitEducation(item,found,null);return}
            }else educationProgress=0f
            found
        }
        if(now-gazeLastSent>=900L){
            gazeLastSent=now
            if(!gazeBusy){gazeBusy=true;val g=group;val t=educationTour;val l=educationLesson;val sc=educationScene;val e=epoch
                worker.execute{runCatching{session.educationGaze(g,t,l,sc,yaw,pitch)};ui.post{if(e==epoch)gazeBusy=false}}
            }
        }
        educationChanged()
    }

    private fun stopVoice(clear:Boolean){
        voiceGeneration++;voiceBusy=false;voice?.release();voice=null;voiceFile?.delete();voiceFile=null
        queue.clear();if(clear)seen.clear();QuestAudio.teacherVoice(false)
    }
    private fun pump(){
        if(!focused||group==0||voiceBusy||queue.isEmpty())return
        voiceBusy=true;val id=queue.removeFirst();val g=group;val token=voiceGeneration
        voiceWorker.execute{
            val result=runCatching{session.downloadVoice(g,id,app.cacheDir)}
            ui.post{
                if(token!=voiceGeneration||!focused||g!=group){result.getOrNull()?.delete();return@post}
                result.onSuccess{file->
                    voiceFile=file;val p=MediaPlayer();voice=p
                    fun done(){if(voice!==p)return;p.release();voice=null;voiceFile?.delete();voiceFile=null;voiceBusy=false;QuestAudio.teacherVoice(false);pump()}
                    try{p.setDataSource(file.absolutePath);p.setOnPreparedListener{if(voice===p){QuestAudio.teacherVoice(true);runCatching{p.start()}.onFailure{done()}}};p.setOnCompletionListener{done()};p.setOnErrorListener{_,_,_->done();true};p.prepareAsync()}catch(_:Exception){done()}
                }.onFailure{voiceBusy=false;pump()}
            }
        }
    }
    fun educationTick(){
        if(feedbackNext!=null&&android.os.SystemClock.uptimeMillis()>=feedbackUntil)ui.post{
            val f=feedbackNext
            if(f!=null&&android.os.SystemClock.uptimeMillis()>=feedbackUntil){feedbackNext=null;f()}
        }
    }
}
