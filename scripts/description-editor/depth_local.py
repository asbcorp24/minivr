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

def texture_score(rgb):
    a=rgb.astype(np.float32)/255
    center=a[4:-4:4,4:-4:4]
    return float((np.abs(center-a[4:-4:4,8::4]).mean()+np.abs(center-a[8::4,4:-4:4]).mean())/2)

def reconcile_tiles(tiles,w,t):
    pairs=[]
    for i,a in enumerate(tiles):
        for j in range(i+1,len(tiles)):
            b=tiles[j]
            yy,xx=np.meshgrid(np.arange(16,t-16,24),np.arange(16,t-16,24),indexing="ij")
            bx=(a["x"]+xx-b["x"])%w;by=a["y"]+yy-b["y"]
            m=(bx>=16)&(bx<t-16)&(by>=16)&(by<t-16)
            if m.sum()>=16:pairs.append((i,j,a["local"][yy[m],xx[m]],b["local"][by[m],bx[m]]))
    for _ in range(12):
        updates=[]
        for i,a in enumerate(tiles):
            xs=[a["local"][16:-16:24,16:-16:24].ravel()]
            ys=[a["reference"][16:-16:24,16:-16:24].ravel()]
            ws=[np.ones_like(xs[0])]
            for p,q,u,v in pairs:
                if i not in (p,q):continue
                other=tiles[q if i==p else p]
                x,y=(u,v) if i==p else (v,u)
                y=y*other["scale"]+other["offset"]
                error=np.abs(a["scale"]*x+a["offset"]-y)
                xs.append(x);ys.append(y);ws.append(240/len(x)*np.minimum(1,.06/np.maximum(error,1e-6)))
            x,y,weight=map(np.concatenate,(xs,ys,ws))
            mx=np.average(x,weights=weight);my=np.average(y,weights=weight)
            variance=np.sum(weight*(x-mx)**2)
            if variance<.01:updates.append((a["scale"],a["offset"]));continue
            scale=float(np.clip(np.sum(weight*(x-mx)*(y-my))/variance,max(.05,a["anchor_scale"]*.65),min(4,a["anchor_scale"]*1.35)))
            offset=float(np.clip(my-scale*mx,a["anchor_offset"]-.08,a["anchor_offset"]+.08))
            updates.append(((a["scale"]+scale)/2,(a["offset"]+offset)/2))
        for a,(scale,offset) in zip(tiles,updates):a["scale"],a["offset"]=scale,offset

def blur_depth(a,radius):
    def axis_blur(a,axis):
        p=np.pad(a,[(radius,radius) if i==axis else (0,0) for i in range(2)],mode="edge")
        c=np.cumsum(p,axis=axis,dtype=np.float64)
        c=np.concatenate((np.zeros_like(np.take(c,[0],axis=axis)),c),axis=axis)
        n=a.shape[axis];k=2*radius+1
        return ((np.take(c,np.arange(k,k+n),axis=axis)-np.take(c,np.arange(n),axis=axis))/k).astype(np.float32)
    return axis_blur(axis_blur(a,1),0)

def tile_detail(a):
    residual=np.clip(a["local"]*a["scale"]+a["offset"],0,1)-a["reference"]
    return np.clip(residual-blur_depth(residual,24),-.12,.12)

def integrate_gradients(gx,gy,confidence,on_pass=lambda n:None):
    a=np.zeros_like(gx)
    lam=.12+1.5*(1-np.clip(confidence,0,1))
    denominator=np.full_like(a,4)+lam
    denominator[0]-=1;denominator[-1]-=1
    rhs=np.roll(gx,1,axis=1)-gx
    rhs[1:]+=gy[:-1];rhs[:-1]-=gy[:-1]
    for step in range(32):
        b=np.roll(a,1,axis=1)+np.roll(a,-1,axis=1)+rhs
        b[1:]+=a[:-1];b[:-1]+=a[1:]
        a=b/denominator
        if (step+1)%8==0:on_pass(step+1)
    return a

