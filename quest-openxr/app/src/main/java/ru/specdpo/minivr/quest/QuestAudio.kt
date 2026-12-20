package ru.specdpo.minivr.quest

import android.media.MediaPlayer
import android.media.AudioAttributes
import android.os.Handler
import android.os.Looper
import java.util.concurrent.Executors

internal object QuestAudio {
 private val ui=Handler(Looper.getMainLooper())
 private val worker=Executors.newSingleThreadExecutor()
 private var music:MediaPlayer?=null
 private var voice:MediaPlayer?=null
 private var musicReady=false
 private var voiceReady=false
 private var active=false
 private var userPaused=false
 private var teacherActive=false
 fun teacherVoice(value:Boolean){ui.post{teacherActive=value;sync()}}
 private var gain=1f
 @Volatile private var narrationPosition=-1f
 @Volatile private var narrationPresent=false
 @Volatile private var narrationComplete=false
 private var taskPlayer:MediaPlayer?=null
 fun sceneTime():Float=narrationPosition
 fun hasNarration():Boolean=narrationPresent
 fun narrationFinished():Boolean=narrationPresent&&narrationComplete
 fun stopTask(){ui.post{val p=taskPlayer;taskPlayer=null;runCatching{p?.stop()};release(p)}}
 fun playTask(path:String?){
  ui.post{
   val old=taskPlayer;taskPlayer=null;runCatching{old?.stop()};release(old)
   val url=QuestBridge.audioUrl(path)?:return@post
   val p=MediaPlayer();taskPlayer=p
   try{
    p.setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
    p.setDataSource(url)
    p.setOnPreparedListener{if(taskPlayer===p)runCatching{p.start()}}
    p.setOnCompletionListener{if(taskPlayer===p){taskPlayer=null;release(p)}}
    p.setOnErrorListener{_,_,_->if(taskPlayer===p){taskPlayer=null;release(p)};true}
    p.prepareAsync()
   }catch(_:Exception){if(taskPlayer===p)taskPlayer=null;release(p)}
  }
 }
 private fun updateClock(){
  narrationPosition=if(active&&!userPaused&&!teacherActive&&voiceReady)runCatching{
   val p=voice
   if(p!=null&&p.isPlaying)p.currentPosition/1000f else -1f
  }.getOrDefault(-1f) else -1f
 }
 private val clockTick=object:Runnable{
  override fun run(){updateClock();if(voice!=null)ui.postDelayed(this,25L)}
 }
 private fun startClock(){ui.removeCallbacks(clockTick);updateClock();if(voice!=null)ui.postDelayed(clockTick,25L)}

 fun pauseByUser(value:Boolean){ui.post{userPaused=value;sync()}}
 fun adjustVolume(delta:Float){ui.post{gain=(gain+delta).coerceIn(0f,1f);volume()}}
 @Volatile private var trackId=0
 @Volatile private var musicPaused=false
 @Volatile private var musicTitle="Музыка"
 fun label()=musicTitle+if(musicPaused) " · пауза" else ""
 fun musicControl(delta:Int){worker.execute{val tracks=QuestBridge.musicTracks();if(tracks.isEmpty())return@execute;ui.post{
  if(delta==0 && music!=null){musicPaused=!musicPaused;sync()}else{
   val at=tracks.indexOfFirst{it.optInt("id")==trackId};val row=tracks[Math.floorMod(if(at<0)0 else at+delta,tracks.size)]
   val url=QuestBridge.audioUrl(row.optString("file_path"));if(url!=null){request++;trackId=row.optInt("id");musicTitle=row.optString("title");musicPaused=false;load(url,false)}
  }
 }}}
 private var request=0
 private fun release(p:MediaPlayer?){runCatching{p?.release()}}
 private fun volume(){runCatching{val v=(if((voiceReady&&active)||teacherActive).18f else 1f)*gain;music?.setVolume(v,v);voice?.setVolume(gain,gain)}}
 private fun sync(){runCatching{if(musicReady){if(active&&!musicPaused)music?.start() else music?.pause()}};runCatching{if(voiceReady){if(active&&!userPaused&&!teacherActive)voice?.start() else voice?.pause()}};volume();updateClock()}
 private fun load(url:String, narration:Boolean){
  val p=MediaPlayer()
  if(narration){release(voice);voice=p;voiceReady=false}else{release(music);music=p;musicReady=false}
  fun current()=if(narration)voice===p else music===p
  fun end(){if(!current())return;if(narration){voice=null;voiceReady=false;narrationComplete=true;startClock()}else{music=null;musicReady=false;trackId=0};release(p);volume()}
  try{
   p.setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(if(narration)AudioAttributes.CONTENT_TYPE_SPEECH else AudioAttributes.CONTENT_TYPE_MUSIC).build())
   p.setDataSource(url);p.isLooping=!narration
   p.setOnPreparedListener{if(current()){if(narration)voiceReady=true else musicReady=true;sync();if(narration)startClock()}}
   p.setOnCompletionListener{end()};p.setOnErrorListener{_,_,_->end();true};p.prepareAsync()
  }catch(_:Exception){end()}
 }
 fun enter(path:String?,id:Int){narrationPosition=-1f;val narrationUrl=QuestBridge.audioUrl(path);narrationPresent=narrationUrl!=null;narrationComplete=!narrationPresent;ui.post{
  release(voice);voice=null;voiceReady=false;startClock();volume()
  narrationUrl?.let{load(it,true)}
  if(id>0&&id!=trackId){trackId=id;val token=++request
   worker.execute{val url=QuestBridge.audioUrl(QuestBridge.soundtrack(id));ui.post{if(token==request){if(url!=null)load(url,false)else trackId=0}}}
  }
 }}
 fun state(state:Int){ui.post{
  active=state==1
  if(state==2){request++;trackId=0;release(music);release(voice);music=null;voice=null;musicReady=false;voiceReady=false;narrationPresent=false;narrationComplete=false;val t=taskPlayer;taskPlayer=null;release(t);startClock()}
  else sync()
 }}
}
