"""Bounded, thread-safe diagnostics for AI requests. Never record headers."""
import datetime
import json
import re
import threading
import time
from collections import deque
from contextlib import contextmanager
from urllib.parse import urlsplit

_lock = threading.Lock()
_entries = deque(maxlen=250)
_sequence = 0
MAX_TEXT = 20000

def sanitize(value, secrets=()):
    if isinstance(value, dict):
        return {str(k): ("[скрыто]" if str(k).lower() in {"authorization","api_key","apikey","password","csrf","token","cookie","access_token","secret","api-key"} else sanitize(v,secrets)) for k,v in value.items()}
    if isinstance(value,(list,tuple)):
        return [sanitize(v,secrets) for v in value]
    if isinstance(value,str):
        for secret in secrets:
            if secret:value=value.replace(secret,"[скрыто]")
        value=re.sub(r"data:[^;,]+;base64,[A-Za-z0-9+/=_-]+","[изображение Base64 скрыто]",value)
        value=re.sub(r"[A-Za-z0-9+/=_-]{256,}","[длинные двоичные данные скрыты]",value)
        return value[:MAX_TEXT]+("… [сокращено]" if len(value)>MAX_TEXT else "")
    return value

def add(service, message, data=None, secrets=()):
    global _sequence
    body = sanitize(message,secrets)
    if data is not None:
        body += "\n"+json.dumps(sanitize(data,secrets),ensure_ascii=False,indent=2,default=str)
    body=body[:MAX_TEXT]+("… [сокращено]" if len(body)>MAX_TEXT else "")
    with _lock:
        _sequence+=1
        _entries.append((_sequence,f"{datetime.datetime.now():%H:%M:%S} | {service} | {body}\n\n"))

def snapshot():
    with _lock:return list(_entries)

def clear():
    with _lock:_entries.clear()

@contextmanager
def request(service,url,payload,secrets=(),context=""):
    start=time.monotonic()
    parts=urlsplit(url)
    safe_url=f"{parts.scheme}://{parts.hostname or ''}{parts.path}"
    add(service,f"POST {safe_url} {context}",payload,secrets)
    try:
        yield lambda status,data=None:add(service,f"HTTP {status} | {time.monotonic()-start:.2f} с",data,secrets)
    except Exception as exc:
        add(service,f"Ошибка через {time.monotonic()-start:.2f} с: {type(exc).__name__}: {exc}",secrets=secrets)
        raise
    finally:
        add(service,f"Завершение запроса | {time.monotonic()-start:.2f} с",secrets=secrets)

def open_window(parent):
    import tkinter as tk
    from tkinter import ttk,filedialog,messagebox
    existing=getattr(parent,"request_log_window",None)
    if existing is not None and existing.winfo_exists():
        existing.lift();return
    window=tk.Toplevel(parent)
    parent.request_log_window=window
    window.title("MiniVR — Журнал запросов")
    window.geometry("1050x650")
    tools=ttk.Frame(window,padding=6);tools.pack(fill="x")
    follow=tk.BooleanVar(value=True)
    ttk.Checkbutton(tools,text="Автопрокрутка",variable=follow).pack(side="right")
    frame=ttk.Frame(window);frame.pack(fill="both",expand=True)
    box=tk.Text(frame,wrap="word",state="disabled")
    scroll=ttk.Scrollbar(frame,command=box.yview);scroll.pack(side="right",fill="y")
    box.configure(yscrollcommand=scroll.set);box.pack(fill="both",expand=True)
    last=None
    def refresh():
        nonlocal last
        entries=snapshot()
        ids=tuple(n for n,_ in entries)
        if ids!=last:
            position=box.yview()[0]
            box.configure(state="normal")
            if last and ids and ids[0]==last[0] and ids[:len(last)]==last:
                box.insert("end","".join(t for _,t in entries[len(last):]))
            else:
                box.delete("1.0","end")
                box.insert("end","".join(t for _,t in entries))
            box.configure(state="disabled")
            if follow.get():box.see("end")
            else:box.yview_moveto(position)
            last=ids
        window.after(300,refresh)
    def contents():return "".join(t for _,t in snapshot())
    def copy():
        window.clipboard_clear();window.clipboard_append(contents())
    def save():
        name=filedialog.asksaveasfilename(parent=window,defaultextension=".txt",filetypes=[("Текст","*.txt")])
        if name:
            try:
                with open(name,"w",encoding="utf-8") as f:f.write(contents())
            except OSError as exc:messagebox.showerror("Журнал",str(exc),parent=window)
    for label,command in (("Очистить",clear),("Копировать",copy),("Сохранить TXT",save)):
        ttk.Button(tools,text=label,command=command).pack(side="left",padx=3)
    refresh()
