"""SpeechKit tab/window for MiniVR with local settings."""
import tkinter as tk
from tkinter import ttk, messagebox
import threading
import queue
import tempfile
from pathlib import Path
import io
import base64
import json
import requests
from request_log import request as logged_request, open_window
from site_auth import login_admin
from local_settings import load_settings, save_settings
from PIL import Image, ImageTk

SPEECHKIT_URL = "https://tts.api.cloud.yandex.net/tts/v3/utteranceSynthesis"

def synthesize_v3(text,key,folder,voice,role,speed,context=""):
    hints=[{"voice":voice},{"speed":str(speed)}]
    if role:
        hints.insert(1,{"role":role})
    payload={"text":text,"outputAudioSpec":{"containerAudio":{"containerAudioType":"OGG_OPUS"}},
             "hints":hints,"loudnessNormalizationType":"LUFS","unsafeMode":True}
    headers={"Authorization":"Api-Key "+key,"Content-Type":"application/json"}
    if folder:
        headers["x-folder-id"]=folder
    audio=bytearray()
    with logged_request("SpeechKit",SPEECHKIT_URL,payload,(key,),context) as report:
        with requests.post(SPEECHKIT_URL,headers=headers,json=payload,stream=True,timeout=180,allow_redirects=False) as r:
            report(r.status_code)
            if r.status_code!=200:
                report(r.status_code,r.text)
                raise RuntimeError(f"SpeechKit v3 HTTP {r.status_code}: {r.text[:500]}")
            for line in r.iter_lines():
                if not line:
                    continue
                chunk=json.loads(line)
                if chunk.get("error"):
                    report(r.status_code,chunk)
                    raise RuntimeError("SpeechKit v3: "+str(chunk["error"])[:500])
                result=chunk.get("result") or {}
                data=(result.get("audioChunk") or {}).get("data")
                if data:
                    audio.extend(base64.b64decode(data,validate=True))
                    if len(audio)>20*1024*1024:
                        raise RuntimeError("Аудио превышает 20 МБ")
        if not audio.startswith(b"OggS") or b"OpusHead" not in audio[:256]:
            raise RuntimeError("Ответ не является OGG Opus")
        report(200,{"format":"OGG_OPUS","bytes":len(audio)})
    return bytes(audio)

