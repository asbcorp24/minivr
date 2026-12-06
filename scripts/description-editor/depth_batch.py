"""Sequential depth batch processing, with no Tk calls in the worker."""
import io
import json
import time
from urllib.parse import urljoin, quote
from PIL import Image
import requests

def eligible_rows(rows):
    result={}
    for row in rows:
        if str(row.get("projection","360"))!="360" or row.get("stereo","mono")!="mono" or not row.get("image"):
            continue
        pid=int(row.get("panorama_id",row["id"]))
        result.setdefault(pid,dict(row,panorama_id=pid))
    return list(result.values())

def run_batch(base,session,csrf,rows,device,stop,emit):
    from depth_local import load_estimator,load_sky_estimator,generate_depth,apply_adaptive_bands,png_bytes
    emit("status","Загрузка модели глубины…")
    estimator,backend=load_estimator(device)
    if stop.is_set():return
    emit("status","Загрузка модели неба…")
    warning=None
    try:segment=load_sky_estimator(device)
    except Exception as exc:
        warning=str(exc)
        def segment(*args,**kwargs):raise RuntimeError(warning)
    emit("status","Модели готовы: "+backend)
    for row in rows:
        if stop.is_set():break
        pid=row["panorama_id"];started=time.monotonic()
        emit("begin",pid)
        try:
            url=urljoin(base+"/",quote(row["image"],safe=":/%?=&"))
            with requests.get(url,timeout=90,stream=True) as r:
                r.raise_for_status();data=bytearray()
                for chunk in r.iter_content(1024*1024):
                    if stop.is_set():break
                    data.extend(chunk)
                    if len(data)>100*1024*1024:raise RuntimeError("Панорама превышает 100 МБ")
            if stop.is_set():emit("cancelled",pid);break
            with Image.open(io.BytesIO(data)) as src:im=src.convert("RGB")
            emit("image",im.resize((480,240),Image.Resampling.LANCZOS))
            def progress(label,done,rect,finished):
                if stop.is_set():raise InterruptedError("Остановлено")
                emit("progress",(pid,label,done,rect,finished))
            depth=generate_depth(im,estimator,progress)
            if stop.is_set():emit("cancelled",pid);break
            depth=apply_adaptive_bands(im,depth,device,lambda s:emit("status",s),segment=segment)
            if stop.is_set():emit("cancelled",pid);break
            emit("status","Отправка карты на сайт…")
            r=session.post(base+"/admin/depth-upload.php",data={"id":pid,"desktop_csrf":csrf,"groups":12,"thresholds":json.dumps(depth.info["thresholds"]),"skySeparate":"1" if depth.info.get("sky_separate") else "0"},files={"depth":("depth.png",png_bytes(depth),"image/png")},timeout=90,allow_redirects=False)
            d=r.json()
            if not r.ok or not d.get("ok"):raise RuntimeError(d.get("error") or f"HTTP {r.status_code}")
            emit("saved",(pid,time.monotonic()-started,depth.info.get("sky_warning")))
        except InterruptedError:
            emit("cancelled",pid);break
        except Exception as exc:
            emit("failed",(pid,str(exc),time.monotonic()-started))
