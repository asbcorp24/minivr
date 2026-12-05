"""SpeechKit tab/window for MiniVR. No credentials are persisted."""
import tkinter as tk
from tkinter import ttk, messagebox
import threading
import queue
import tempfile
from pathlib import Path
import io
import requests
from PIL import Image, ImageTk

class TourAudio(tk.Toplevel):
    def __init__(self,parent):
        super().__init__(parent)
        self.title("MiniVR — Озвучивание экскурсий")
        self.geometry("1100x850")
        self.site=tk.StringVar(value=parent.base or parent.site.get())
        self.user=tk.StringVar(value=parent.user.get())
        self.password=tk.StringVar(value=parent.password.get())
        self.key=tk.StringVar()
        self.folder=tk.StringVar()
        self.voice=tk.StringVar(value="filipp")
        self.speed=tk.StringVar(value="1.0")
        self.status=tk.StringVar(value="Войдите на сайт")
        self.session=None
        self.base=None
        self.csrf=""
        self.tours=[]
        self.scenes=[]
        self.scene=None
        self.audio=None
        self.generated_text=None
        self.busy=False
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
        f=ttk.Frame(self,padding=10);f.pack(fill="x")
        f.columnconfigure(1,weight=1)
        for i,(label,var,secret) in enumerate([
            ("Сайт",self.site,False),("Логин сайта",self.user,False),
            ("Пароль сайта",self.password,True),("API-ключ SpeechKit",self.key,True),
            ("Folder ID (необязательно для API-ключа)",self.folder,False),
            ("Голос",self.voice,False),("Скорость",self.speed,False)]):
            ttk.Label(f,text=label).grid(row=i,column=0,sticky="w")
            ttk.Entry(f,textvariable=var,show="*" if secret else "").grid(row=i,column=1,sticky="ew",padx=6,pady=2)
        self.login=ttk.Button(f,text="Подключиться / обновить экскурсии",command=self.connect_site)
        self.login.grid(row=0,column=2,rowspan=3,padx=4)
        self.tourbox=ttk.Combobox(self,state="readonly")
        ttk.Label(self,text="Экскурсия").pack(anchor="w",padx=10)
        self.tourbox.pack(fill="x",padx=10)
        self.tourbox.bind("<<ComboboxSelected>>",self.choose_tour)
        ttk.Label(self,text="Панорама в экскурсии").pack(anchor="w",padx=10)
        self.scenebox=ttk.Combobox(self,state="readonly")
        self.scenebox.pack(fill="x",padx=10)
        self.scenebox.bind("<<ComboboxSelected>>",self.choose_scene)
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
        ttk.Label(self,textvariable=self.status,wraplength=1000,padding=8).pack(fill="x")
        self.refresh()

    def changed(self,event=None):
        self.text.edit_modified(False)
        self.refresh()

    def refresh(self):
        enabled=self.scene is not None and not self.busy
        valid=enabled and self.audio is not None and self.generated_text==self.text.get("1.0","end-1c").strip()
        for i,b in enumerate(self.buttons):
            ok=[enabled,valid,not self.busy,not self.busy,enabled and bool(self.scene.get("scene_audio")) if self.scene else False,valid][i]
            b.configure(state="normal" if ok else "disabled")
        self.login.configure(state="disabled" if self.busy else "normal")
        for w in (self.tourbox,self.scenebox):
            w.configure(state="disabled" if self.busy else "readonly")
        self.text.configure(state="disabled" if self.busy else "normal")

    def run(self,label,fn,done):
        if self.busy:return
        self.busy=True;self.status.set(label);self.refresh()
        def worker():
            try:self.events.put((done,fn(),None))
            except Exception as e:self.events.put((None,None,str(e)))
        threading.Thread(target=worker,daemon=True).start()

    def poll(self):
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

    def connect_site(self):
        base=self.site.get().strip().rstrip("/")
        if not base.startswith("https://"):
            messagebox.showwarning("Сайт","Используйте HTTPS",parent=self);return
        user,password=self.user.get(),self.password.get()
        def work():
            s=requests.Session()
            s.post(base+"/admin/",data={"user":user,"pass":password},timeout=30,allow_redirects=False)
            d=self.response(s.get(base+"/admin/desktop-tour-audio.php",timeout=30,allow_redirects=False))
            return s,d
        def done(v):
            self.stop();self.session,d=v;self.base=base;self.csrf=d["csrf"]
            self.tours=d["tours"];self.scenes=[];self.scene=None;self.audio=None
            self.tourbox["values"]=[f'{x["id"]}: {x["title"]}' for x in self.tours]
            self.tourbox.set("");self.scenebox.set("");self.scenebox["values"]=[]
            self.status.set(f"Экскурсий: {len(self.tours)}")
        self.run("Подключение к сайту…",work,done)

    def choose_tour(self,event=None):
        i=self.tourbox.current()
        if i<0:return
        tid=self.tours[i]["id"]
        self.stop();self.scene=None;self.audio=None
        self.scenebox.set("");self.scenebox["values"]=[]
        def work():
            return self.response(self.session.get(self.base+"/admin/desktop-tour-audio.php",params={"tour_id":tid},timeout=30,allow_redirects=False))
        def done(d):
            self.csrf=d["csrf"];self.scenes=d["scenes"];self.tour_id=tid
            self.scenebox["values"]=[f'{x["id"]}: {x["title"]}'+(" [есть аудио]" if x["scene_audio"] else "") for x in self.scenes]
            self.status.set(f"Панорам: {len(self.scenes)}")
        self.run("Загрузка сцен…",work,done)

    def choose_scene(self,event=None):
        i=self.scenebox.current()
        if i<0:return
        self.stop();self.scene=self.scenes[i];self.audio=None
        self.text.delete("1.0","end")
        self.text.insert("1.0",self.scene.get("audio_description") or self.scene.get("description") or "")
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

    def synthesize(self):
        text=self.text.get("1.0","end-1c").strip()
        key,folder,voice,speed=self.key.get().strip(),self.folder.get().strip(),self.voice.get().strip(),self.speed.get().strip()
        if not key or not text:
            messagebox.showwarning("SpeechKit","Введите API-ключ и текст",parent=self);return
        if len(text)>5000 or len(text.encode("utf-8"))>15000:
            messagebox.showwarning("SpeechKit","Слишком длинный текст для одного запроса v1",parent=self);return
        try:
            if not 0.1<=float(speed)<=3:raise ValueError()
        except ValueError:
            messagebox.showwarning("SpeechKit","Скорость от 0.1 до 3.0",parent=self);return
        self.stop()
        def work():
            data={"text":text,"lang":"ru-RU","voice":voice,"format":"oggopus","speed":speed}
            if folder:data["folderId"]=folder
            with requests.post("https://tts.api.cloud.yandex.net/speech/v1/tts:synthesize",headers={"Authorization":"Api-Key "+key},data=data,timeout=120,stream=True) as r:
                if not r.ok:raise RuntimeError(f"SpeechKit HTTP {r.status_code}: {r.text[:500]}")
                audio=bytearray()
                for chunk in r.iter_content(65536):
                    audio.extend(chunk)
                    if len(audio)>20*1024*1024:raise RuntimeError("Аудио превышает 20 МБ")
            if not audio.startswith(b"OggS"):raise RuntimeError("Ответ не является OGG")
            return bytes(audio)
        def done(audio):
            self.audio=audio;self.generated_text=text
            self.status.set(f"OGG готов ({len(audio)//1024} КБ). Прослушайте и отправьте.")
        self.run("Синтез SpeechKit…",work,done)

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
        if self.generated_text!=self.text.get("1.0","end-1c").strip():return
        scene=self.scene;tid=self.tour_id;audio=self.audio
        if not messagebox.askyesno("Загрузка",f'Отправить основной аудиокомментарий для сцены {scene["id"]}: {scene["title"]}?'+("\nСуществующая запись будет заменена." if scene["scene_audio"] else ""),parent=self):return
        def work():
            return self.response(self.session.post(self.base+"/admin/desktop-tour-audio.php",data={"csrf":self.csrf,"tour_id":tid,"scene_id":scene["id"],"expected_audio":scene["scene_audio"] or ""},files={"audio":("speech.ogg",audio,"audio/ogg")},timeout=120,allow_redirects=False))
        def done(d):
            if int(d["scene_id"])!=int(scene["id"]) or int(d["tour_id"])!=int(tid):raise RuntimeError("Сервер вернул другой ID")
            scene["scene_audio"]=d["scene_audio"]
            i=self.scenebox.current()
            self.scenebox["values"]=[f'{x["id"]}: {x["title"]}'+(" [есть аудио]" if x["scene_audio"] else "") for x in self.scenes]
            self.scenebox.current(i)
            self.status.set("Сохранено на сайте: "+d["scene_audio"])
        self.run("Отправка OGG на сайт…",work,done)

    def close(self):
        if self.busy:
            messagebox.showinfo("MiniVR","Дождитесь окончания текущего запроса",parent=self);return
        self.stop()
        if hasattr(self,"vlc_instance"):self.vlc_instance.release()
        if self.session:self.session.close()
        self.temp.cleanup();self.destroy()
