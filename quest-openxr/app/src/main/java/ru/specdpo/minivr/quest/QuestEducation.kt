package ru.specdpo.minivr.quest

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import org.json.JSONArray
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.Executors
import kotlin.math.cos
import kotlin.math.sqrt

/** Native OpenXR education state machine. The server remains authoritative for scoring. */
internal object QuestEducation {
    private const val NONE=0; private const val START=1; private const val FIND=2
    private const val QUIZ=3; private const val INFO=4; private const val FEEDBACK=5; private const val WAITING=7
    private val ui=Handler(Looper.getMainLooper())
    private val worker=Executors.newSingleThreadExecutor()
    private val lock=Any()
    @Volatile private var page=NONE
    @Volatile private var revision=0
    @Volatile private var busy=false
    @Volatile private var loaded=false
    @Volatile private var sceneDone=false
    @Volatile private var returnCatalog=false
    @Volatile private var group=0
    @Volatile private var tour=0
    @Volatile private var scene=0
    @Volatile private var lesson=""
    @Volatile private var statusMessage=""
    private var sceneDuration=20
    private var sceneStarted=0L
    private var items:List<JSONObject> = emptyList()
    private var queue:List<JSONObject> = emptyList()
    private var index=0
    private var current:JSONObject?=null
    private var finalMode=false
    private var finalStarted=false
    private var finalRetryAfter=0L
    private var finalQuestions:List<JSONObject> = emptyList()
    private var finalIndex=0
    private var points=0
    private var correct=0
    private var skipped=0
    private var feedbackUntil=0L
    private var gazeYaw=0f
    private var gazePitch=0f
    private var gazeSince=0L
    private var gazeProgress=0f
    private var lastGazeStamp=0L
    private var app:android.content.Context?=null

    fun init(context:android.content.Context){app=context.applicationContext}

    fun sceneChanged(context:android.content.Context,tourId:Int,row:JSONObject){
        init(context)
        synchronized(lock){
            QuestAudio.stopTask()
            page=NONE;revision++;busy=false;loaded=false;sceneDone=false;returnCatalog=false
            group=QuestClassroom.group;tour=tourId;scene=row.optInt("id");lesson=QuestClassroom.state?.optString("lesson").orEmpty()
            sceneDuration=row.optInt("duration_seconds",20).coerceIn(5,600)
            sceneStarted=SystemClock.elapsedRealtime()
            items=emptyList();queue=emptyList();index=0;current=null
            finalMode=false;statusMessage="";gazeSince=0L;gazeProgress=0f
            points=0;correct=0;skipped=0;finalStarted=false;finalRetryAfter=0L;finalQuestions=emptyList();finalIndex=0
        }
        if(tourId<=0)return
        val epoch=revision;val groupId=group;val sceneId=scene
        worker.execute{
            val result=runCatching{QuestClassroom.educationItems(groupId,tourId)}
            ui.post{
                synchronized(lock){
                    if(epoch!=revision||tour!=tourId||scene!=sceneId||group!=groupId)return@post
                    val payload=result.getOrNull()
                    if(payload==null){loaded=true;statusMessage=result.exceptionOrNull()?.message?: "Учебные задания недоступны";revision++;return@post}
                    lesson=payload.optString("lesson",lesson)
                    val raw=payload.optJSONArray("items")?:JSONArray()
                    items=(0 until raw.length()).mapNotNull{raw.optJSONObject(it)}
                        .filter{it.optInt("scene_id")==scene&&it.optString("kind") in listOf("find","quiz","label")}
                    loaded=true;revision++
                }
            }
        }
    }

    /** Called every OpenXR frame. */
    fun update():Int {
        val now=SystemClock.elapsedRealtime()
        val state=QuestClassroom.state
        if(group>0&&state!=null&&state.optString("status")=="finished"&&state.optInt("tour")==tour&&tour>0){
            val manual=state.optString("test_mode","auto")=="manual"
            if(!manual||state.optBoolean("quiz_started")){
                if(!finalStarted&&now>=finalRetryAfter)startFinal(tour,group,state.optString("lesson"))
            }else if(page==NONE){page=WAITING;statusMessage="Ожидайте запуска итогового теста преподавателем";revision++}
        }
        if(page==FEEDBACK&&!busy&&now>=feedbackUntil){
            if(returnCatalog){page=NONE;revision++}
            else if(finalMode)showFinalNext() else showSceneNext()
        }
        if(page==NONE&&loaded&&!sceneDone&&items.isNotEmpty()){
            val due=if(QuestAudio.hasNarration())QuestAudio.narrationFinished() else now-sceneStarted>=sceneDuration*1000L
            if(due){page=START;statusMessage="";revision++}
        }
        if(page==WAITING&&now/1000L!=lastGazeStamp){lastGazeStamp=now/1000L;revision++}
        return page
    }

