"""MiniVR educational description editor. Python 3.10+, Pillow."""
import tkinter as tk
from tkinter import ttk, messagebox
import requests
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
SYSTEM = """Ты автор увлекательных образовательных VR-экскурсий для школьников 12–17 лет.
Пиши по-русски, связным живым научно-популярным языком. Соблюдай заданный пользователем ориентир длины текста.
Объясни, что представляет собой предмет или явление, как оно устроено и работает,
почему важно, приведи понятные аналогии, ключевые научные факты и интересные примеры.
Адаптируй содержание к теме: история, биология, техника, искусство, космос и другие области.
Расшифровывай термины. Не выдумывай факты и детали изображения, не выдавай догадки за факты.
Без заголовков, Markdown, списков, служебных комментариев и опасных инструкций.
Только готовый текст для чтения или озвучивания, разделенный на абзацы."""

def generate(url, model, title, topic, emit, system_prompt=SYSTEM, target_length=2000):
    prompt = f"Название: {title}\nТема и пожелания автора: {topic}\nНапиши около {target_length} символов с пробелами. Раскрой тему в пределах этой длины, без повторов и лишних вступлений."
    emit("status", "Генерация описания…")
    payload = {"model": model, "stream": True, "keep_alive": "15m",
               "messages": [{"role":"system","content":system_prompt},{"role":"user","content":prompt}],
               "options":{"temperature":0.55,"num_ctx":max(4096, min(32768, target_length * 2 + len(system_prompt) + len(topic) + len(title) + 2048)), "num_predict":max(512, min(16000, target_length + 512))}}
    req = urllib.request.Request(url.rstrip("/")+"/api/chat",
             data=json.dumps(payload,ensure_ascii=False).encode(),
             headers={"Content-Type":"application/json"})
    pieces = []
    done = False
    emit("clear", None)
    with urllib.request.urlopen(req,timeout=600) as response:
        for line in response:
            if not line.strip():
                continue
            item = json.loads(line)
            if item.get("error"):
                raise RuntimeError(item["error"])
            piece = item.get("message",{}).get("content","")
            if piece:
                pieces.append(piece)
                emit("chunk",piece)
            if item.get("done"):
                done = True
                break
    if not done:
        raise RuntimeError("Поток Ollama прерван")
    result = re.sub(r"<think>.*?</think>", "", "".join(pieces), flags=re.S|re.I).strip()
    result = re.sub(r"^\s*```(?:text|markdown)?\s*|\s*```\s*$","",result).strip()
    if not result or re.search(r"<think>|[\u3400-\u9fff]",result,re.I):
        raise RuntimeError("Ollama не вернула подходящий текст")
    return result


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
        self.target_length = tk.StringVar(value=cfg.get("target_length", "2000"))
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
        generation = ttk.Frame(top)
        generation.grid(row=5,column=0,columnspan=3,sticky="ew",pady=(6,0))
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
        treeframe=ttk.Frame(left)
        treeframe.pack(fill="both",expand=True)
        self.tree=ttk.Treeview(treeframe,columns=("id","title"),show="headings",selectmode="browse")
        self.tree.heading("id",text="ID")
        self.tree.heading("title",text="Название")
        self.tree.column("id",width=55,stretch=False)
        self.tree.column("title",width=235)
        scroll=ttk.Scrollbar(treeframe,command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right",fill="y")
        self.tree.pack(fill="both",expand=True)
        self.tree.bind("<<TreeviewSelect>>",self.select)
        self.search.trace_add("write",lambda *_: self.filter())
        self.picture=ttk.Label(right,text="Выберите панораму",anchor="center")
        self.picture.pack(fill="x",pady=4)
        ttk.Label(right,text="Название панорамы").pack(anchor="w")
        self.name_entry=ttk.Entry(right,textvariable=self.name)
        self.name_entry.pack(fill="x",pady=3)
        self.name.trace_add("write",lambda *_:self.mark_dirty())
        ttk.Label(right,text="Тема и дополнительные пожелания (не сохраняются в БД)").pack(anchor="w")
        self.topic=tk.Text(right,height=3,wrap="word",font=("Segoe UI",11))
        self.topic.pack(fill="x",pady=3)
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
        ttk.Label(self,textvariable=self.status,padding=6).pack(fill="x")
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
            path=save_settings(site=self.site.get(),user=self.user.get(),password=self.password.get(),ollama=self.ollama.get(),model=self.model.get(),default_prompt=self.default_prompt,target_length=self.target_length.get())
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
        self.current=None
        self.dirty=False
        self.image_token+=1
        self.picture.configure(image="",text="Выберите панораму")
        self.loading=True
        self.name.set("")
        self.desc.delete("1.0","end")
        self.desc.edit_modified(False)
        self.topic.delete("1.0","end")
        self.loading=False
        self.filter()
        self.update_count()

    def filter(self):
        if self.busy:
            return
        self.tree.delete(*self.tree.get_children())
        q=self.search.get().casefold().strip()
        for r in self.rows:
            if q and q not in str(r["id"]) and q not in r["title"].casefold():
                continue
            if self.empty_only.get() and (r["description"] or "").strip():
                continue
            self.tree.insert("","end",iid=str(r["id"]),values=(r["id"],r["title"]))
        self.status.set(f"Показано: {len(self.tree.get_children())} из {len(self.rows)}")
        if self.current and self.tree.exists(str(self.current)):
            self.tree.selection_set(str(self.current))

    def select(self,event=None):
        s=self.tree.selection()
        if not s:
            return
        rid=int(s[0])
        if rid==self.current:
            return
        if not self.allow_leave():
            if self.current and self.tree.exists(str(self.current)):
                self.tree.selection_set(str(self.current))
            return
        r=next(x for x in self.rows if x["id"]==rid)
        self.current=rid
        self.loading=True
        self.name.set(r["title"])
        self.desc.delete("1.0","end")
        self.desc.insert("1.0",r["description"] or "")
        self.desc.edit_modified(False)
        self.topic.delete("1.0","end")
        self.topic.insert("1.0",r["title"])
        self.loading=False
        self.dirty=False
        self.update_count()
        self.load_image(r)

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
        for w in (self.gen_btn,self.save_btn,self.next_btn,self.open_btn,self.name_entry,self.depth_btn,self.length_entry):
            w.configure(state=state)
        self.desc.configure(state=state)
        self.topic.configure(state=state)

    def start(self):
        if self.current is None or self.busy:
            return
        title=self.name.get().strip()
        topic=self.topic.get("1.0","end-1c").strip()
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
        self.dirty=False
        if self.tree.exists(str(row["id"])):
            self.tree.item(str(row["id"]),values=(row["id"],row["title"]))
        self.status.set(f"ID {row['id']}: сохранено на сайте")

    def next(self):
        ids=list(self.tree.get_children())
        if not ids or self.busy:
            return
        current=str(self.current)
        i=ids.index(current)+1 if current in ids else 0
        if i<len(ids):
            self.tree.selection_set(ids[i])
            self.tree.see(ids[i])

    def close(self):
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
