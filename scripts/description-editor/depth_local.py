"""Local Depth Anything V2, global context + eight overlapping crops."""
import io
import numpy as np
from PIL import Image

W,H,T=2048,1024,768

def align_depth(local, reference):
    a=local[8:-8:8,8:-8:8].ravel()
    b=reference[8:-8:8,8:-8:8].ravel()
    scale,offset=1.,0.
    for attempt in range(3):
        mask=np.ones(a.shape,dtype=bool) if not attempt else np.abs(a*scale+offset-b)<=.15
        x,y=a[mask],b[mask]
        if len(x)<32 or np.sum((x-x.mean())**2)<.01:
            return None
        scale=float(np.clip(np.sum((x-x.mean())*(y-y.mean()))/np.sum((x-x.mean())**2),.05,4))
        offset=float(y.mean()-scale*x.mean())
    if np.mean(np.abs(local.ravel()[::37]*scale+offset-reference.ravel()[::37]))>=.20:
        return None
    return scale,offset

def smooth(x):
    x=np.clip(x,0,1)
    return x*x*(3-2*x)

def depth_quality(values, reference):
    residual=values.astype(np.float64)-reference
    cols=residual.mean(axis=0);rows=residual.mean(axis=1)
    def profile(p,circular):
        n=len(p);radius=max(2,int(n/32+.5))
        padded=np.pad(p,radius,mode="wrap" if circular else "edge")
        blurred=np.convolve(padded,np.ones(2*radius+1)/(2*radius+1),mode="valid")
        return max(float(p.std()),2*float(np.sqrt(np.mean((p-blurred)**2))))
    stripes=max(profile(cols,True),profile(rows,False))
    difference=float(np.sqrt(np.mean(residual**2)))
    mean=float(cols.mean())
    severity=max((stripes-.012)/.018,(difference-.065)/.065,(abs(mean)-.025)/.045)
    mix=1. if severity>=1 else .35+.65*severity if severity>0 else 0.
    return dict(stripes=stripes,difference=difference,mean=mean,global_mix=mix)

def protect_depth(values,reference):
    quality=depth_quality(values,reference)
    mix=quality["global_mix"]
    return values*(1-mix)+reference*mix,quality

def generate_depth(image, estimate, report=lambda *args:None):
    full=image.convert("RGB").resize((W,H),Image.Resampling.LANCZOS)
    def depth(im,size):
        return np.asarray(estimate(im).convert("L").resize(size,Image.Resampling.BILINEAR),dtype=np.float32)/255
    report("Общий план",0,None,[])
    global_depth=depth(full.resize((1024,512),Image.Resampling.LANCZOS),(W,H))
    source=np.asarray(full)
    total=np.zeros((H,W),np.float32);weights=np.zeros_like(total)
    finished=[]
    edge=np.minimum(smooth(np.arange(T)/128),smooth((T-1-np.arange(T))/128))
    for y in (0,256):
        for x in (-128,384,896,1408):
            rect=(x,y,T,T)
            report(f"Участок {len(finished)+1} из 8",1+len(finished),rect,finished.copy())
            ix=np.arange(x,x+T)%W
            local=depth(Image.fromarray(source[y:y+T][:,ix]),(T,T))
            ref=global_depth[y:y+T][:,ix]
            fit=align_depth(local,ref)
            if fit is not None:
                wy=np.minimum(np.ones(T) if y==0 else smooth(np.arange(T)/128),
                              np.ones(T) if y+T==H else smooth((T-1-np.arange(T))/128))
                weight=(wy[:,None]*edge[None,:]).astype(np.float32)
                refined=np.clip(local*fit[0]+fit[1],0,1)
                total[y:y+T,ix]+=weight*(.85*refined+.15*ref)
                weights[y:y+T,ix]+=weight
            finished.append((*rect,fit is not None))
            report(f"Участков готово: {len(finished)} из 8",1+len(finished),None,finished.copy())
    report("Сшивка и обработка шва",9,None,finished.copy())
    values=np.divide(total,weights,out=global_depth.copy(),where=weights>1e-5)
    report("Проверка карты на полосы и расхождения глубины",9,None,finished.copy())
    values,quality=protect_depth(values,global_depth)
    mix=quality["global_mix"]
    label="Обнаружены артефакты — использована общая карта" if mix==1 else "Обнаружены расхождения — усилена общая карта" if mix>0 else "Проверка качества пройдена"
    if mix==1:
        finished=[(*rect[:4],False) for rect in finished]
    for x in range(8):
        avg=(values[:,x]+values[:,W-1-x])/2
        k=1-smooth(x/8)
        values[:,x]+=(avg-values[:,x])*k
        values[:,W-1-x]+=(avg-values[:,W-1-x])*k
    result=Image.fromarray(np.rint(np.clip(values,0,1)*255).astype(np.uint8))
    result.info["depth_quality"]=label
    report(label,10,None,finished.copy())
    return result

def load_estimator(device="auto"):
    try:
        import torch
        from transformers import pipeline
    except ImportError as exc:
        raise RuntimeError("Установите зависимости: install-depth.bat") from exc
    gpu=torch.cuda.is_available()
    if device=="cuda" and not gpu:
        raise RuntimeError("CUDA недоступна в установленном PyTorch")
    target=0 if gpu and device!="cpu" else -1
    model=pipeline("depth-estimation",model="depth-anything/Depth-Anything-V2-Small-hf",device=target)
    return lambda image:model(image)["depth"],("CUDA" if target==0 else "CPU")

def png_bytes(image):
    output=io.BytesIO()
    image.save(output,format="PNG",optimize=True)
    return output.getvalue()