    fun mode():Int=update()
    fun actionCount():Int=when(page){
        START->2
        FIND->if(current?.optString("audio").isNullOrBlank())1 else 2
        QUIZ->(current?.optJSONArray("options")?.length()?:0)+1
        INFO->1
        else->0
    }
    fun stamp():String="$revision:$page:${(gazeProgress*20).toInt()}:${SystemClock.elapsedRealtime()/1000L}"
    fun blocksAdvance():Boolean=(tour>0&&!loaded)||(QuestAudio.hasNarration()&&!QuestAudio.narrationFinished())||(loaded&&items.isNotEmpty()&&!sceneDone)||finalMode||page==WAITING
    fun consumeReturnCatalog():Int {if(!returnCatalog)return 0;returnCatalog=false;return 1}

    fun select(action:Int){
        when(page){
            START->if(action==0)startQueue() else skipAll()
            FIND->{
                val hasAudio=!current?.optString("audio").isNullOrBlank()
                if(hasAudio&&action==0)current?.let{QuestAudio.playTask(it.optString("audio"))} else skipCurrent()
            }
            QUIZ->{
                val opts=current?.optJSONArray("options")?:JSONArray()
                if(action in 0 until opts.length())current?.let{submitQuiz(it,action)} else skipCurrent()
            }
            INFO->if(action==0)advanceScene()
        }
    }

    fun gaze(yaw:Float,pitch:Float){
        if(page!=FIND||busy)return
        val now=SystemClock.elapsedRealtime()
        val dyaw=(((yaw-gazeYaw+540f)%360f)-180f)*cos(Math.toRadians(((pitch+gazePitch)*.5).toDouble())).toFloat()
        val dpitch=pitch-gazePitch
        if(gazeSince==0L||sqrt(dyaw*dyaw+dpitch*dpitch)>2.75f){
            gazeYaw=yaw;gazePitch=pitch;gazeSince=now;gazeProgress=0f
        }else{
            gazeProgress=((now-gazeSince)/2000f).coerceIn(0f,1f)
            if(gazeProgress>=1f){val item=current?:return;submitFind(item,yaw,pitch)}
        }
        val bucket=(gazeProgress*20).toInt()
        if(bucket.toLong()!=lastGazeStamp){lastGazeStamp=bucket.toLong();revision++}
    }

    private fun startQueue(){
        queue=items.filter{it.optString("kind") in listOf("find","quiz","label")}
        index=0;finalMode=false;points=0;correct=0;skipped=0;showSceneNext()
    }
    private fun skipAll(){
        skipped+=(queue.size-index).coerceAtLeast(0);sceneDone=true;page=NONE;current=null;QuestAudio.stopTask();revision++
    }
    private fun skipCurrent(){
        if(busy)return
        skipped++;QuestAudio.stopTask()
        if(finalMode){finalIndex++;showFinalNext()}else{index++;showSceneNext()}
    }
    private fun advanceScene(){if(busy)return;QuestAudio.stopTask();index++;showSceneNext()}
    private fun showSceneNext(){
        if(sceneDone){page=NONE;current=null;revision++;return}
        if(index>=queue.size){
            sceneDone=true;page=FEEDBACK;current=null;QuestAudio.stopTask()
            statusMessage="Задания завершены · баллы: $points · верно: $correct · пропущено: $skipped"
            feedbackUntil=SystemClock.elapsedRealtime()+1600;revision++;return
        }
        current=queue[index];showCurrent()
    }
    private fun showCurrent(){
        val item=current?:return
        QuestAudio.stopTask()
        item.optString("audio").takeIf{it.isNotBlank()&&it!="null"}?.let{QuestAudio.playTask(it)}
        gazeSince=0L;gazeProgress=0f
        page=when(item.optString("kind")){"find"->FIND;"quiz"->QUIZ;else->INFO}
        revision++
    }

    private fun submitQuiz(item:JSONObject,answer:Int){
        if(busy)return
        busy=true;QuestAudio.stopTask();page=FEEDBACK;statusMessage="Проверяем ответ…";revision++
        val g=group;val t=tour;val l=lesson
        worker.execute{
            val result=runCatching{QuestClassroom.educationAnswer(g,t,l,item.optInt("id"),answer)}
            ui.post{
                synchronized(lock){
                    if(tour!=t||group!=g||lesson!=l)return@post
                    busy=false
                    val data=result.getOrNull()
                    if(data==null){statusMessage="Ошибка: "+(result.exceptionOrNull()?.message?: "ответ не отправлен");feedbackUntil=SystemClock.elapsedRealtime()+2200;revision++;return@post}
                    val ok=data.optBoolean("correct");if(ok)correct++;points+=data.optInt("points")
                    statusMessage=if(ok)"Правильно!  +${data.optInt("points")} балл." else "Попробуй ещё · ответ неверный"
                    feedbackUntil=SystemClock.elapsedRealtime()+1400;page=FEEDBACK;revision++
                    if(finalMode)finalIndex++ else if(ok)index++
                }
            }
        }
    }

