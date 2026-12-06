"""Checkbox-based batch depth generation dialog."""
import queue
import threading
import time
import tkinter as tk
from tkinter import ttk,messagebox
from PIL import ImageTk
from depth_batch import eligible_rows,run_batch

class BatchDepthWindow(tk.Toplevel):
    def __init__(self,parent,base,session,csrf,rows):
        super().__init__(parent)
        self.title("MiniVR — пакетная генерация карт глубины")
        self.geometry("1100x700");self.minsize(760,480)
        self.base,self.session,self.csrf=base,session,csrf
        self.rows=eligible_rows(rows);self.by_id={str(r["panorama_id"]):r for r in self.rows}
        self.checked=set();self.states={};self.events=queue.Queue();self.stop_event=threading.Event()
        self.busy=False;self.total=0;self.done=0;self.success=0;self.failed=0;self.times=[];self.started=0;self.photo=None
        self.search=tk.StringVar();self.device=tk.StringVar(value="auto");self.status=tk.StringVar(value="Отметьте панорамы")
        self.count=tk.StringVar();self.clock=tk.StringVar()
        top=ttk.Frame(self,padding=8);top.pack(fill="x")
        ttk.Label(top,text="Поиск:").pack(side="left")
        ttk.Entry(top,textvariable=self.search,width=28).pack(side="left",padx=4)
        self.select_all=ttk.Button(top,text="Отметить видимые",command=lambda:self.mark_visible(True));self.select_all.pack(side="left",padx=4)
        self.clear_all=ttk.Button(top,text="Снять все",command=self.clear);self.clear_all.pack(side="left")
        ttk.Label(top,text="Устройство:").pack(side="left",padx=(12,2))
        self.device_box=ttk.Combobox(top,textvariable=self.device,values=("auto","cuda","cpu"),state="readonly",width=8);self.device_box.pack(side="left")
        ttk.Label(self,textvariable=self.count,padding=(8,0)).pack(anchor="w")
        split=ttk.Panedwindow(self,orient="horizontal");split.pack(fill="both",expand=True,padx=8,pady=6)
        left=ttk.Frame(split);right=ttk.Frame(split);split.add(left,weight=3);split.add(right,weight=2)
        self.tree=ttk.Treeview(left,columns=("check","id","title","status"),show="headings",selectmode="browse")
        for key,title,width in (("check","✓",42),("id","ID",60),("title","Панорама",235),("status","Состояние",180)):
            self.tree.heading(key,text=title);self.tree.column(key,width=width,stretch=key in ("title","status"))
        self.tree.column("check",anchor="center")
        scroll=ttk.Scrollbar(left,command=self.tree.yview);scroll.pack(side="right",fill="y")
        self.tree.configure(yscrollcommand=scroll.set);self.tree.pack(fill="both",expand=True)
        self.tree.bind("<Button-1>",self.click);self.tree.bind("<space>",self.space)
        self.map=tk.Canvas(right,width=480,height=240,bg="#222",highlightthickness=0);self.map.pack(anchor="center",pady=5)
        ttk.Label(right,text="Жёлтый — обработка, зелёный — готов, серый — пропуск").pack()
        ttk.Label(right,text="Текущая панорама").pack(pady=(12,0))
        self.item_progress=ttk.Progressbar(right,maximum=11);self.item_progress.pack(fill="x",padx=8,pady=4)
        ttk.Label(right,textvariable=self.status,wraplength=440).pack(fill="x",padx=8)
        self.log=tk.Text(right,height=6,wrap="word",state="disabled");self.log.pack(fill="both",expand=True,padx=8,pady=4)
        bottom=ttk.Frame(self,padding=8);bottom.pack(fill="x")
        self.start_btn=ttk.Button(bottom,text="Сгенерировать и загрузить выбранные",command=self.start);self.start_btn.pack(side="left")
        self.stop_btn=ttk.Button(bottom,text="Остановить",command=self.stop,state="disabled");self.stop_btn.pack(side="left",padx=6)
        ttk.Label(bottom,textvariable=self.clock).pack(side="right")
        self.overall=ttk.Progressbar(self,maximum=1);self.overall.pack(fill="x",padx=8,pady=(0,8))
        self.search.trace_add("write",lambda *_:self.refresh())
        self.refresh();self.protocol("WM_DELETE_WINDOW",self.close);self.after(100,self.poll)
    def refresh(self):
        self.tree.delete(*self.tree.get_children())
        q=self.search.get().casefold().strip()
        for pid,row in self.by_id.items():
            if q and q not in pid and q not in str(row.get("title","")).casefold():continue
            self.tree.insert("","end",iid=pid,values=("☑" if pid in self.checked else "☐",pid,row.get("title",""),self.states.get(pid,"")))
        self.count.set(f"Выбрано: {len(self.checked)} из {len(self.rows)} · только моно 360°")
    def toggle(self,pid):
        if self.busy or not pid:return
        if pid in self.checked:self.checked.remove(pid)
        else:self.checked.add(pid)
        self.tree.set(pid,"check","☑" if pid in self.checked else "☐")
        self.count.set(f"Выбрано: {len(self.checked)} из {len(self.rows)} · только моно 360°")
    def click(self,e):
        if self.tree.identify_column(e.x)=="#1":
            self.toggle(self.tree.identify_row(e.y));return "break"
    def space(self,e):
        self.toggle(self.tree.focus());return "break"
    def mark_visible(self,value):
        if self.busy:return
        self.checked.update(self.tree.get_children());self.refresh()
    def clear(self):
        if not self.busy:self.checked.clear();self.refresh()
    def set_state(self,pid,status):
        pid=str(pid);self.states[pid]=status
        if self.tree.exists(pid):self.tree.set(pid,"status",status)
    def append_log(self,line):
        self.log.configure(state="normal");self.log.insert("end",line+"\n");self.log.see("end");self.log.configure(state="disabled")
    def start(self):
        if self.busy:return
        rows=[r for r in self.rows if str(r["panorama_id"]) in self.checked]
        if not rows:
            messagebox.showinfo("MiniVR","Отметьте хотя бы одну панораму",parent=self);return
        if not messagebox.askyesno("Пакетная генерация",f"Сгенерировать и автоматически загрузить {len(rows)} карт? Существующие карты выбранных панорам, включая ручные правки, будут заменены.",parent=self):return
        self.busy=True;self.stop_event.clear();self.total=len(rows);self.done=self.success=self.failed=0;self.times=[];self.started=time.monotonic()
        self.overall.configure(maximum=self.total,value=0);self.item_progress.configure(value=0)
        for row in rows:self.set_state(row["panorama_id"],"В очереди")
        for w in (self.start_btn,self.select_all,self.clear_all,self.device_box):w.configure(state="disabled")
        self.stop_btn.configure(state="normal")
        device=self.device.get()
        def work():
            try:run_batch(self.base,self.session,self.csrf,rows,device,self.stop_event,lambda k,v:self.events.put((k,v)))
            except Exception as exc:self.events.put(("fatal",str(exc)))
            finally:self.events.put(("finished",None))
        threading.Thread(target=work,daemon=True).start()
    def stop(self):
        self.stop_event.set();self.stop_btn.configure(state="disabled");self.status.set("Остановка после текущей операции…")
    def draw(self,rect,finished):
        self.map.delete("all")
        if self.photo:self.map.create_image(0,0,image=self.photo,anchor="nw")
        def box(r,color):
            x,y,w,h=r[:4]
            for shift in (-2048,0,2048):
                a,b=(x+shift)*480/2048,(x+shift+w)*480/2048
                if b<=0 or a>=480:continue
                self.map.create_rectangle(a,y*240/1024,b,(y+h)*240/1024,outline=color,width=2)
        for r in finished:box(r,"#24d56b" if r[4] else "#aaa")
        if rect:box(rect,"#ffcf00")
    def poll(self):
        try:
            while True:
                kind,v=self.events.get_nowait()
                if kind=="status":self.status.set(v)
                elif kind=="begin":
                    self.current=str(v);self.set_state(v,"Обработка");self.item_progress.configure(value=0)
                    self.photo=None;self.draw(None,[]);self.status.set(f"{self.done+1} / {self.total}: "+self.by_id[str(v)].get("title",""))
                    if self.tree.exists(str(v)):self.tree.see(str(v))
                elif kind=="image":self.photo=ImageTk.PhotoImage(v);self.draw(None,[])
                elif kind=="progress":
                    pid,label,done,rect,finished=v;self.item_progress.configure(value=done);self.status.set(f"{self.done+1} / {self.total}: {label}");self.draw(rect,finished)
                elif kind=="saved":
                    pid,seconds,warning=v;self.success+=1;self.done+=1;self.times.append(seconds);self.set_state(pid,"Готово" if not warning else "Готово (без ИИ неба)")
                    self.item_progress.configure(value=11);self.overall.configure(value=self.done)
                    if warning:self.append_log(f"{pid}: небо — {warning}")
                elif kind=="failed":
                    pid,error,seconds=v;self.failed+=1;self.done+=1;self.times.append(seconds);self.set_state(pid,"Ошибка");self.append_log(f"{pid}: {error}");self.overall.configure(value=self.done)
                elif kind=="cancelled":self.set_state(v,"Остановлено")
                elif kind=="fatal":self.append_log(v);self.status.set("Ошибка запуска: "+v)
                elif kind=="finished":
                    self.busy=False
                    for pid,state in list(self.states.items()):
                        if state=="В очереди":self.set_state(pid,"Не обработано")
                    self.status.set(f"Завершено: {self.success} успешно, {self.failed} с ошибками, {self.total-self.done} не обработано. См. журнал.")
                    for w in (self.start_btn,self.select_all,self.clear_all):w.configure(state="normal")
                    self.device_box.configure(state="readonly");self.stop_btn.configure(state="disabled")
        except queue.Empty:pass
        if self.busy:
            elapsed=time.monotonic()-self.started
            eta=f"~ {int(sum(self.times)/len(self.times)*(self.total-self.done))} с" if self.times else "расчёт…"
            self.clock.set(f"{self.done}/{self.total} · прошло {int(elapsed)} с · осталось {eta}")
        self.after(100,self.poll)
    def close(self):
        if self.busy:messagebox.showinfo("MiniVR","Сначала остановите очередь и дождитесь завершения текущей операции.",parent=self)
        else:self.destroy()
