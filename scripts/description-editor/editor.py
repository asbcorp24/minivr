"""MiniVR educational description editor. Python 3.10+, Pillow."""
import tkinter as tk
from tkinter import ttk, messagebox
import requests
from request_log import open_window
from site_auth import login_admin
from local_settings import load_settings, save_settings
import urllib.request
from urllib.parse import urljoin, quote
import json
import io
import re
import queue
import threading
from PIL import Image, ImageTk

MODEL = "oxw/saiga_yandexgpt_8b:q4_k_m"
from description_generation import SYSTEM, generate, panorama_topic, batch_generate


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("MiniVR — редактор образовательных описаний")
        self.geometry("1400x920")
        self.minsize(950,650)
        try:
            cfg = load_settings()
        except (OSError, ValueError):
            cfg = {}
            messagebox.showwarning("Настройки", "Не удалось прочитать файл настроек.")
        self.user = tk.StringVar(value=cfg.get("user","admin"))
        self.password = tk.StringVar(value=cfg.get("password",""))
        self.session = None
        self.base = None
        self.csrf = ""
        self.site = tk.StringVar(value=cfg.get("site","https://vr.specdpo.ru"))
        self.ollama = tk.StringVar(value=cfg.get("ollama","http://127.0.0.1:11434"))
        self.model = tk.StringVar(value=cfg.get("model",MODEL))
        self.default_prompt = cfg.get("default_prompt", SYSTEM).strip() or SYSTEM
        from vision import PLACE_PROMPT
        self.place_prompt = (cfg.get("place_prompt") or PLACE_PROMPT).strip() or PLACE_PROMPT
        self.search_key = tk.StringVar(value=cfg.get("vision_search_api_key",""))
        self.search_folder = tk.StringVar(value=cfg.get("vision_search_folder_id","b1gveqvh0ktms1vf7r6s"))
        self.vision_key = tk.StringVar(value=cfg.get("vision_api_key", ""))
        self.vision_folder = tk.StringVar(value=cfg.get("vision_folder_id", "b1gveqvh0ktms1vf7r6s"))
        self.target_length = tk.StringVar(value=cfg.get("target_length", "2000"))
        self.auto_topic = tk.BooleanVar(value=cfg.get("auto_topic","1")=="1")
        self.batch_autosave = tk.BooleanVar(value=cfg.get("batch_autosave","0")=="1")
        self.drafts = {}
        self.batch_cancel = threading.Event()
        self.batch_running = False
        self.batch_errors = []
        self.selection_count = tk.StringVar(value="Выбрано: 0")
        self.search = tk.StringVar()
        self.name = tk.StringVar()
        self.status = tk.StringVar(value="Подключитесь к сайту")
        self.count = tk.StringVar()
        self.sync_audio = tk.BooleanVar(value=False)
        self.empty_only = tk.BooleanVar(value=False)
        self.events = queue.Queue()
        self.rows = []
        self.current = None
        self.busy = False
        self.dirty = False
        self.loading = False
        self.image_token = 0
        self.photo = None
        self.build()
        self.after(80,self.poll)
        self.protocol("WM_DELETE_WINDOW", self.close)

    def build(self):
        top = ttk.Frame(self,padding=8)
        top.pack(fill="x")
        top.columnconfigure(1,weight=1)
        for i,(label,var) in enumerate([("Сайт",self.site),("Логин",self.user),("Пароль",self.password),("Ollama URL",self.ollama),("Модель",self.model)]):
            ttk.Label(top,text=label).grid(row=i,column=0,sticky="w")
            ttk.Entry(top,textvariable=var,show="*" if var is self.password else "").grid(row=i,column=1,sticky="ew",padx=5,pady=2)
        self.open_btn = ttk.Button(top,text="Подключиться / обновить",command=self.open_db)
        self.open_btn.grid(row=0,column=2)
        ttk.Button(top,text="Озвучивание экскурсий",command=self.open_tour_audio).grid(row=1,column=2,rowspan=2,padx=5)
        ttk.Button(top,text="Сохранить настройки",command=self.persist_settings).grid(row=3,column=2,rowspan=2,padx=5)
        ttk.Button(top,text="Журнал запросов",command=lambda:open_window(self)).grid(row=5,column=2,sticky="e")
        generation = ttk.Frame(top)
        generation.grid(row=5,column=0,columnspan=2,sticky="ew",pady=(6,0))
        ttk.Button(generation,text="Промпт по умолчанию…",command=self.edit_prompt).pack(side="left",padx=(0,12))
        ttk.Label(generation,text="Длина текста (символов):").pack(side="left")
        self.length_entry=ttk.Spinbox(generation,from_=100,to=12000,increment=100,textvariable=self.target_length,width=9)
        self.length_entry.pack(side="left",padx=5)
        self.target_length.trace_add("write",lambda *_:self.update_count() if hasattr(self,"desc") else None)
        split = ttk.Panedwindow(self,orient="horizontal")
        split.pack(fill="both",expand=True,padx=8,pady=5)
        left = ttk.Frame(split,width=300)
        right = ttk.Frame(split,padding=5)
        split.add(left,weight=1)
        split.add(right,weight=4)
        ttk.Entry(left,textvariable=self.search).pack(fill="x")
        ttk.Checkbutton(left,text="Только без описания",variable=self.empty_only,command=self.filter).pack(anchor="w")
        selection_tools=ttk.Frame(left)
        selection_tools.pack(fill="x",pady=3)
        self.select_all_btn=ttk.Button(selection_tools,text="Выбрать все",command=self.select_all)
        self.select_all_btn.pack(side="left")
        self.select_none_btn=ttk.Button(selection_tools,text="Снять",command=self.select_none)
        self.select_none_btn.pack(side="left",padx=3)
        ttk.Label(left,textvariable=self.selection_count).pack(anchor="w")
        treeframe=ttk.Frame(left)
        treeframe.pack(fill="both",expand=True)
        self.tree=ttk.Treeview(treeframe,columns=("id","title","state"),show="headings",selectmode="extended")
        self.tree.heading("id",text="ID")
        self.tree.heading("title",text="Название")
        self.tree.column("id",width=55,stretch=False)
        self.tree.column("title",width=235)
        self.tree.heading("state",text="Статус")
        self.tree.column("state",width=90,stretch=False)
        scroll=ttk.Scrollbar(treeframe,command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right",fill="y")
        self.tree.pack(fill="both",expand=True)
        self.tree.bind("<<TreeviewSelect>>",self.select)
        self.tree.bind("<Control-a>",lambda e:self.select_all() or "break")
        self.tree.bind("<Button-1>",lambda e:"break" if self.busy else None)
        self.tree.bind("<KeyPress>",lambda e:"break" if self.busy else None)
        self.search.trace_add("write",lambda *_: self.filter())
        self.picture=ttk.Label(right,text="Выберите панораму",anchor="center")
        self.picture.pack(fill="x",pady=4)
        ttk.Label(right,text="Название панорамы").pack(anchor="w")
        self.name_entry=ttk.Entry(right,textvariable=self.name)
        self.name_entry.pack(fill="x",pady=3)
        self.name.trace_add("write",lambda *_:self.mark_dirty())
        vision_row=ttk.Frame(right)
        vision_row.pack(fill="x",pady=3)
        self.vision_btn=ttk.Button(vision_row,text="Распознать изображение ИИ (Yandex)",command=self.recognize_image)
        self.vision_btn.pack(side="left")
        self.vision_settings_btn=ttk.Button(vision_row,text="Настройки Yandex Vision…",command=self.edit_vision_settings)
        self.vision_settings_btn.pack(side="left",padx=5)
        self.place_btn=ttk.Button(vision_row,text="Определить место по фото",command=lambda:self.recognize_image(True))
        self.place_btn.pack(side="left",padx=5)
        self.place_prompt_btn=ttk.Button(vision_row,text="Промпт…",command=self.edit_place_prompt)
        self.place_prompt_btn.pack(side="left",padx=(0,5))
        self.vision_source=None
        self.auto_topic_btn=ttk.Checkbutton(right,text="Тема автоматически из названия + description",variable=self.auto_topic,command=self.refresh_topic)
        self.auto_topic_btn.pack(anchor="w")
        ttk.Label(right,text="Тема и дополнительные пожелания (не сохраняются в БД)").pack(anchor="w")
        self.topic=tk.Text(right,height=3,wrap="word",font=("Segoe UI",11))
        self.topic.pack(fill="x",pady=3)
        self.name.trace_add("write",lambda *_:self.refresh_topic() if self.auto_topic.get() and not self.loading else None)
        ttk.Label(right,text="Описание — можно редактировать вручную").pack(anchor="w")
        self.desc=tk.Text(right,height=12,wrap="word",font=("Segoe UI",11),undo=True)
        self.desc.pack(fill="both",expand=True)
        self.desc.bind("<<Modified>>",self.modified)
        ttk.Label(right,textvariable=self.count).pack(anchor="e")
        ttk.Checkbutton(right,text="Записать текст также в audio_description",variable=self.sync_audio).pack(anchor="w")
        buttons=ttk.Frame(right)
        buttons.pack(fill="x",pady=4)
        self.gen_btn=ttk.Button(buttons,text="Генерировать / заново",command=self.start)
        self.gen_btn.pack(side="left",padx=3)
        self.save_btn=ttk.Button(buttons,text="Сохранить на сайте",command=self.save)
        self.save_btn.pack(side="left",padx=3)
        self.next_btn=ttk.Button(buttons,text="Следующая →",command=self.next)
        self.next_btn.pack(side="left",padx=3)
        self.depth_btn=ttk.Button(buttons,text="Карта глубины",command=self.open_depth)
        self.depth_btn.pack(side="left",padx=3)
        batch=ttk.Frame(right)
        batch.pack(fill="x",pady=3)
        self.batch_btn=ttk.Button(batch,text="Генерировать выбранные",command=self.start_batch)
        self.batch_btn.pack(side="left",padx=3)
        self.batch_save_btn=ttk.Button(batch,text="Сохранить выбранные черновики",command=self.save_batch)
        self.batch_save_btn.pack(side="left",padx=3)
        self.autosave_btn=ttk.Checkbutton(batch,text="Сразу сохранять на сайте",variable=self.batch_autosave)
        self.autosave_btn.pack(side="left",padx=3)
        self.stop_btn=ttk.Button(batch,text="Остановить",command=self.stop_batch,state="disabled")
        self.stop_btn.pack(side="right")
        self.progress=ttk.Progressbar(right,mode="determinate")
        self.progress.pack(fill="x",pady=2)
        ttk.Label(self,textvariable=self.status,padding=6).pack(fill="x")
        self.refresh_topic()
        self.update_count()

    def edit_prompt(self):
        dialog=tk.Toplevel(self)
        dialog.title("Промпт по умолчанию")
        dialog.geometry("800x500")
        dialog.transient(self)
        dialog.grab_set()
        ttk.Label(dialog,text="Общая инструкция для всех панорам. Название, тема и заданная длина добавляются автоматически.",wraplength=740,padding=10).pack(fill="x")
        frame=ttk.Frame(dialog,padding=8)
        frame.pack(fill="both",expand=True)
        prompt=tk.Text(frame,wrap="word",undo=True,font=("Segoe UI",11))
        scroll=ttk.Scrollbar(frame,command=prompt.yview)
        prompt.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right",fill="y")
        prompt.pack(fill="both",expand=True)
        prompt.insert("1.0",self.default_prompt)
        buttons=ttk.Frame(dialog,padding=8)
        buttons.pack(fill="x")
        def reset():
            prompt.delete("1.0","end")
            prompt.insert("1.0",SYSTEM)
        def apply():
            value=prompt.get("1.0","end-1c").strip()
            if not value:
                messagebox.showwarning("Промпт","Введите инструкцию или восстановите исходный промпт.",parent=dialog)
                return
            self.default_prompt=value
            if self.persist_settings(quiet=True):
                dialog.destroy()
        ttk.Button(buttons,text="Восстановить исходный",command=reset).pack(side="left")
        ttk.Button(buttons,text="Отмена",command=dialog.destroy).pack(side="right",padx=4)
        ttk.Button(buttons,text="Сохранить",command=apply).pack(side="right")
        prompt.focus_set()

    def persist_settings(self, quiet=False):
        try:
            path=save_settings(site=self.site.get(),user=self.user.get(),password=self.password.get(),ollama=self.ollama.get(),model=self.model.get(),default_prompt=self.default_prompt,vision_api_key=self.vision_key.get().strip(),vision_folder_id=self.vision_folder.get().strip(),target_length=self.target_length.get(),auto_topic="1" if self.auto_topic.get() else "0",batch_autosave="1" if self.batch_autosave.get() else "0")
            if not quiet:self.status.set(f"Настройки сохранены: {path}")
            return True
        except (OSError, ValueError) as e:
            messagebox.showerror("Настройки",f"Не удалось сохранить настройки: {e}")
            return False

    def open_tour_audio(self):
        from tour_audio import TourAudio
        if getattr(self,"tour_audio",None) is not None and self.tour_audio.winfo_exists():
            self.tour_audio.lift()
            return
        self.tour_audio=TourAudio(self)

    def open_depth(self):
        if self.busy or not self.session or self.current is None:return
        from depth_window import DepthWindow
        row=next(r for r in self.rows if r["id"]==self.current)
        DepthWindow(self,self.base,self.session,row,self.current,self.csrf).grab_set()

    def mark_dirty(self):
        if not self.loading and self.current is not None:
            self.dirty=True

    def modified(self,event=None):
        if self.desc.edit_modified():
            self.desc.edit_modified(False)
            self.mark_dirty()
            self.update_count()

    def update_count(self):
        self.count.set(f"{len(self.desc.get('1.0','end-1c'))} символов | цель: {self.target_length.get()}")

    def allow_leave(self):
        return not self.busy and (not self.dirty or messagebox.askyesno("Несохраненные изменения","Отбросить несохраненные изменения?"))

    @staticmethod
    def response(r):
        try:
            data=r.json()
        except ValueError:
            raise RuntimeError(f"HTTP {r.status_code}: сервер не вернул JSON. Проверьте обновление сайта.")
        if not r.ok or data.get("error"):
            raise RuntimeError(data.get("error") or f"HTTP {r.status_code}")
        return data

    def open_db(self):
        if not self.allow_leave():
            return
        if self.drafts and not messagebox.askyesno("Черновики","Обновление списка удалит несохранённые пакетные черновики. Продолжить?"):return
        base=self.site.get().strip().rstrip("/")
        if not base.startswith("https://"):
            messagebox.showwarning("Сайт","Используйте HTTPS")
            return
        user,password=self.user.get(),self.password.get()
        self.persist_settings(quiet=True)
        self.set_busy(True)
        self.status.set("Загрузка панорам с сайта…")
        def task():
            session=requests.Session()
            try:
                login_admin(session,base,user,password)
                d=self.response(session.get(base+"/admin/desktop-description.php",timeout=40,allow_redirects=False))
                self.events.put(("connected",(session,base,d)))
            except Exception as e:
                session.close()
                self.events.put(("remote_error",str(e)))
        threading.Thread(target=task,daemon=True).start()

    def connected(self,value):
        session,base,d=value
        if self.session:self.session.close()
        self.session,self.base,self.csrf=session,base,d["csrf"]
        self.rows=d["panoramas"]
        self.drafts.clear()
        self.current=None
        self.vision_source=None
        self.dirty=False
        self.image_token+=1
        self.picture.configure(image="",text="Выберите панораму")
        self.loading=True
        self.name.set("")
        self.desc.delete("1.0","end")
        self.desc.edit_modified(False)
        self.topic.configure(state="normal")
        self.topic.delete("1.0","end")
        self.loading=False
        self.refresh_topic()
        self.filter()
        self.update_count()

    def filter(self):
        if self.busy:
            return
        selected=set(self.tree.selection())
        self.tree.delete(*self.tree.get_children())
        q=self.search.get().casefold().strip()
        for r in self.rows:
            if q and q not in str(r["id"]) and q not in r["title"].casefold():
                continue
            if self.empty_only.get() and (r["description"] or "").strip():
                continue
            self.tree.insert("","end",iid=str(r["id"]),values=(r["id"],r["title"],"Черновик" if r["id"] in self.drafts else ""))
        self.status.set(f"Показано: {len(self.tree.get_children())} из {len(self.rows)}")
        visible=[x for x in self.tree.get_children() if x in selected]
        if visible:self.tree.selection_set(visible)
        elif self.current and self.tree.exists(str(self.current)):self.tree.selection_set(str(self.current))
        self.update_selection_count()

    def select(self,event=None):
        self.update_selection_count()
        if self.busy:return
        s=self.tree.selection()
        if not s:
            return
        rid=int(self.tree.focus() if self.tree.focus() in s else s[0])
        if rid==self.current:
            return
        if not self.allow_leave():
            if self.current and self.tree.exists(str(self.current)):
                self.tree.selection_set(str(self.current))
            return
        r=next(x for x in self.rows if x["id"]==rid)
        self.current=rid
        self.vision_source=None
        self.loading=True
        self.name.set(r["title"])
        self.desc.delete("1.0","end")
        self.desc.insert("1.0",self.drafts.get(rid,r["description"] or ""))
        self.desc.edit_modified(False)
        self.topic.configure(state="normal")
        self.topic.delete("1.0","end")
        self.topic.insert("1.0",r["title"])
        self.loading=False
        self.dirty=False
        self.update_count()
        self.refresh_topic()
        self.load_image(r)

    def update_selection_count(self):
        self.selection_count.set(f"Выбрано: {len(self.tree.selection())}")

    def select_all(self):
        if not self.busy:
            self.tree.selection_set(self.tree.get_children())
            self.update_selection_count()

    def select_none(self):
        if not self.busy:
            self.tree.selection_remove(self.tree.selection())
            self.update_selection_count()

    def refresh_topic(self):
        if not hasattr(self,"topic") or self.busy:return
        self.topic.configure(state="normal")
        if self.auto_topic.get():
            row=next((r for r in self.rows if r["id"]==self.current),None)
            value=panorama_topic(self.name.get(),self.vision_source if self.vision_source is not None else (row["description"] if row else ""), "",True)
            self.topic.delete("1.0","end")
            self.topic.insert("1.0",value)
            self.topic.configure(state="disabled")

    def selected_rows(self):
        ids=set(self.tree.selection())
        return [dict(r) for r in self.rows if str(r["id"]) in ids]

    def stop_batch(self):
        self.batch_cancel.set()
        self.status.set("Остановка после текущего запроса…")

    def run_batch(self, rows, generate_one, save_now, sync):
        session,base,csrf=self.session,self.base,self.csrf
        self.batch_errors=[]
        self.batch_cancel.clear()
        self.batch_running=True
        self.set_busy(True)
        self.stop_btn.configure(state="normal")
        self.progress.configure(maximum=len(rows),value=0)
        def save_one(row,text):
            data={"csrf":csrf,"id":row["id"],"title":row["title"],"description":text,
                  "sync_audio":"1" if sync else "0","old_title":row["title"],
                  "old_description":row["description"] or "",
                  "old_audio_description":row["audio_description"] or ""}
            result=self.response(session.post(base+"/admin/desktop-description.php",data=data,timeout=40,allow_redirects=False))["panorama"]
            if int(result["id"])!=int(row["id"]):raise RuntimeError("Сервер вернул другой ID")
            return result
        def task():
            counts=batch_generate(rows,generate_one,save_one if save_now else None,
                                  lambda k,v:self.events.put((k,v)),self.batch_cancel.is_set)
            self.events.put(("batch_done",counts))
        threading.Thread(target=task,daemon=True).start()

    def start_batch(self):
        if self.busy or not self.session:return
        rows=self.selected_rows()
        if not rows:
            messagebox.showwarning("Генерация","Выберите одну или несколько панорам.")
            return
        if self.dirty:
            messagebox.showwarning("Генерация","Сначала сохраните или отмените ручные изменения текущей панорамы.")
            return
        try:
            length=int(self.target_length.get())
            if not 100<=length<=12000:raise ValueError()
        except ValueError:
            messagebox.showwarning("Генерация","Укажите длину от 100 до 12000 символов.")
            return
        url,model=self.ollama.get().strip(),self.model.get().strip()
        prompt=self.default_prompt
        automatic=self.auto_topic.get()
        manual=self.topic.get("1.0","end-1c").strip()
        if not url or not model or (not automatic and not manual):
            messagebox.showwarning("Генерация","Заполните Ollama, модель и тему или включите автоматическую тему.")
            return
        save_now=self.batch_autosave.get()
        if any(r["id"] in self.drafts for r in rows) and not messagebox.askyesno("Черновики","Заменить ранее созданные черновики выбранных панорам?"):return
        if not messagebox.askyesno("Пакетная генерация",f"Обработать {len(rows)} панорам? "+("Существующие описания будут заменены на сайте." if save_now else "Результаты останутся черновиками.")):return
        if not self.persist_settings(quiet=True):return
        def generate_one(row):
            topic=panorama_topic(row["title"],row["description"],manual,automatic)
            return generate(url,model,row["title"],topic,lambda k,v:None,prompt,length)
        self.run_batch(rows,generate_one,save_now,self.sync_audio.get())

    def save_batch(self):
        if self.busy or not self.session:return
        rows=[r for r in self.selected_rows() if r["id"] in self.drafts]
        if not rows:return
        if self.dirty:
            messagebox.showwarning("Сохранение","Сначала сохраните ручные изменения текущей панорамы.")
            return
        if not messagebox.askyesno("Сохранение",f"Заменить описания {len(rows)} панорам на сайте?"):return
        drafts=dict(self.drafts)
        self.run_batch(rows,lambda row:drafts[row["id"]],True,self.sync_audio.get())

    def load_image(self,r):
        self.image_token+=1
        token=self.image_token
        self.picture.configure(image="",text="Загрузка изображения…")
        site=(self.base or self.site.get()).rstrip("/")+"/"
        def task():
            errors=[]
            for path in dict.fromkeys([r["preview"],r["image"]]):
                if not path:
                    continue
                try:
                    url=urljoin(site,quote(path,safe=":/%?=&"))
                    req=urllib.request.Request(url,headers={"User-Agent":"MiniVR-Editor/1.0"})
                    with urllib.request.urlopen(req,timeout=30) as resp:
                        data=resp.read(50*1024*1024+1)
                    if len(data)>50*1024*1024:
                        raise ValueError("Изображение слишком большое")
                    with Image.open(io.BytesIO(data)) as im:
                        im.thumbnail((900,280))
                        pic=im.convert("RGB")
                    self.events.put(("image",(token,pic)))
                    return
                except Exception as e:
                    errors.append(str(e))
            self.events.put(("image_error",(token,"; ".join(errors) or "Нет пути изображения")))
        threading.Thread(target=task,daemon=True).start()

    def set_busy(self,value):
        self.busy=value
        state="disabled" if value else "normal"
        for w in (self.gen_btn,self.save_btn,self.next_btn,self.open_btn,self.name_entry,self.depth_btn,self.vision_btn,self.vision_settings_btn,self.place_btn,self.place_prompt_btn,self.length_entry,self.batch_btn,self.batch_save_btn,self.auto_topic_btn,self.autosave_btn,self.select_all_btn,self.select_none_btn):
            w.configure(state=state)
        self.desc.configure(state=state)
        self.topic.configure(state="disabled" if value or self.auto_topic.get() else "normal")

    def edit_place_prompt(self):
        if self.busy:return
        from vision import PLACE_PROMPT
        dialog=tk.Toplevel(self)
        dialog.title("Промпт — определение места по фото")
        dialog.geometry("800x500")
        dialog.minsize(460,300)
        dialog.transient(self)
        dialog.grab_set()
        ttk.Label(dialog,text="Инструкция для определения места по фото. Результаты обратного поиска добавляются автоматически. Ответ должен содержать JSON с title и description.",wraplength=700,padding=10).pack(fill="x")
        frame=ttk.Frame(dialog,padding=8)
        frame.pack(fill="both",expand=True)
        prompt=tk.Text(frame,wrap="word",undo=True,font=("Segoe UI",11))
        scroll=ttk.Scrollbar(frame,command=prompt.yview)
        prompt.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right",fill="y")
        prompt.pack(fill="both",expand=True)
        prompt.insert("1.0",self.place_prompt)
        def reset():
            prompt.delete("1.0","end")
            prompt.insert("1.0",PLACE_PROMPT)
        def apply():
            value=prompt.get("1.0","end-1c").strip()
            if not value:
                messagebox.showwarning("Промпт","Введите инструкцию.",parent=dialog)
                return
            try:
                save_settings(place_prompt=value)
            except (OSError,ValueError) as e:
                messagebox.showerror("Настройки",f"Не удалось сохранить промпт: {e}",parent=dialog)
                return
            self.place_prompt=value
            self.status.set("Промпт определения места сохранён")
            dialog.destroy()
        buttons=ttk.Frame(dialog,padding=8)
        buttons.pack(fill="x")
        ttk.Button(buttons,text="Восстановить исходный",command=reset).pack(side="left")
        ttk.Button(buttons,text="Отмена",command=dialog.destroy).pack(side="right",padx=4)
        ttk.Button(buttons,text="Сохранить",command=apply).pack(side="right")
        dialog.bind("<Escape>",lambda _:dialog.destroy())
        dialog.bind("<Control-Return>",lambda _:apply())
        prompt.focus_set()

    def edit_vision_settings(self):
        if self.busy:return
        from vision import DEFAULT_FOLDER
        dialog=tk.Toplevel(self)
        dialog.title("Yandex Vision — отдельные настройки")
        dialog.transient(self)
        dialog.grab_set()
        frame=ttk.Frame(dialog,padding=14)
        frame.pack(fill="both",expand=True)
        frame.columnconfigure(1,weight=1)
        key=tk.StringVar(value=self.vision_key.get())
        folder=tk.StringVar(value=self.vision_folder.get() or DEFAULT_FOLDER)
        ttk.Label(frame,text="API-ключ распознавания").grid(row=0,column=0,sticky="w",pady=5)
        entry=ttk.Entry(frame,textvariable=key,show="*",width=58)
        entry.grid(row=0,column=1,sticky="ew",padx=5)
        ttk.Label(frame,text="Folder ID").grid(row=1,column=0,sticky="w",pady=5)
        ttk.Entry(frame,textvariable=folder,width=58).grid(row=1,column=1,sticky="ew",padx=5)
        show=tk.BooleanVar(value=False)
        ttk.Checkbutton(frame,text="Показать ключ",variable=show,command=lambda:entry.configure(show="" if show.get() else "*")).grid(row=2,column=1,sticky="w")
        ttk.Label(frame,text="Ключ распознавания сохраняется отдельно от ключа SpeechKit.\nНастройки хранятся локально в JSON без шифрования.",wraplength=520).grid(row=3,column=0,columnspan=2,sticky="w",pady=8)
        search_key=tk.StringVar(value=self.search_key.get())
        search_folder=tk.StringVar(value=self.search_folder.get())
        ttk.Label(frame,text="API-ключ Search API").grid(row=4,column=0,sticky="w",pady=5)
        ttk.Entry(frame,textvariable=search_key,show="*",width=58).grid(row=4,column=1,sticky="ew",padx=5)
        ttk.Label(frame,text="Folder ID поиска").grid(row=5,column=0,sticky="w",pady=5)
        ttk.Entry(frame,textvariable=search_folder,width=58).grid(row=5,column=1,sticky="ew",padx=5)
        ttk.Label(frame,text="Для поиска по фото нужен ключ с правами Search API.").grid(row=6,column=0,columnspan=2,sticky="w",pady=5)
        def copy_audio():
            try:
                cfg=load_settings()
            except (OSError,ValueError):
                messagebox.showerror("Yandex","Не удалось прочитать настройки озвучки.",parent=dialog);return
            key.set(cfg.get("api_key",""))
            folder.set(cfg.get("folder_id","") or DEFAULT_FOLDER)
        def apply():
            new_key,new_folder=key.get().strip(),folder.get().strip() or DEFAULT_FOLDER
            try:
                save_settings(vision_api_key=new_key,vision_folder_id=new_folder,vision_search_api_key=search_key.get().strip(),vision_search_folder_id=search_folder.get().strip() or DEFAULT_FOLDER)
            except (OSError,ValueError):
                messagebox.showerror("Yandex","Не удалось сохранить настройки.",parent=dialog);return
            self.search_key.set(search_key.get().strip())
            self.search_folder.set(search_folder.get().strip() or DEFAULT_FOLDER)
            self.vision_key.set(new_key)
            self.vision_folder.set(new_folder)
            self.status.set("Настройки Yandex Vision сохранены")
            dialog.destroy()
        buttons=ttk.Frame(frame)
        buttons.grid(row=7,column=0,columnspan=2,sticky="ew")
        ttk.Button(buttons,text="Скопировать ключ озвучки",command=copy_audio).pack(side="left")
        ttk.Button(buttons,text="Отмена",command=dialog.destroy).pack(side="right",padx=4)
        ttk.Button(buttons,text="Сохранить",command=apply).pack(side="right")
        entry.focus_set()

    def recognize_image(self, with_search=False):
        if self.busy or not self.session or self.current is None:return
        from vision import DEFAULT_FOLDER, load_panorama_jpeg, recognize, search_similar
        key=self.vision_key.get().strip()
        folder=self.vision_folder.get().strip() or DEFAULT_FOLDER
        if not key:
            messagebox.showwarning("Yandex","Укажите отдельный API-ключ распознавания.")
            self.edit_vision_settings()
            return
        search_key=self.search_key.get().strip()
        search_folder=self.search_folder.get().strip() or DEFAULT_FOLDER
        if with_search and not search_key:
            messagebox.showwarning("Yandex Search","Укажите ключ Search API в настройках Yandex Vision.")
            self.edit_vision_settings();return
        if not messagebox.askyesno("Распознавание изображения",("Поиск похожих фото и распознавание (два потенциально платных запроса). " if with_search else "Отправить миниатюру в Yandex Cloud? Запрос может быть платным. ")+"Название и описание в редакторе будут заменены. На сайте ничего не изменится до сохранения."):return
        row=dict(next(r for r in self.rows if r["id"]==self.current))
        base=self.base
        self.set_busy(True)
        self.status.set("Yandex: распознавание миниатюры…")
        custom_prompt=self.place_prompt if with_search else None
        def task():
            try:
                jpeg=load_panorama_jpeg(base,row)
                matches=None
                if with_search:
                    self.events.put(("status","Yandex Search: поиск похожих изображений…"))
                    matches=search_similar(jpeg,search_key,search_folder,context=f"ID {row['id']}: {row['title']}")
                    self.events.put(("status",f"Найдено источников: {len(matches)}. Определение места…"))
                self.events.put(("vision_result",(row["id"],recognize(jpeg,key,folder,matches,context=f"ID {row['id']}: {row['title']}",custom_prompt=custom_prompt),matches)))
            except Exception as e:
                self.events.put(("vision_error",str(e)))
        threading.Thread(target=task,daemon=True).start()

    def show_search_matches(self,matches):
        dialog=tk.Toplevel(self)
        dialog.title("Источники определения места")
        dialog.geometry("800x420")
        box=tk.Text(dialog,wrap="word")
        box.pack(fill="both",expand=True,padx=8,pady=8)
        box.insert("end","Поисковые совпадения не подтверждают точное место автоматически. Проверьте источники.\n\n")
        for i,m in enumerate(matches,1):
            box.insert("end",f"{i}. {m['title']}\n{m['passage']}\n{m['url']}\n\n")
        if not matches:box.insert("end","Совпадений нет. Использовано только визуальное распознавание.")
        box.configure(state="disabled")
        ttk.Button(dialog,text="Закрыть",command=dialog.destroy).pack(pady=5)

    def start(self):
        if self.current is None or self.busy:
            return
        title=self.name.get().strip()
        old=next(r for r in self.rows if r["id"]==self.current)
        topic=panorama_topic(title,self.vision_source if self.vision_source is not None else old["description"],self.topic.get("1.0","end-1c"),self.auto_topic.get())
        model=self.model.get().strip()
        url=self.ollama.get().strip()
        try:
            target_length=int(self.target_length.get())
            if not 100 <= target_length <= 12000: raise ValueError()
        except ValueError:
            messagebox.showwarning("Генерация","Укажите длину от 100 до 12000 символов.")
            return
        system_prompt=self.default_prompt
        if not title or not topic or not model or not url:
            messagebox.showwarning("Генерация","Заполните название, тему, модель и адрес Ollama")
            return
        if self.desc.get("1.0","end-1c").strip() and not messagebox.askyesno("Генерация","Заменить текущий текст в редакторе?"):
            return
        if not self.persist_settings(quiet=True): return
        self.previous_text=self.desc.get("1.0","end-1c")
        self.previous_dirty=self.dirty
        self.set_busy(True)
        def task():
            try:
                result=generate(url,model,title,topic,lambda k,v:self.events.put((k,v)),system_prompt,target_length)
                self.events.put(("result",result))
            except Exception as e:
                self.events.put(("error",str(e)))
        threading.Thread(target=task,daemon=True).start()

    def write_text(self,text,append=False):
        self.desc.configure(state="normal")
        if not append:
            self.desc.delete("1.0","end")
        self.desc.insert("end",text)
        self.desc.edit_modified(False)
        self.desc.configure(state="disabled" if self.busy else "normal")
        self.update_count()

    def poll(self):
        try:
            for _ in range(150):
                k,v=self.events.get_nowait()
                if k=="image" and v[0]==self.image_token:
                    self.photo=ImageTk.PhotoImage(v[1])
                    self.picture.configure(image=self.photo,text="")
                elif k=="image_error" and v[0]==self.image_token:
                    self.picture.configure(text="Изображение недоступно: "+v[1][:180],image="")
                elif k=="connected":
                    self.set_busy(False)
                    self.connected(v)
                elif k=="remote_error":
                    self.set_busy(False)
                    self.status.set("Ошибка сайта: "+v)
                    messagebox.showerror("Сайт",v)
                elif k=="remote_saved":
                    self.set_busy(False)
                    self.saved(v)
                elif k=="batch_progress":
                    index,total,title=v
                    self.progress.configure(maximum=total,value=index-1)
                    self.status.set(f"{index}/{total}: {title}")
                elif k=="batch_draft":
                    rid,text=v
                    self.drafts[rid]=text
                    if self.tree.exists(str(rid)):self.tree.set(str(rid),"state","Черновик")
                    if self.current==rid:self.write_text(text)
                elif k=="batch_saved":
                    self.drafts.pop(v["id"],None)
                    self.saved(v)
                    if self.tree.exists(str(v["id"])):self.tree.set(str(v["id"]),"state","Сохранено")
                    if self.current==v["id"]:self.write_text(v["description"] or "")
                elif k=="batch_error":
                    rid,title,error=v
                    self.batch_errors.append(f"{rid} — {title}: {error}")
                    if self.tree.exists(str(rid)):self.tree.set(str(rid),"state","Ошибка")
                elif k=="batch_done":
                    generated,saved,failed=v
                    self.batch_running=False
                    self.stop_btn.configure(state="disabled")
                    self.set_busy(False)
                    self.refresh_topic()
                    if not self.batch_cancel.is_set():self.progress.configure(value=self.progress["maximum"])
                    self.status.set(f"{'Остановлено' if self.batch_cancel.is_set() else 'Готово'}: создано {generated}, сохранено {saved}, ошибок {failed}")
                    if self.batch_errors:messagebox.showwarning("Пакетная обработка","\n".join(self.batch_errors[:20]))
                elif k=="vision_result":
                    self.set_busy(False)
                    rid,(title,desc,prompt_tokens,completion_tokens),matches=v
                    if self.current==rid:
                        self.vision_source=desc
                        self.name.set(title)
                        self.write_text(desc)
                        self.dirty=True
                        self.refresh_topic()
                        self.status.set(f"Распознано. Токены: {prompt_tokens or 0} / {completion_tokens or 0}. Проверьте и сохраните.")
                        if matches is not None:self.show_search_matches(matches)
                elif k=="vision_error":
                    self.set_busy(False)
                    self.status.set("Ошибка распознавания")
                    messagebox.showerror("Yandex Vision",v)
                elif k=="clear":
                    self.write_text("")
                elif k=="chunk":
                    self.write_text(v,True)
                elif k=="status":
                    self.status.set(v)
                elif k=="result":
                    self.set_busy(False)
                    self.write_text(v)
                    self.dirty=True
                    self.status.set(f"Готово: {len(v)} символов. Проверьте текст и сохраните.")
                elif k=="error":
                    self.set_busy(False)
                    self.write_text(self.previous_text)
                    self.dirty=self.previous_dirty
                    self.status.set("Ошибка генерации")
                    messagebox.showerror("Ollama",v)
        except queue.Empty:
            pass
        self.after(80,self.poll)

    def save(self):
        if not self.session or self.current is None or self.busy:
            return False
        title=self.name.get().strip()
        text=self.desc.get("1.0","end-1c").strip()
        if not title:
            messagebox.showwarning("Сохранение","Название не может быть пустым")
            return False
        old=next(r for r in self.rows if r["id"]==self.current)
        data={"csrf":self.csrf,"id":self.current,"title":title,"description":text,
              "sync_audio":"1" if self.sync_audio.get() else "0",
              "old_title":old["title"],"old_description":old["description"] or "",
              "old_audio_description":old["audio_description"] or ""}
        self.set_busy(True)
        self.status.set("Сохранение на сайте…")
        def task():
            try:
                d=self.response(self.session.post(self.base+"/admin/desktop-description.php",data=data,timeout=40,allow_redirects=False))
                if int(d["panorama"]["id"])!=int(data["id"]):
                    raise RuntimeError("Сервер вернул другой ID")
                self.events.put(("remote_saved",d["panorama"]))
            except Exception as e:
                self.events.put(("remote_error",str(e)))
        threading.Thread(target=task,daemon=True).start()
        return True

    def saved(self,row):
        self.rows=[row if r["id"]==row["id"] else r for r in self.rows]
        self.drafts.pop(row["id"],None)
        if self.current==row["id"]:
            self.dirty=False
            self.vision_source=None
        if self.tree.exists(str(row["id"])):
            self.tree.item(str(row["id"]),values=(row["id"],row["title"],"Сохранено"))
        self.refresh_topic()
        self.status.set(f"ID {row['id']}: сохранено на сайте")

    def next(self):
        ids=list(self.tree.get_children())
        if not ids or self.busy:
            return
        current=str(self.current)
        i=ids.index(current)+1 if current in ids else 0
        if i<len(ids):
            self.tree.selection_set(ids[i])
            self.tree.focus(ids[i])
            self.tree.see(ids[i])

    def close(self):
        if self.batch_running:
            self.stop_batch()
            messagebox.showinfo("Выход","Дождитесь завершения текущего запроса; уже сохранённые результаты останутся на сайте.")
            return
        if self.drafts and not messagebox.askyesno("Черновики","Есть несохранённые пакетные черновики. Закрыть без сохранения?"):return
        if self.busy:
            if not messagebox.askyesno("Выход","Прервать генерацию и закрыть приложение?"):
                return
        elif not self.allow_leave():
            return
        if not self.persist_settings(quiet=True):
            if not messagebox.askyesno("Настройки","Закрыть без сохранения настроек?"):return
        child=getattr(self,"tour_audio",None)
        if child is not None and child.winfo_exists():
            child.close()
            if child.winfo_exists():return
        if self.session:self.session.close()
        self.destroy()

if __name__=="__main__":
    App().mainloop()