    private fun submitFind(item:JSONObject,yaw:Float,pitch:Float){
        if(busy)return
        busy=true;gazeProgress=1f;QuestAudio.stopTask();page=FEEDBACK;statusMessage="Проверяем попадание…";revision++
        val g=group;val t=tour;val l=lesson
        worker.execute{
            val result=runCatching{QuestClassroom.educationFindAnswer(g,t,l,item.optInt("id"),yaw,pitch)}
            ui.post{
                synchronized(lock){
                    if(tour!=t||group!=g||lesson!=l)return@post
                    busy=false
                    val data=result.getOrNull()
                    if(data==null){statusMessage="Ошибка проверки · наведите прицел и попробуйте снова";feedbackUntil=SystemClock.elapsedRealtime()+1800;revision++;return@post}
                    if(data.optBoolean("correct")){
                        correct++;points+=data.optInt("points");statusMessage="Правильно!  +${data.optInt("points")} балл."
                        index++;feedbackUntil=SystemClock.elapsedRealtime()+1300
                    }else{statusMessage="Попробуй ещё";feedbackUntil=SystemClock.elapsedRealtime()+1300}
                    page=FEEDBACK;revision++
                }
            }
        }
    }

    fun startFinal(tourId:Int,groupId:Int,lessonId:String){
        synchronized(lock){
            if(finalStarted||tourId<=0)return
            finalStarted=true;finalRetryAfter=0L;finalMode=true;busy=true;tour=tourId;group=groupId;lesson=lessonId
            current=null;page=FEEDBACK;feedbackUntil=Long.MAX_VALUE;statusMessage="Загрузка итогового теста…";revision++
        }
        worker.execute{
            val result=runCatching{QuestClassroom.educationItems(groupId,tourId)}
            ui.post{
                synchronized(lock){
                    if(!finalMode||tour!=tourId||group!=groupId||lesson!=lessonId)return@post
                    val payload=result.getOrNull()
                    if(payload==null){
                        busy=false
                        val error=result.exceptionOrNull()?.message?: "Итоговый тест недоступен"
                        finalMode=false;finalStarted=false
                        if(groupId==0){
                            statusMessage=error;returnCatalog=true;feedbackUntil=SystemClock.elapsedRealtime()+2500;page=FEEDBACK
                        }else{
                            statusMessage="Не удалось загрузить тест · повтор через 5 секунд"
                            finalRetryAfter=SystemClock.elapsedRealtime()+5000;page=WAITING
                        }
                        revision++;return@post
                    }
                    busy=false
                    val raw=payload.optJSONArray("items")?:JSONArray()
                    finalQuestions=(0 until raw.length()).mapNotNull{raw.optJSONObject(it)}
                        .filter{it.optInt("scene_id")==0&&it.optString("kind")=="quiz"&&(it.optJSONArray("options")?.length()?:0) in 2..8}
                    lesson=payload.optString("lesson",lessonId);finalIndex=0;points=0;correct=0;skipped=0
                    if(finalQuestions.isEmpty()){finishFinal();return@post}
                    showFinalNext()
                }
            }
        }
    }
    private fun showFinalNext(){
        if(finalIndex>=finalQuestions.size){finishFinal();return}
        current=finalQuestions[finalIndex];showCurrent()
    }
    private fun finishFinal(){
        QuestAudio.stopTask();finalMode=false;busy=false;current=null
        statusMessage="Итоговый тест завершён · правильных: $correct из ${finalQuestions.size} · баллы: $points"
        if(group>0){page=WAITING;statusMessage="Тест завершён · баллы: $points · ожидание следующего занятия"}
        else{page=FEEDBACK;returnCatalog=true;feedbackUntil=SystemClock.elapsedRealtime()+3500}
        revision++
    }