class TourAudio(tk.Toplevel):
    def __init__(self,parent):
        super().__init__(parent)
        self.title("MiniVR — Озвучивание экскурсий")
        self.geometry("1200x900")
        self.parent_app=parent
        try:
            cfg=load_settings()
        except (OSError, ValueError):
            cfg={}
            messagebox.showwarning("Настройки","Не удалось прочитать файл настроек.",parent=self)
        self.site=tk.StringVar(value=parent.base or parent.site.get())
        self.user=tk.StringVar(value=parent.user.get())
        self.password=tk.StringVar(value=parent.password.get())
        self.key=tk.StringVar(value=cfg.get("api_key",""))
        self.folder=tk.StringVar(value=cfg.get("folder_id",""))
        self.voice=tk.StringVar(value=cfg.get("voice","alexander"))
        self.role=tk.StringVar(value=cfg.get("role","good"))
        self.speed=tk.StringVar(value=cfg.get("speed","1.0"))
        self.status=tk.StringVar(value="Войдите на сайт")
        self.session=None
        self.base=None
        self.csrf=""
        self.tours=[]
        self.scenes=[]
        self.scene=None
        self.audio=None
        self.generated_text=None
        self.generated_settings=None
        self.busy=False
        self.batch_running=False
        self.batch_cancel=threading.Event()
        self.batch_events=queue.Queue()
        self.batch_drafts={}
        self.batch_autosave=tk.BooleanVar(value=cfg.get("audio_batch_autosave","0")=="1")
        self.batch_missing=tk.BooleanVar(value=True)
        self.batch_count=tk.StringVar(value="Выбрано: 0")
        self.events=queue.Queue()
        self.temp=tempfile.TemporaryDirectory(prefix="minivr_audio_")
        self.file=Path(self.temp.name)/"speech.ogg"
        self.photo=None
        self.player=None
        self.build()
        self.after(100,self.poll)
        self.protocol("WM_DELETE_WINDOW",self.close)
        if parent.session is not None:
            self.after(100,self.connect_site)

    def build(self):
        ttk.Button(self,text="Журнал запросов",command=lambda:open_window(self.parent_app)).pack(anchor="e",padx=10,pady=3)
        f=ttk.Frame(self,padding=10);f.pack(fill="x")
        f.columnconfigure(1,weight=1)
        for i,(label,var,secret) in enumerate([
            ("Сайт",self.site,False),("Логин сайта",self.user,False),
            ("Пароль сайта",self.password,True),("API-ключ SpeechKit",self.key,True),
            ("Folder ID (необязательно для API-ключа)",self.folder,False),
            ("Голос",self.voice,False),("Скорость",self.speed,False)]):
            ttk.Label(f,text=label).grid(row=i,column=0,sticky="w")
            ttk.Entry(f,textvariable=var,show="*" if secret else "").grid(row=i,column=1,sticky="ew",padx=6,pady=2)
        ttk.Label(f,text="Амплуа (v3)").grid(row=7,column=0,sticky="w")
        ttk.Combobox(f,textvariable=self.role,values=("good","neutral",""),state="readonly").grid(row=7,column=1,sticky="ew",padx=6,pady=2)
        self.login=ttk.Button(f,text="Подключиться / обновить экскурсии",command=self.connect_site)
        self.login.grid(row=0,column=2,rowspan=3,padx=4)
        ttk.Button(f,text="Сохранить настройки",command=self.persist_settings).grid(row=3,column=2,rowspan=2,padx=4)
        self.tourbox=ttk.Combobox(self,state="readonly")
        ttk.Label(self,text="Экскурсия").pack(anchor="w",padx=10)
        self.tourbox.pack(fill="x",padx=10)
        self.tourbox.bind("<<ComboboxSelected>>",self.choose_tour)
        ttk.Label(self,text="Панорама в экскурсии").pack(anchor="w",padx=10)
        self.scenebox=ttk.Combobox(self,state="readonly")
        self.scenebox.pack(fill="x",padx=10)
        self.scenebox.bind("<<ComboboxSelected>>",self.choose_scene)
        batch=ttk.LabelFrame(self,text="Пакетная озвучка",padding=5);batch.pack(fill="x",padx=10,pady=3)
        row=ttk.Frame(batch);row.pack(fill="x")
        self.batch_list=tk.Listbox(row,height=4,selectmode="extended",exportselection=False)
        scroll=ttk.Scrollbar(row,command=self.batch_list.yview);scroll.pack(side="right",fill="y")
        self.batch_list.configure(yscrollcommand=scroll.set);self.batch_list.pack(side="left",fill="both",expand=True)
        self.batch_list.bind("<<ListboxSelect>>",lambda e:self.update_batch_count())
        row=ttk.Frame(batch);row.pack(fill="x",pady=2)
        self.all_btn=ttk.Button(row,text="Выбрать все",command=self.select_all_batch);self.all_btn.pack(side="left")
        self.none_btn=ttk.Button(row,text="Снять",command=self.clear_batch_selection);self.none_btn.pack(side="left")
        self.missing_btn=ttk.Checkbutton(row,text="Пропускать уже озвученные",variable=self.batch_missing);self.missing_btn.pack(side="left")
        self.auto_btn=ttk.Checkbutton(row,text="Сразу на сайт",variable=self.batch_autosave);self.auto_btn.pack(side="left")
        ttk.Label(row,textvariable=self.batch_count).pack(side="right")
        row=ttk.Frame(batch);row.pack(fill="x")
        self.batch_btn=ttk.Button(row,text="Озвучить выбранные",command=self.start_batch);self.batch_btn.pack(side="left")
        self.batch_save_btn=ttk.Button(row,text="Отправить выбранные OGG",command=lambda:self.start_batch(True));self.batch_save_btn.pack(side="left",padx=4)
        self.batch_stop_btn=ttk.Button(row,text="Остановить",command=self.stop_batch);self.batch_stop_btn.pack(side="right")
        self.batch_progress=ttk.Progressbar(batch,mode="determinate");self.batch_progress.pack(fill="x",pady=2)
        self.picture=ttk.Label(self,text="Выберите панораму",anchor="center")
        self.picture.pack(fill="x",pady=4)
        ttk.Label(self,text="Текст аудиокомментария (можно менять)").pack(anchor="w",padx=10)
        self.text=tk.Text(self,wrap="word",font=("Segoe UI",11),height=10,undo=True)
        self.text.pack(fill="both",expand=True,padx=10,pady=4)
        self.text.bind("<<Modified>>",self.changed)
        f=ttk.Frame(self,padding=8);f.pack(fill="x")
        self.buttons=[]
        for label,cmd in [("Генерировать OGG",self.synthesize),("▶ Прослушать",self.play),
                          ("Пауза / продолжить",self.pause),("Стоп",self.stop),
                          ("Слушать с сайта",self.play_existing),("Отправить на сайт",self.upload)]:
            b=ttk.Button(f,text=label,command=cmd);b.pack(side="left",padx=3);self.buttons.append(b)
        self.depth_btn=ttk.Button(self,text="Карта глубины выбранной панорамы",command=self.open_depth)
        self.depth_btn.pack(anchor="w",padx=10)
        ttk.Label(self,textvariable=self.status,wraplength=1000,padding=8).pack(fill="x")
        for var in (self.voice,self.role,self.speed):
            var.trace_add("write",lambda *_:self.refresh())
        self.refresh()

    def open_depth(self):
        if self.busy or not self.session or not self.scene:return
        from depth_window import DepthWindow
        DepthWindow(self,self.base,self.session,self.scene,self.scene["panorama_id"],self.csrf).grab_set()

    def changed(self,event=None):
        self.text.edit_modified(False)
        self.refresh()

    def refresh(self):
        enabled=self.scene is not None and not self.busy
        valid=enabled and self.audio is not None and self.generated_text==self.text.get("1.0","end-1c").strip() and self.generated_settings==self.settings()
        for i,b in enumerate(self.buttons):
            ok=[enabled,valid,not self.busy,not self.busy,enabled and bool(self.scene.get("scene_audio")) if self.scene else False,valid][i]
            b.configure(state="normal" if ok else "disabled")
        self.depth_btn.configure(state="normal" if enabled else "disabled")
        self.login.configure(state="disabled" if self.busy else "normal")
        for w in (self.tourbox,self.scenebox):
            w.configure(state="disabled" if self.busy else "readonly")
        self.text.configure(state="disabled" if self.busy else "normal")
        for w in (self.batch_list,self.all_btn,self.none_btn,self.missing_btn,self.auto_btn,self.batch_btn,self.batch_save_btn):
            w.configure(state="normal" if self.scenes and not self.busy else "disabled")
        self.batch_stop_btn.configure(state="normal" if self.batch_running else "disabled")

    def run(self,label,fn,done):
        if self.busy:return
        self.busy=True;self.status.set(label);self.refresh()
        def worker():
            try:self.events.put((done,fn(),None))
            except Exception as e:self.events.put((None,None,str(e)))
        threading.Thread(target=worker,daemon=True).start()

    def poll(self):
        self.poll_batch()
        try:
            done,result,error=self.events.get_nowait()
            self.busy=False
            if error:
                self.status.set("Ошибка: "+error)
                messagebox.showerror("MiniVR",error,parent=self)
            else:
                try:done(result)
                except Exception as e:messagebox.showerror("MiniVR",str(e),parent=self)
            self.refresh()
        except queue.Empty:pass
        self.after(100,self.poll)

    @staticmethod
    def response(r):
        try:d=r.json()
        except ValueError:raise RuntimeError(f"Сайт вернул HTTP {r.status_code}, не JSON. Проверьте установку API.")
        if not r.ok or d.get("error"):raise RuntimeError(d.get("error") or f"HTTP {r.status_code}")
        return d

    def persist_settings(self, quiet=False):
        try:
            path=save_settings(api_key=self.key.get(),folder_id=self.folder.get(),voice=self.voice.get(),role=self.role.get(),speed=self.speed.get(),audio_batch_autosave="1" if self.batch_autosave.get() else "0",site=self.site.get(),user=self.user.get(),password=self.password.get())
            self.parent_app.site.set(self.site.get())
            self.parent_app.user.set(self.user.get())
            self.parent_app.password.set(self.password.get())
            if not quiet:self.status.set(f"Настройки сохранены: {path}")
            return True
        except (OSError, ValueError) as e:
            messagebox.showerror("Настройки",f"Не удалось сохранить настройки: {e}",parent=self)
            return False

    def connect_site(self):
        if not self.confirm_discard_batch():return
        base=self.site.get().strip().rstrip("/")
        if not base.startswith("https://"):
            messagebox.showwarning("Сайт","Используйте HTTPS",parent=self);return
        user,password=self.user.get(),self.password.get()
        self.persist_settings(quiet=True)
        def work():
            s=requests.Session()
            try:
                login_admin(s,base,user,password)
                d=self.response(s.get(base+"/admin/desktop-tour-audio.php",timeout=30,allow_redirects=False))
                return s,d
            except Exception:
                s.close()
                raise
        def done(v):
            self.stop()
            if self.session:self.session.close()
            self.session,d=v;self.base=base;self.csrf=d["csrf"]
            self.tours=d["tours"];self.scenes=[];self.scene=None;self.audio=None
            self.batch_drafts.clear();self.clear_batch_selection();self.refresh_batch_list()
            self.tourbox["values"]=[f'{x["id"]}: {x["title"]}' for x in self.tours]
            self.tourbox.set("");self.scenebox.set("");self.scenebox["values"]=[]
            self.status.set(f"Экскурсий: {len(self.tours)}")
        self.run("Подключение к сайту…",work,done)

    def choose_tour(self,event=None):
        i=self.tourbox.current()
        if i<0:return
        if not self.confirm_discard_batch():
            self.tourbox.current(next((j for j,t in enumerate(self.tours) if t["id"]==getattr(self,"tour_id",None)),0));return
        tid=self.tours[i]["id"]
        self.stop();self.scene=None;self.audio=None
        self.batch_drafts.clear();self.scenes=[];self.clear_batch_selection();self.refresh_batch_list()
        self.scenebox.set("");self.scenebox["values"]=[]
        def work():
            return self.response(self.session.get(self.base+"/admin/desktop-tour-audio.php",params={"tour_id":tid},timeout=30,allow_redirects=False))
        def done(d):
            self.csrf=d["csrf"];self.scenes=d["scenes"];self.tour_id=tid
            self.scenebox["values"]=[f'{x["id"]}: {x["title"]}'+(" [есть аудио]" if x["scene_audio"] else "") for x in self.scenes]
            self.refresh_batch_list()
            self.status.set(f"Панорам: {len(self.scenes)}")
        self.run("Загрузка сцен…",work,done)

    def choose_scene(self,event=None):
        i=self.scenebox.current()
        if i<0:return
        self.stop();self.scene=self.scenes[i];self.audio=None
        self.text.delete("1.0","end")
        self.text.insert("1.0",self.scene.get("audio_description") or self.scene.get("description") or "")
        draft=self.batch_drafts.get(self.scene["id"])
        if draft:
            self.audio=Path(draft[0]).read_bytes();self.generated_text=draft[1];self.generated_settings=draft[2]
        self.picture.configure(image="",text="Загрузка изображения…")
        scene=self.scene
        def work():
            for path in (scene.get("preview"),scene.get("image")):
                if not path:continue
                try:
                    from urllib.parse import urljoin
                    r=requests.get(urljoin(self.base+"/",path),timeout=20);r.raise_for_status()
                    with Image.open(io.BytesIO(r.content)) as im:
                        im.thumbnail((850,210));return im.convert("RGB")
                except Exception:continue
            return None
        def done(im):
            if im:
                self.photo=ImageTk.PhotoImage(im);self.picture.configure(image=self.photo,text="")
            else:self.picture.configure(image="",text="Изображение недоступно")
            self.status.set("Есть аудио на сайте" if scene.get("scene_audio") else "Аудио на сайте отсутствует")
        self.run("Загрузка изображения…",work,done)

    def settings(self):
        return (self.voice.get().strip(),self.role.get().strip(),self.speed.get().strip())

    def synthesize(self):
        text=self.text.get("1.0","end-1c").strip()
        key,folder=self.key.get().strip(),self.folder.get().strip()
        settings=self.settings()
        voice,role,speed=settings
        if not key or not text or not voice:
            messagebox.showwarning("SpeechKit","Введите API-ключ, голос и текст",parent=self);return
        if len(text)>5000:
            messagebox.showwarning("SpeechKit","Максимум 5000 символов для одного запроса v3",parent=self);return
        try:
            if not 0.1<=float(speed)<=3:raise ValueError()
        except ValueError:
            messagebox.showwarning("SpeechKit","Скорость от 0.1 до 3.0",parent=self);return
        self.persist_settings(quiet=True)
        self.stop()
        self.audio=None
        self.generated_text=None
        self.generated_settings=None
        context=f"Сцена {self.scene['id']}: {self.scene['title']}"
        def work():
            return synthesize_v3(text,key,folder,voice,role,speed,context=context)
        def done(audio):
            self.audio=audio;self.generated_text=text;self.generated_settings=settings
            self.status.set(f"OGG v3 готов ({len(audio)//1024} КБ). Прослушайте и отправьте.")
        self.run("Синтез SpeechKit v3…",work,done)

    def play_bytes(self,data):
        self.stop()
        try:
            import vlc
            self.file.write_bytes(data)
            if not hasattr(self,"vlc_instance"):self.vlc_instance=vlc.Instance("--no-video")
            self.player=self.vlc_instance.media_player_new()
            self.player.set_media(self.vlc_instance.media_new(str(self.file)))
            if self.player.play()==-1:raise RuntimeError("Не удалось воспроизвести")
        except Exception as e:
            messagebox.showerror("Плеер","Установите VLC Media Player той же разрядности, что Python. "+str(e),parent=self)

    def play(self):
        if self.audio:self.play_bytes(self.audio)

    def pause(self):
        if self.player:self.player.pause()

    def stop(self):
        if self.player:
            self.player.stop();self.player.release();self.player=None

    def play_existing(self):
        from urllib.parse import urljoin
        url=urljoin(self.base+"/",self.scene["scene_audio"])
        def work():
            r=requests.get(url,timeout=40);r.raise_for_status();return r.content
        self.run("Загрузка аудио с сайта…",work,self.play_bytes)

    def upload(self):
        if not self.audio or self.generated_text!=self.text.get("1.0","end-1c").strip() or self.generated_settings!=self.settings():return
        scene=self.scene;tid=self.tour_id;audio=self.audio
        if not messagebox.askyesno("Загрузка",f'Отправить основной аудиокомментарий для сцены {scene["id"]}: {scene["title"]}?'+("\nСуществующая запись будет заменена." if scene["scene_audio"] else ""),parent=self):return
        def work():
            return self.response(self.session.post(self.base+"/admin/desktop-tour-audio.php",data={"csrf":self.csrf,"tour_id":tid,"scene_id":scene["id"],"expected_audio":scene["scene_audio"] or ""},files={"audio":("speech.ogg",audio,"audio/ogg")},timeout=120,allow_redirects=False))
        def done(d):
            if int(d["scene_id"])!=int(scene["id"]) or int(d["tour_id"])!=int(tid):raise RuntimeError("Сервер вернул другой ID")
            scene["scene_audio"]=d["scene_audio"]
            self.batch_drafts.pop(scene["id"],None)
            self.refresh_batch_list()
            i=self.scenebox.current()
            self.scenebox["values"]=[f'{x["id"]}: {x["title"]}'+(" [есть аудио]" if x["scene_audio"] else "") for x in self.scenes]
            self.scenebox.current(i)
            self.status.set("Сохранено на сайте: "+d["scene_audio"])
        self.run("Отправка OGG на сайт…",work,done)

    def confirm_discard_batch(self):
        return not self.batch_drafts or messagebox.askyesno("Черновики OGG","Несохранённые пакетные OGG будут потеряны. Продолжить?",parent=self)

    def update_batch_count(self):
        self.batch_count.set(f"Выбрано: {len(self.batch_list.curselection())}")

    def clear_batch_selection(self):
        self.batch_list.selection_clear(0,"end")
        self.update_batch_count()

    def select_all_batch(self):
        self.batch_list.selection_set(0,"end")
        self.update_batch_count()

    def refresh_batch_list(self):
        selected=set(self.batch_list.curselection())
        self.batch_list.configure(state="normal")
        self.batch_list.delete(0,"end")
        for i,scene in enumerate(self.scenes):
            state=" [OGG готов]" if scene["id"] in self.batch_drafts else (" [есть аудио]" if scene.get("scene_audio") else "")
            self.batch_list.insert("end",f'{scene["id"]}: {scene["title"]}'+state)
            if i in selected:self.batch_list.selection_set(i)
        self.update_batch_count()
        if self.busy:self.batch_list.configure(state="disabled")

    def stop_batch(self):
        self.batch_cancel.set()
        self.status.set("Остановка после текущего запроса…")

    def start_batch(self, upload_only=False):
        if self.busy or not self.session:return
        rows=[dict(self.scenes[i]) for i in self.batch_list.curselection()]
        if upload_only:
            rows=[r for r in rows if r["id"] in self.batch_drafts]
        elif self.batch_missing.get():
            rows=[r for r in rows if not r.get("scene_audio")]
        if not rows:
            messagebox.showwarning("Озвучка","Нет выбранных сцен для обработки.",parent=self);return
        key,folder=self.key.get().strip(),self.folder.get().strip()
        settings=self.settings()
        voice,role,speed=settings
        if not upload_only:
            try:
                if not key or not voice or not 0.1<=float(speed)<=3:raise ValueError()
            except ValueError:
                messagebox.showwarning("SpeechKit","Укажите API-ключ, голос и скорость 0.1–3.0",parent=self);return
        save_now=upload_only or self.batch_autosave.get()
        msg=f"Обработать {len(rows)} сцен?"
        if not upload_only:msg+="\nСинтез SpeechKit платный."
        if save_now:msg+="\nСуществующие записи выбранных сцен могут быть заменены."
        if not upload_only and any(row["id"] in self.batch_drafts for row in rows):msg+="\nРанее созданные черновики выбранных сцен будут заменены."
        if not messagebox.askyesno("Пакетная озвучка",msg,parent=self):return
        if not self.persist_settings(quiet=True):return
        self.stop()
        session,base,csrf,tid=self.session,self.base,self.csrf,self.tour_id
        drafts=dict(self.batch_drafts)
        self.batch_cancel.clear();self.batch_running=True;self.busy=True
        self.batch_progress.configure(maximum=len(rows),value=0)
        self.refresh()
        def worker():
            generated=saved=failed=0
            errors=[]
            for i,row in enumerate(rows,1):
                if self.batch_cancel.is_set():break
                rid=row["id"]
                self.batch_events.put(("progress",(i,len(rows),row["title"])))
                try:
                    if upload_only:
                        path,text,params=drafts[rid]
                        audio=Path(path).read_bytes()
                    else:
                        text=(row.get("audio_description") or row.get("description") or "").strip()
                        if not text or len(text)>5000:raise ValueError("Нет текста или превышен лимит 5000 символов")
                        audio=synthesize_v3(text,key,folder,voice,role,speed,context=f"Сцена {rid}: {row['title']}")
                        path=Path(self.temp.name)/f"scene-{rid}.ogg"
                        path.write_bytes(audio)
                        self.batch_events.put(("draft",(rid,(path,text,settings))))
                        generated+=1
                    if self.batch_cancel.is_set():break
                    if save_now:
                        d=self.response(session.post(base+"/admin/desktop-tour-audio.php",data={"csrf":csrf,"tour_id":tid,"scene_id":rid,"expected_audio":row.get("scene_audio") or ""},files={"audio":("speech.ogg",audio,"audio/ogg")},timeout=120,allow_redirects=False))
                        if int(d["scene_id"])!=int(rid) or int(d["tour_id"])!=int(tid):raise RuntimeError("Сервер вернул другой ID")
                        self.batch_events.put(("saved",(rid,d["scene_audio"])))
                        saved+=1
                except Exception as e:
                    failed+=1
                    errors.append(f'{rid}: {row["title"]}: {e}')
                self.batch_events.put(("completed",i))
            self.batch_events.put(("done",(generated,saved,failed,errors)))
        threading.Thread(target=worker,daemon=True).start()

    def poll_batch(self):
        try:
            while True:
                kind,value=self.batch_events.get_nowait()
                if kind=="progress":
                    i,total,title=value
                    self.status.set(f"{i}/{total}: {title}")
                elif kind=="draft":
                    rid,draft=value;self.batch_drafts[rid]=draft
                    if self.scene and self.scene["id"]==rid:
                        self.audio=Path(draft[0]).read_bytes()
                        self.generated_text=draft[1];self.generated_settings=draft[2]
                    self.refresh_batch_list()
                elif kind=="saved":
                    rid,path=value
                    for row in self.scenes:
                        if row["id"]==rid:row["scene_audio"]=path
                    self.batch_drafts.pop(rid,None)
                    self.refresh_batch_list()
                    i=self.scenebox.current()
                    self.scenebox["values"]=[f'{x["id"]}: {x["title"]}'+(" [есть аудио]" if x["scene_audio"] else "") for x in self.scenes]
                    if i>=0:self.scenebox.current(i)
                elif kind=="completed":self.batch_progress.configure(value=value)
                elif kind=="done":
                    generated,saved,failed,errors=value
                    self.batch_running=False;self.busy=False
                    self.refresh()
                    self.status.set(f"{'Остановлено' if self.batch_cancel.is_set() else 'Готово'}: создано {generated}, загружено {saved}, ошибок {failed}")
                    if errors:messagebox.showwarning("Пакетная озвучка","\n".join(errors[:20]),parent=self)
        except queue.Empty:pass

    def close(self):
        if self.batch_running:
            self.stop_batch();return
        if not self.busy and not self.confirm_discard_batch():return
        if self.busy:
            messagebox.showinfo("MiniVR","Дождитесь окончания текущего запроса",parent=self);return
        if not self.persist_settings(quiet=True):
            if not messagebox.askyesno("Настройки","Закрыть без сохранения настроек?",parent=self):return
        self.stop()
        if hasattr(self,"vlc_instance"):self.vlc_instance.release()
        if self.session:self.session.close()
        self.temp.cleanup();self.destroy()
