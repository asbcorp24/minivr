package ru.specdpo.minivr.quest

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.SharedPreferences
import android.media.MediaPlayer
import android.os.Handler
import android.os.Looper
import android.widget.EditText
import android.widget.LinearLayout
import org.json.JSONObject
import java.io.File
import java.lang.ref.WeakReference
import java.util.concurrent.Executors

internal object QuestClassroom {
    private val ui=Handler(Looper.getMainLooper())
    private val worker=Executors.newSingleThreadExecutor()
    private val voiceWorker=Executors.newSingleThreadExecutor()
    private lateinit var session:StudentSession
    private lateinit var app:Context
    private lateinit var prefs:SharedPreferences
    private var activityRef:WeakReference<Activity>?=null
    @Volatile var studentMode=false
    @Volatile private var lastGroupId=0
    @Volatile var status="Вход учащегося"
    @Volatile var group=0
    @Volatile var signedIn=false
    @Volatile var state:JSONObject?=null
    @Volatile private var focused=false
    @Volatile private var epoch=0
    private var dialogOpen=false
    private var groupsLoading=false
    private var pollBusy=false
    private var lesson=""
    private val seen=mutableSetOf<Long>()
    private val queue=java.util.ArrayDeque<Long>()
    private var voice:MediaPlayer?=null
    private var voiceFile:File?=null
    private var voiceBusy=false
    private var voiceGeneration=0
    fun init(context:Context){
        if(::session.isInitialized){(context as? Activity)?.let{activityRef=WeakReference(it)};return}
        app=context.applicationContext
        (context as? Activity)?.let{activityRef=WeakReference(it)}
        prefs=app.getSharedPreferences("quest_student_mode",Context.MODE_PRIVATE)
        studentMode=prefs.getBoolean("enabled",false)
        lastGroupId=prefs.getInt("last_group_id",0)
        session=StudentSession(LocalServer.base(app),app)
        if(session.localMode){
            if(studentMode)focused=true
            ui.post{connectLocal()}
            return
        }
        signedIn=session.hasLogin()
        if(studentMode){
            focused=true
            if(signedIn){
                status="Режим ученика · подключение к группе"
                ui.post{activityRef?.get()?.let{groups(it)}}
            }else{
                status="Режим ученика · требуется вход"
                ui.post{activityRef?.get()?.let{login(it)}}
            }
        }else if(signedIn)status="Вход сохранён · выберите группу"
    }
    private var connecting=false
    private var autoLocal=true
    private val retryLocal=Runnable{if(focused&&autoLocal&&group==0)connectLocal()}
    private val retryGroups=Runnable{
        if(focused&&studentMode&&signedIn&&group==0&&!session.localMode)activityRef?.get()?.let{groups(it)}
    }
    private fun connectLocal(){
        if(!session.localMode||connecting)return
        autoLocal=true;connecting=true;val e=epoch;status="Подключение к локальному серверу"
        worker.execute{val result=runCatching{session.localLogin()};ui.post{connecting=false;if(e!=epoch||!autoLocal)return@post;result.onSuccess{data->
            signedIn=true
            val rows=data.optJSONArray("groups")
            val selected=(0 until (rows?.length()?:0)).mapNotNull{rows?.optJSONObject(it)}.firstOrNull{it.optInt("id")==lastGroupId}
                ?:rows?.optJSONObject(0)
            if(selected!=null){leave();group=selected.optInt("id");lastGroupId=group;prefs.edit().putInt("last_group_id",group).apply();status=data.optString("name")+" · Ожидание занятия";if(focused)ui.post(poll)}
            else{status="Нет учебных групп";if(focused)ui.postDelayed(retryLocal,5000)}
        }.onFailure{status="Нет связи: "+it.message;ui.removeCallbacks(retryLocal);if(focused)ui.postDelayed(retryLocal,5000)}}}
    }
    fun educationItems(tour:Int):JSONObject {
        check(::session.isInitialized){"Ученический API ещё не инициализирован"}
        return session.educationItems(group,tour)
    }
    fun educationAnswer(tour:Int,lesson:String,item:Int,answer:Int):JSONObject {
        check(::session.isInitialized){"Ученический API ещё не инициализирован"}
        return session.educationAnswer(group,tour,lesson,item,answer)
    }
    fun educationFindAnswer(tour:Int,lesson:String,item:Int,yaw:Float,pitch:Float):JSONObject {
        check(::session.isInitialized){"Ученический API ещё не инициализирован"}
        return session.educationFindAnswer(group,tour,lesson,item,yaw,pitch)
    }
    fun open(context:Context){
        init(context)
        val activity=context as? Activity?:return
        activityRef=WeakReference(activity)
        ui.post{
            if(dialogOpen||activity.isFinishing)return@post
            studentOptions(activity)
        }
    }
    private fun studentOptions(activity:Activity){
        val items=arrayOf(
            if(studentMode)"✓ Автоматический режим ученика" else "Автоматический режим ученика",
            if(signedIn)"Выбрать учебную группу" else "Войти как ученик",
            "Самостоятельный просмотр",
            "Настройки сервера"
        )
        dialogOpen=true
        AlertDialog.Builder(activity).setTitle("MiniVR · "+status).setItems(items){_,i->
            when(i){
                0->setStudentMode(!studentMode,activity)
                1->if(signedIn)groups(activity,true)else login(activity)
                2->{setStudentMode(false,activity);autoLocal=false;leave();status="Самостоятельный просмотр"}
                3->QuestBridge.serverSettings(activity)
            }
        }.setNegativeButton("Закрыть",null).setOnDismissListener{dialogOpen=false}.show()
    }
    private fun setStudentMode(enabled:Boolean,activity:Activity){
        studentMode=enabled
        prefs.edit().putBoolean("enabled",enabled).apply()
        if(enabled){
            focused=true;autoLocal=true
            status="Режим ученика · подключение"
            if(session.localMode)connectLocal()else if(signedIn)groups(activity)else login(activity)
        }else{
            autoLocal=false
            ui.removeCallbacks(retryGroups);ui.removeCallbacks(retryLocal)
            leave();status=if(signedIn)"Самостоятельный просмотр" else "Вход учащегося"
        }
    }
    private fun localOptions(activity:Activity)=studentOptions(activity)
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
                        result.onSuccess{
                            signedIn=true;status="Выберите группу";pass.text.clear();d.dismiss()
                            if(studentMode)groups(activity)else present(activity,it)
                        }.onFailure{pass.error=it.message}
                    }
                }
            }
        };d.show()
    }
    private fun groups(activity:Activity,forcePicker:Boolean=false){
        if(groupsLoading||activity.isFinishing)return
        groupsLoading=true
        worker.execute{
            val result=runCatching{session.groups()}
            ui.post{
                groupsLoading=false
                if(activity.isFinishing)return@post
                result.onSuccess{present(activity,it,forcePicker)}.onFailure{
                    status="Нет связи · повторное подключение"
                    if(it is StudentSession.Failure&&it.sessionInvalid){
                        session.forget();signedIn=false;leave()
                        if(studentMode)login(activity)else status="Войдите снова"
                    }else if(studentMode){
                        ui.removeCallbacks(retryGroups);ui.postDelayed(retryGroups,8000)
                    }
                }
            }
        }
    }
    private fun present(activity:Activity,data:JSONObject,forcePicker:Boolean=false){
        val rows=data.optJSONArray("groups")?:org.json.JSONArray()
        val selected=if(studentMode&&!forcePicker){
            (0 until rows.length()).mapNotNull{rows.optJSONObject(it)}.firstOrNull{it.optInt("id")==lastGroupId}
                ?:if(rows.length()==1)rows.optJSONObject(0) else null
        }else null
        if(selected!=null){selectGroup(selected);return}
        if(studentMode&&rows.length()==0){
            status="Ожидание добавления в учебную группу"
            ui.removeCallbacks(retryGroups);ui.postDelayed(retryGroups,8000)
            return
        }
        val labels=(0 until rows.length()).map{rows.getJSONObject(it).optString("name")}
        if(labels.isEmpty()){status="Учебные группы не найдены";return}
        dialogOpen=true
        AlertDialog.Builder(activity).setTitle(data.optString("name")+" — группы")
            .setItems(labels.toTypedArray()){_,i->selectGroup(rows.getJSONObject(i))}
            .setPositiveButton("Самостоятельно"){_,_->setStudentMode(false,activity);leave();status="Самостоятельный просмотр"}
            .setNegativeButton("Выйти"){_,_->setStudentMode(false,activity);leave();signedIn=false;status="Вход учащегося";worker.execute{runCatching{session.logout()}}}
            .setOnDismissListener{dialogOpen=false}.show()
    }
    private fun selectGroup(row:JSONObject){
        ui.removeCallbacks(retryGroups);leave()
        group=row.optInt("id");lastGroupId=group
        prefs.edit().putInt("last_group_id",group).apply()
        status="Ожидание занятия"
        focused=true
        ui.post(poll)
    }
    private fun leave(){
        epoch++;group=0;state=null;pollBusy=false;lesson="";ui.removeCallbacks(poll);stopVoice(true);QuestAudio.pauseByUser(false)
    }
    fun focus(value:Boolean){ui.post{
        focused=value||studentMode
        ui.removeCallbacks(poll)
        if(focused&&group!=0)ui.post(poll) else stopVoice(false)
        if(focused&&session.localMode&&autoLocal&&group==0)ui.post(retryLocal) else ui.removeCallbacks(retryLocal)
        if(focused&&studentMode&&signedIn&&group==0&&!session.localMode){
            ui.removeCallbacks(retryGroups);ui.post(retryGroups)
        }else ui.removeCallbacks(retryGroups)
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
                            if(it is StudentSession.Failure&&it.sessionInvalid){
                                session.forget();signedIn=false;leave()
                                if(session.localMode)connectLocal() else{
                                    status="Войдите снова"
                                    if(studentMode)activityRef?.get()?.let{activity->login(activity)}
                                }
                            }else if(it is StudentSession.Failure&&it.code==403){
                                leave();lastGroupId=0;prefs.edit().remove("last_group_id").apply()
                                status="Группа недоступна"
                                if(studentMode){ui.removeCallbacks(retryGroups);ui.postDelayed(retryGroups,8000)}
                            }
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
        if(next!=lesson){lesson=next;stopVoice(true)}
        val phase=s?.optString("status").orEmpty()
        status=when(phase){"ready"->"Ожидание запуска";"running"->"Экскурсия идёт";"paused"->"Пауза";"finished"->"Экскурсия завершена";else->"Ожидание экскурсии"}
        if(phase !in listOf("running","paused")){stopVoice(false);QuestAudio.pauseByUser(true);return}
        QuestAudio.pauseByUser(phase!="running"||s?.optBoolean("audio")!=true)
        val list=data.optJSONArray("voice")
        if(list!=null)for(i in 0 until list.length()){
            val v=list.optJSONObject(i)?:continue;val id=v.optLong("id")
            if(id>0&&seen.add(id)&&data.optLong("now")-v.optLong("created")<=120000)queue.add(id)
        }
        pump()
    }
    private fun stopVoice(clear:Boolean){
        voiceGeneration++;voiceBusy=false;voice?.release();voice=null;voiceFile?.delete();voiceFile=null
        queue.clear();if(clear)seen.clear();QuestAudio.teacherVoice(false)
    }
    private fun pump(){
        if(!(focused||studentMode)||group==0||voiceBusy||queue.isEmpty())return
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
}