    fun bitmap():Bitmap{
        val bitmap=Bitmap.createBitmap(2048,1024,Bitmap.Config.ARGB_8888)
        val c=Canvas(bitmap);c.scale(2f,2f)
        val p=Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
        val cyan=Color.rgb(92,222,238);val white=Color.WHITE
        fun card(x:Float,y:Float,w:Float,h:Float,selected:Boolean=false){
            p.color=if(selected)Color.rgb(24,103,124) else Color.argb(230,12,43,59)
            c.drawRoundRect(RectF(x,y,x+w,y+h),12f,12f,p)
            p.color=if(selected)cyan else Color.argb(150,83,151,169);p.style=Paint.Style.STROKE;p.strokeWidth=1.5f
            c.drawRoundRect(RectF(x+1,y+1,x+w-1,y+h-1),12f,12f,p);p.style=Paint.Style.FILL
        }
        fun text(value:String,x:Float,y:Float,size:Float,color:Int=white,maxWidth:Float=940f,align:Paint.Align=Paint.Align.LEFT){
            p.color=color;p.textSize=size;p.typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL);p.textAlign=align
            val words=value.replace('\n',' ').split(Regex("\\s+"));val lines=mutableListOf<String>();var line=""
            for(word in words){val next=if(line.isEmpty())word else "$line $word";if(line.isNotEmpty()&&p.measureText(next)>maxWidth){lines.add(line);line=word}else line=next}
            if(line.isNotEmpty())lines.add(line)
            val maxLines=if(size>=20f)2 else 4
            lines.take(maxLines).forEachIndexed{i,s->c.drawText(if(i==maxLines-1&&lines.size>maxLines)s.take(70)+"…" else s,x,y+i*(size*1.25f),p)}
            p.textAlign=Paint.Align.LEFT
        }
        if(page==WAITING){
            card(120f,82f,784f,350f)
            text("MINIVR · ОЖИДАНИЕ",512f,145f,24f,cyan,700f,Paint.Align.CENTER)
            val time=SimpleDateFormat("HH:mm:ss",Locale.getDefault()).format(Date())
            val date=SimpleDateFormat("EEEE, d MMMM yyyy",Locale.getDefault()).format(Date())
            p.textAlign=Paint.Align.CENTER;p.typeface=Typeface.create("sans-serif-light",Typeface.NORMAL);p.textSize=104f;p.color=white;c.drawText(time,512f,285f,p);p.textSize=30f;p.color=cyan;c.drawText(date,512f,345f,p);p.textAlign=Paint.Align.LEFT
            text(statusMessage,512f,405f,20f,white,700f,Paint.Align.CENTER)
            return bitmap
        }
        card(18f,16f,988f,92f)
        val title=when(page){
            START->"Учебные задания"
            FIND->current?.optString("prompt").orEmpty()
            QUIZ->if(finalMode)"Итоговый тест · вопрос ${finalIndex+1}" else "Учебное задание · вопрос ${index+1}"
            INFO->current?.optString("prompt").orEmpty()
            FEEDBACK->statusMessage
            else->"Учебные задания"
        }
        text(title,42f,53f,if(page==FIND)21f else 23f,cyan,800f)
        when(page){
            START->{
                card(846f,31f,62f,58f);text("▶",877f,70f,29f,white,50f,Paint.Align.CENTER)
                card(924f,31f,62f,58f);text("⏭",955f,70f,27f,white,50f,Paint.Align.CENTER)
                text("Задания появятся по одному · удерживайте взгляд 2 секунды",42f,85f,15f,white,760f)
            }
            FIND->{
                val audio=!current?.optString("audio").isNullOrBlank()
                if(audio){card(846f,31f,62f,58f);text("↻",877f,70f,28f,white,50f,Paint.Align.CENTER)}
                card(924f,31f,62f,58f);text("⏭",955f,70f,27f,white,50f,Paint.Align.CENTER)
                text("Найдите объект и удерживайте на нём взгляд 2 секунды",42f,85f,15f,white,780f)
                p.color=Color.argb(220,255,255,255);p.style=Paint.Style.STROKE;p.strokeWidth=3f
                c.drawCircle(512f,256f,19f,p)
                p.color=cyan;p.strokeWidth=6f;c.drawArc(RectF(491f,235f,533f,277f),-90f,360f*gazeProgress,false,p);p.style=Paint.Style.FILL
            }
            QUIZ->{
                val opts=current?.optJSONArray("options")?:JSONArray()
                val prompt=current?.optString("prompt").orEmpty()
                val description=current?.optString("description").orEmpty()
                text(prompt,42f,155f,20f,white,930f)
                if(description.isNotBlank())text(description,42f,190f,15f,white,930f)
                for(i in 0 until opts.length()){
                    val x=if(i%2==0)32f else 520f;val y=250f+(i/2)*62f
                    card(x,y,472f,54f);text("${i+1}. ${opts.optString(i)}",x+16f,y+34f,18f,white,438f)
                }
                card(924f,31f,62f,58f);text("⏭",955f,70f,27f,white,50f,Paint.Align.CENTER)
            }
            INFO->{
                val description=current?.optString("description").orEmpty()
                if(description.isNotBlank())text(description,42f,160f,21f,white,930f)
                card(410f,370f,204f,58f);text("Продолжить",512f,407f,20f,white,180f,Paint.Align.CENTER)
            }
            FEEDBACK->text(statusMessage,512f,285f,27f,white,850f,Paint.Align.CENTER)
        }
        return bitmap
    }
}
