package ru.specdpo.minivr.quest

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.os.Handler
import android.os.Looper
import android.text.Layout
import android.text.StaticLayout
import android.text.TextPaint
import org.json.JSONObject
import java.util.concurrent.Executors
import kotlin.math.cos
import kotlin.math.sqrt

/** Scene-level education tasks for the native Quest renderer. */
internal object QuestEducation {
    const val NONE=0
    const val INTRO=1
    const val FIND=2
    const val QUIZ=3
    const val INFO=4
    const val FEEDBACK=5
    const val DONE=6

    private val ui=Handler(Looper.getMainLooper())
    private val worker=Executors.newSingleThreadExecutor()
    @Volatile private var stage=NONE
    @Volatile private var revision=0
    @Volatile private var items:List<JSONObject> = emptyList()
    @Volatile private var current:JSONObject?=null
    @Volatile private var prompt=""
    @Volatile private var subtitle=""
    @Volatile private var options:List<String> = emptyList()
    @Volatile private var feedbackColor=Color.WHITE
    @Volatile private var points=0
    @Volatile private var correct=0
    @Volatile private var skipped=0
    @Volatile private var index=0
    @Volatile private var tour=0
    @Volatile private var scene=0
    @Volatile private var lesson=""
    @Volatile private var group=0
    @Volatile private var loading=false
    @Volatile private var due=false
    @Volatile private var autoAdvance=false
    @Volatile private var advanceRequested=false
    @Volatile private var busy=false
    @Volatile private var generation=0
    @Volatile private var lastGazePost=0L
    private var gazeSince=0L
    private var gazeYaw=0f
    private var gazePitch=0f
    private var gazeFired=false

    val active:Boolean get()=stage!=NONE
    fun state():Int=stage
    fun revision():Int=revision
    fun buttonCount():Int=when(stage){
        INTRO->2
        QUIZ->options.size.coerceIn(0,8)
        INFO,DONE->1
        else->0
    }

    fun begin(tourId:Int,sceneId:Int,hasNarration:Boolean,durationSeconds:Int,advance:Boolean){
        val token=synchronized(this){generation++;generation}
        val activeGroup=QuestClassroom.group
        ui.post{
            if(token!=generation)return@post
            stage=NONE;items=emptyList();current=null;prompt="";subtitle="";options=emptyList()
            points=0;correct=0;skipped=0;index=0;tour=tourId;scene=sceneId;lesson=""
            group=activeGroup;loading=tourId>0;due=false;autoAdvance=advance&&activeGroup==0
            advanceRequested=false;busy=false;resetGaze();changed()
            if(!hasNarration)ui.postDelayed({markDue(token)},durationSeconds.coerceIn(5,600)*1000L)
        }
        if(tourId<=0||sceneId<=0)return
        worker.execute{
            val result=runCatching{QuestClassroom.educationItems(tourId)}
            ui.post{
                if(token!=generation||tour!=tourId||scene!=sceneId)return@post
                loading=false
                val payload=result.getOrNull()
                if(payload==null){items=emptyList();if(due)finishWithoutTasks();changed();return@post}
                lesson=payload.optString("lesson")
                if(group>0&&(lesson.isBlank()||QuestClassroom.state?.optString("status")!="running"||QuestClassroom.state?.optString("lesson")!=lesson)){items=emptyList();if(due)finishWithoutTasks();changed();return@post}
                val raw=payload.optJSONArray("items")
                items=(0 until (raw?.length()?:0)).mapNotNull{raw?.optJSONObject(it)}
                    .filter{it.optInt("scene_id")==sceneId&&it.optString("kind") in listOf("find","quiz","label")}
                if(due)showIntroOrFinish()
                changed()
            }
        }
    }

    fun cancel(){
        val token=synchronized(this){generation++;generation}
        ui.post{if(token!=generation)return@post;stage=NONE;items=emptyList();current=null;prompt="";subtitle="";options=emptyList();loading=false;due=false;advanceRequested=false;busy=false;resetGaze();changed()}
    }
    fun narrationFinished(tourId:Int,sceneId:Int){val token=generation;ui.post{if(token==generation&&tour==tourId&&scene==sceneId)markDue(token)}}
    fun setAutoAdvance(value:Boolean){ui.post{autoAdvance=value&&group==0;if(!autoAdvance)advanceRequested=false;if(due&&!loading&&items.isEmpty())finishWithoutTasks()}}
    fun takeAdvance():Boolean=synchronized(this){if(!advanceRequested)return false;advanceRequested=false;true}