def generate_depth(image, estimate, report=lambda *args:None):
    full=image.convert("RGB").resize((W,H),Image.Resampling.LANCZOS)
    def depth(im,size):
        return np.asarray(estimate(im).convert("L").resize(size,Image.Resampling.BILINEAR),dtype=np.float32)/255
    report("Общий план",0,None,[])
    global_depth=depth(full.resize((1024,512),Image.Resampling.LANCZOS),(W,H))
    source=np.asarray(full)
    accepted=[]
    finished=[]
    edge=np.minimum(smooth(np.arange(T)/128),smooth((T-1-np.arange(T))/128))
    for y in (0,256):
        for x in (-128,384,896,1408):
            rect=(x,y,T,T)
            report(f"Участок {len(finished)+1} из 8",1+len(finished),rect,finished.copy())
            ix=np.arange(x,x+T)%W
            crop=source[y:y+T][:,ix]
            score=texture_score(crop)
            if score<.012:
                finished.append((*rect,False))
                report(f"Участок {len(finished)} из 8: мало деталей, пропуск",1+len(finished),None,finished.copy())
                continue
            local=depth(Image.fromarray(crop),(T,T))
            ref=global_depth[y:y+T][:,ix]
            fit=align_depth(local,ref)
            if fit is not None:
                accepted.append(dict(x=x,y=y,local=local,reference=ref,scale=fit[0],offset=fit[1],anchor_scale=fit[0],anchor_offset=fit[1],score=score))
            finished.append((*rect,fit is not None))
            report(f"Участков готово: {len(finished)} из 8",1+len(finished),None,finished.copy())
    report("Глобальное согласование участков",9,None,finished.copy())
    reconcile_tiles(accepted,W,T)
    report("Перенос мелких деталей и градиентов",9,None,finished.copy())
    gx=np.zeros((H,W),np.float32);gy=np.zeros_like(gx);wx=np.zeros_like(gx);wy=np.zeros_like(gx)
    for a in accepted:
        x,y=a["x"],a["y"];ix=np.arange(x,x+T)%W
        d=tile_detail(a)
        vertical=np.minimum(np.ones(T) if y==0 else smooth(np.arange(T)/128),
                            np.ones(T) if y+T==H else smooth((T-1-np.arange(T))/128))
        weight=(vertical[:,None]*edge[None,:]*np.clip((a["score"]-.012)/.04,.2,1)).astype(np.float32)
        ex=np.minimum(weight[:,:-1],weight[:,1:])
        ey=np.minimum(weight[:-1],weight[1:])
        gx[y:y+T,ix[:-1]]+=ex*np.diff(d,axis=1);wx[y:y+T,ix[:-1]]+=ex
        gy[y:y+T-1,ix]+=ey*np.diff(d,axis=0);wy[y:y+T-1,ix]+=ey
    gx/=np.maximum(1,wx);gy/=np.maximum(1,wy)
    detail=integrate_gradients(gx,gy,np.maximum(wx,wy),lambda n:report(f"Градиентная сшивка: {n} / 32",9,None,finished.copy())) if accepted else np.zeros_like(global_depth)
    values=np.clip(global_depth+np.clip(detail,-.12,.12),0,1)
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

def build_thresholds(hist,count=12,sky=False):
    start=int(sky);groups=count-start
    result=[1] if sky else []
    total=int(sum(hist[start:]));cumulative=0;j=start
    for k in range(1,groups):
        target=total*k/groups
        while j<255 and cumulative+int(hist[j])<target:
            cumulative+=int(hist[j]);j+=1
        candidate=j+1 if total else int(start+(255-start)*k/groups+.5)
        result.append(max((result[-1] if result else 0)+1,min(254-(groups-1-k),candidate)))
    return result

def load_sky_estimator(device="auto"):
    import torch
    from transformers import pipeline
    target=0 if device!="cpu" and torch.cuda.is_available() else -1
    return pipeline("image-segmentation",model="nvidia/segformer-b0-finetuned-ade-512-512",device=target)

def apply_adaptive_bands(image,depth,device="auto",report=lambda s:None,segment=None):
    """Reserve zero for semantic sky; non-sky starts at one."""
    values=np.array(depth.convert("L"),dtype=np.uint8)
    sky=False
    try:
        report("Распознавание неба нейросетью…")
        if segment is None:segment=load_sky_estimator(device)
        results=segment(image.convert("RGB").resize((1024,512),Image.Resampling.LANCZOS))
        mask=next((x["mask"] for x in results if x["label"].strip().lower()=="sky"),None)
        if mask is not None:
            selected=np.asarray(mask.convert("L").resize(depth.size,Image.Resampling.NEAREST))>=128
            if selected.any():
                values=np.where(selected,0,np.maximum(values,1)).astype(np.uint8)
                sky=True
        del segment
    except Exception as exc:
        report("Распознавание неба недоступно: "+str(exc))
        depth.info["sky_warning"]=str(exc)
    result=Image.fromarray(values)
    result.info.update(depth.info)
    result.info["thresholds"]=build_thresholds(np.bincount(values.ravel(),minlength=256),12,sky)
    result.info["sky_separate"]=sky
    return result
