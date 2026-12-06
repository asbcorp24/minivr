"""Depth generation window shared by description and tour audio editors."""
import io
import json
import queue
import threading
import time
import tkinter as tk
from tkinter import ttk,messagebox
from urllib.parse import urljoin
from PIL import Image,ImageTk
import requests

class DepthWindow(tk.Toplevel):
    def __init__(self,parent,base,session,row,panorama_id,csrf):
        super().__init__(parent)
        self.title("MiniVR — карта глубины")
        self.geometry("760x720")
        self.base,self.session,self.row,self.pid,self.csrf=base,session,row,panorama_id,csrf
        self.busy=False;self.result=None;self.events=queue.Queue();self.image=None;self.photo=None;self.preview_photo=None
        self.device=tk.StringVar(value="auto");self.status=tk.StringVar(value="Готов к генерации 2048 × 1024")
        self.clock=tk.StringVar();self.progress=tk.DoubleVar();self.started=0;self.tile_started=None;self.times=[];self.last=None
        ttk.Label(self,text=row.get("title",""),wraplength=700).pack(pady=5)
        top=ttk.Frame(self);top.pack(fill="x",padx=10)
        ttk.Label(top,text="Устройство:").pack(side="left")
        ttk.Combobox(top,textvariable=self.device,values=("auto","cuda","cpu"),state="readonly",width=10).pack(side="left",padx=5)
        self.gen=ttk.Button(top,text="Генерировать 2048 × 1024",command=self.generate);self.gen.pack(side="left")
        self.upload=ttk.Button(top,text="Отправить на сайт",command=self.save,state="disabled");self.upload.pack(side="left",padx=5)
        ttk.Progressbar(self,maximum=11,variable=self.progress).pack(fill="x",padx=10,pady=5)
        ttk.Label(self,textvariable=self.status,wraplength=720).pack()
        ttk.Label(self,textvariable=self.clock).pack()
        self.map=tk.Canvas(self,width=640,height=320,bg="#222",highlightthickness=0);self.map.pack(pady=5)
        ttk.Label(self,text="Жёлтый — текущий участок, зелёный — готов, серый — общая карта").pack()
        self.preview=ttk.Label(self,text="Предпросмотр карты глубины");self.preview.pack(pady=5)
        self.protocol("WM_DELETE_WINDOW",self.close);self.after(100,self.poll)
    def set_busy(self,busy):
        self.busy=busy
        self.gen.configure(state="disabled" if busy else "normal")
        self.upload.configure(state="normal" if not busy and self.result else "disabled")
    def run(self,fn,kind):
        self.set_busy(True)
        def work():
            try:self.events.put((kind,fn()))
            except Exception as exc:self.events.put(("error",str(exc)))
        threading.Thread(target=work,daemon=True).start()
    def generate(self):
        if self.busy:return
        self.result=None;self.preview.configure(image="",text="Предпросмотр карты глубины")
        self.progress.set(0);self.started=time.monotonic();self.times=[];self.last=None;self.tile_started=None
        self.status.set("Загрузка оригинальной панорамы и модели…")
        device=self.device.get()
        def work():
            from depth_local import load_estimator,generate_depth,apply_adaptive_bands
            url=urljoin(self.base+"/",self.row["image"])
            with requests.get(url,timeout=90,stream=True) as r:
                r.raise_for_status();data=bytearray()
                for chunk in r.iter_content(1024*1024):
                    data.extend(chunk)
                    if len(data)>100*1024*1024:raise RuntimeError("Панорама превышает 100 МБ")
            with Image.open(io.BytesIO(data)) as source:im=source.convert("RGB")
            self.events.put(("image",im.resize((640,320),Image.Resampling.LANCZOS)))
            estimator,backend=load_estimator(device)
            self.events.put(("status","Модель загружена: "+backend))
            depth=generate_depth(im,estimator,lambda *args:self.events.put(("progress",args)))
            del estimator
            return apply_adaptive_bands(im,depth,device,lambda s:self.events.put(("status",s)))
        self.run(work,"generated")
    def save(self):
        if self.busy or self.result is None:return
        if not messagebox.askyesno("Карта глубины","Заменить карту выбранной панорамы? Она обновится во всех экскурсиях, где используется.",parent=self):return
        image=self.result
        def work():
            from depth_local import png_bytes
            # Existing authenticated uploader preserves the other panorama effects.
            r=self.session.post(self.base+"/admin/depth-upload.php",data={"id":self.pid,"desktop_csrf":self.csrf,"groups":12,"thresholds":json.dumps(image.info["thresholds"]),"skySeparate":"1" if image.info.get("sky_separate") else "0"},files={"depth":("depth.png",png_bytes(image),"image/png")},timeout=90,allow_redirects=False)
            d=r.json()
            if not r.ok or not d.get("ok"):raise RuntimeError(d.get("error","Ошибка загрузки"))
            return d["url"]
        self.status.set("Сохранение на сервере…");self.run(work,"saved")
    def draw(self,rect,finished):
        self.map.delete("all")
        if self.photo:self.map.create_image(0,0,image=self.photo,anchor="nw")
        def box(r,color):
            x,y,w,h=r[:4]
            for shift in (-2048,0,2048):
                a,b=(x+shift)*640/2048,(x+shift+w)*640/2048
                if b<=0 or a>=640:continue
                self.map.create_rectangle(a,y*320/1024,b,(y+h)*320/1024,outline=color,width=3)
        for r in finished:box(r,"#24d56b" if r[4] else "#aaaaaa")
        if rect:box(rect,"#ffcf00")
    def poll(self):
        try:
            while True:
                kind,value=self.events.get_nowait()
                if kind=="image":
                    self.photo=ImageTk.PhotoImage(value);self.draw(None,[])
                elif kind=="status":self.status.set(value)
                elif kind=="progress":
                    label,done,rect,finished=value
                    now=time.monotonic()
                    if rect:self.tile_started=now
                    elif self.tile_started is not None:
                        self.times.append(now-self.tile_started);self.tile_started=None
                    self.last=(rect,len(finished));self.progress.set(done);self.status.set(label+f" · {round(done/11*100)}%");self.draw(rect,finished)
                elif kind=="generated":
                    self.result=value;im=value.copy();im.thumbnail((420,210))
                    self.preview_photo=ImageTk.PhotoImage(im);self.preview.configure(image=self.preview_photo,text="")
                    self.status.set(value.info.get("depth_quality","Карта готова")+". Проверьте и отправьте на сайт.");self.set_busy(False)
                elif kind=="saved":
                    self.progress.set(11);self.status.set("Сохранено: "+value);self.set_busy(False)
                elif kind=="error":
                    self.status.set("Ошибка: "+value);self.set_busy(False);messagebox.showerror("Карта глубины",value,parent=self)
        except queue.Empty:pass
        if self.busy and self.started:
            elapsed=int(time.monotonic()-self.started);remaining="расчёт…"
            if self.times and self.last:
                rect,finished=self.last;avg=sum(self.times)/len(self.times)
                left=max(0,8-finished-(1 if rect else 0))*avg
                if rect and self.tile_started is not None:left+=max(0,avg-(time.monotonic()-self.tile_started))
                remaining=f"≈ {int(left)} с (без загрузки)"
            self.clock.set(f"Прошло: {elapsed//60} мин {elapsed%60} с · Осталось: {remaining}")
        self.after(100,self.poll)
    def close(self):
        if not self.busy:self.destroy()
        else:messagebox.showinfo("MiniVR","Генерация ещё выполняется",parent=self)