    private fun changed(){revision++}
    private fun resetGaze(){gazeSince=0L;gazeYaw=0f;gazePitch=0f;gazeFired=false}
    private fun markDue(token:Int){
        if(token!=generation)return
        due=true
        if(!loading)showIntroOrFinish()
        changed()
    }
    private fun finishWithoutTasks(){
        stage=NONE;current=null;prompt="";options=emptyList()
        if(autoAdvance)advanceRequested=true
        changed()
    }
    private fun showIntroOrFinish(){
        if(items.isEmpty()){finishWithoutTasks();return}
        if(stage==NONE){stage=INTRO;prompt="В этой панораме подготовлено заданий: ${items.size}";subtitle="Выполните задания перед переходом к следующей панораме.";options=emptyList();changed()}
    }
    private fun showCurrent(){
        if(index !in items.indices){finish();return}
        val item=items[index];current=item
        prompt=item.optString("prompt")
        subtitle="Задание ${index+1} из ${items.size}"
        when(item.optString("kind")){
            "find"->{stage=FIND;subtitle+=" · наведите контроллер и удерживайте прицел 2 секунды";options=emptyList();resetGaze()}
            "quiz"->{
                val a=item.optJSONArray("options")
                options=(0 until (a?.length()?:0)).map{a?.optString(it).orEmpty()}
                if(options.size !in 2..8){index++;showCurrent();return}
                stage=QUIZ;subtitle+=" · выберите ответ, кнопка меню — пропустить"
            }
            else->{stage=INFO;val description=item.optString("description");if(description.isNotBlank())prompt+="\n\n"+description;subtitle+=" · информационное задание, кнопка меню — пропустить";options=listOf("Продолжить")}
        }
        changed()
    }
    private fun finish(){
        current=null;stage=DONE;prompt="Задания завершены";subtitle="Баллы: $points · Верно: $correct · Пропущено: $skipped";options=listOf(if(autoAdvance)"Продолжение экскурсии…" else "Закрыть");changed()
        if(autoAdvance){
            val token=generation
            ui.postDelayed({if(token==generation&&stage==DONE){stage=NONE;advanceRequested=autoAdvance;changed()}},1500L)
        }
    }
    private fun advance(){
        if(stage==NONE)return
        index++
        if(index>=items.size)finish() else showCurrent()
    }
    private fun skipCurrent(){if(stage==NONE||stage==DONE)return;skipped++;advance()}

    fun action(code:Int){
        val token=generation
        ui.post{
            if(token!=generation)return@post
            when(stage){
                INTRO->{if(code==0){index=0;showCurrent()}else if(code==1){skipped=items.size;finish()}}
                QUIZ->{if(code==99)skipCurrent()else if(code in options.indices)submitQuiz(code)}
                INFO->{if(code==99)skipCurrent()else if(code==0)advance()}
                DONE->{if(code==0){stage=NONE;current=null;if(autoAdvance)advanceRequested=true;changed()}}
                FIND->{if(code==2||code==99)skipCurrent()}
            }
        }
    }
    fun gaze(yaw:Float,pitch:Float){
        val now=android.os.SystemClock.uptimeMillis()
        if(now-lastGazePost<45L)return
        lastGazePost=now
        val token=generation
        ui.post{if(token==generation)processGaze(yaw,pitch)}
    }
    private fun processGaze(yaw:Float,pitch:Float){
        if(stage!=FIND||busy)return
        if(!yaw.isFinite()||!pitch.isFinite()||yaw !in -180f..180f||pitch !in -90f..90f){resetGaze();return}
        val now=android.os.SystemClock.uptimeMillis()
        if(gazeSince==0L){gazeYaw=yaw;gazePitch=pitch;gazeSince=now;gazeFired=false;return}
        val dyaw=((yaw-gazeYaw+540f)%360f)-180f
        val yawStep=dyaw*cos(Math.toRadians(((pitch+gazePitch)*.5).toDouble())).toFloat()
        if(sqrt(yawStep*yawStep+(pitch-gazePitch)*(pitch-gazePitch))>2.75f){
            gazeYaw=yaw;gazePitch=pitch;gazeSince=now;gazeFired=false;return
        }
        if(!gazeFired&&now-gazeSince>=2000L){gazeFired=true;submitFind(yaw,pitch)}
    }

    private fun submitFind(yaw:Float,pitch:Float){
        val item=current?:return
        if(busy)return
        busy=true;stage=FEEDBACK;prompt="Проверяем попадание…";subtitle="";options=emptyList();changed()
        val token=generation;val itemId=item.optInt("id");val tourId=tour;val lessonId=lesson
        worker.execute{
            val result=runCatching{QuestClassroom.educationFindAnswer(tourId,lessonId,itemId,((yaw%360f+540f)%360f)-180f,pitch.coerceIn(-90f,90f))}
            ui.post{
                if(token!=generation||current?.optInt("id")!=itemId)return@post
                busy=false
                val data=result.getOrNull()
                if(data?.optBoolean("correct")==true){
                    points+=data.optInt("points");correct++
                    showFeedback("Правильно!","+ ${data.optInt("points")} балл",Color.rgb(101,235,187),true)
                }else{
                    val message=data?.optString("error")?.takeIf{it.isNotBlank()}?:result.exceptionOrNull()?.message?: "Объект не попал в отмеченную область."
                    showFeedback("Попробуй ещё",message,Color.rgb(255,204,119),false)
                }
            }
        }
    }
    private fun submitQuiz(answer:Int){
        val item=current?:return
        if(busy)return
        busy=true;stage=FEEDBACK;prompt="Проверяем ответ…";subtitle="";options=emptyList();changed()
        val token=generation;val itemId=item.optInt("id");val tourId=tour;val lessonId=lesson
        worker.execute{
            val result=runCatching{QuestClassroom.educationAnswer(tourId,lessonId,itemId,answer)}
            ui.post{
                if(token!=generation||current?.optInt("id")!=itemId)return@post
                busy=false
                val data=result.getOrNull()
                if(data?.optBoolean("correct")==true){
                    points+=data.optInt("points");correct++
                    showFeedback("Правильно!","+ ${data.optInt("points")} балл",Color.rgb(101,235,187),true)
                }else{
                    val message=data?.optString("error")?.takeIf{it.isNotBlank()}?:result.exceptionOrNull()?.message?: "Ответ неверный. Попробуйте ещё раз."
                    showFeedback("Попробуй ещё",message,Color.rgb(255,204,119),false)
                }
            }
        }
    }
    private fun showFeedback(title:String,detail:String,color:Int,success:Boolean){
        stage=FEEDBACK;prompt=title;subtitle=detail;feedbackColor=color;options=emptyList();changed()
        val token=generation
        ui.postDelayed({if(token==generation&&stage==FEEDBACK){if(success)advance()else showCurrent()}},1400L)
    }

    fun bitmap():Bitmap{
        val bitmap=Bitmap.createBitmap(2048,1024,Bitmap.Config.ARGB_8888)
        val canvas=Canvas(bitmap);canvas.scale(2f,2f)
        val paint=Paint(Paint.ANTI_ALIAS_FLAG).apply{typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)}
        fun box(x:Float,y:Float,w:Float,h:Float,color:Int,r:Float=14f){paint.color=color;canvas.drawRoundRect(RectF(x,y,x+w,y+h),r,r,paint)}
        fun wrapped(value:String,x:Float,y:Float,w:Float,h:Float,size:Float,color:Int){
            val tp=TextPaint(paint).apply{textSize=size;this.color=color}
            val layout=StaticLayout.Builder.obtain(value,0,value.length,tp,w.toInt()).setAlignment(Layout.Alignment.ALIGN_CENTER).setMaxLines((h/(size*1.25f)).toInt().coerceAtLeast(1)).setEllipsize(android.text.TextUtils.TruncateAt.END).build()
            canvas.save();canvas.translate(x,y+(h-layout.height)/2);layout.draw(canvas);canvas.restore()
        }
        val dark=Color.argb(242,5,18,29);val panel=Color.argb(235,12,38,54);val cyan=Color.rgb(83,221,239)
        when(stage){
            INTRO->{
                box(30f,35f,964f,442f,dark,22f)
                wrapped("УЧЕБНЫЕ ЗАДАНИЯ",72f,58f,880f,48f,27f,cyan)
                wrapped(prompt,100f,142f,824f,110f,30f,Color.WHITE)
                wrapped(subtitle,110f,265f,804f,62f,19f,0xffb9d6e2.toInt())
                box(180f,380f,320f,52f,panel);wrapped("Начать задания",180f,380f,320f,52f,21f,Color.WHITE)
                box(524f,380f,320f,52f,panel);wrapped("Пропустить все",524f,380f,320f,52f,21f,Color.WHITE)
            }
            FIND->{
                box(70f,18f,884f,128f,Color.argb(210,5,18,29),14f)
                wrapped(prompt,92f,28f,840f,58f,23f,Color.WHITE)
                wrapped(subtitle+" · нажмите кнопку меню, чтобы пропустить",92f,92f,840f,38f,16f,0xffb9d6e2.toInt())
            }
            QUIZ,INFO,DONE->{
                box(30f,28f,964f,456f,dark,22f)
                wrapped(if(stage==QUIZ)"ВОПРОС ${index+1} ИЗ ${items.size}" else if(stage==DONE)"ИТОГ" else "ИНФОРМАЦИЯ",80f,48f,864f,42f,23f,cyan)
                wrapped(prompt,75f,102f,874f,if(stage==QUIZ)120f else 150f,if(stage==QUIZ)26f else 24f,Color.WHITE)
                wrapped(subtitle,90f,224f,844f,48f,17f,0xffb9d6e2.toInt())
                options.forEachIndexed{i,value->
                    val x=if(options.size>1)24f+(i%2)*500f else 352f
                    val y=if(options.size>1)280f+(i/2)*52f else 390f
                    val w=if(options.size>1)476f else 320f
                    val h=if(options.size>1)44f else 52f
                    box(x,y,w,h,panel)
                    wrapped(value,x+8f,y+2f,w-16f,h-4f,20f,Color.WHITE)
                }
            }
            FEEDBACK->{
                box(180f,18f,644f,104f,Color.argb(220,5,18,29),14f)
                wrapped(prompt,198f,25f,608f,45f,25f,feedbackColor)
                wrapped(subtitle,198f,72f,608f,38f,16f,Color.WHITE)
            }
        }
        return bitmap
    }
}
