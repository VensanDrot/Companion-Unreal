"""Inspect the avatar pixels and per-joint motion from the Unreal -MotionReview run."""
from pathlib import Path
import csv, json, sys, time
import numpy as np
import cv2

root=Path(__file__).resolve().parents[1]
saved=root/'apps/Companion.Unreal/Saved'
which=sys.argv[1] if __name__=='__main__' else 'After'
src=saved/('Review'+which)
out=root/'artifacts'/('review-'+which.lower())
out.mkdir(exist_ok=True)
labels=[r.split('\t')[2:] for r in (saved/'Gallery/library.tsv').read_text(encoding='utf-8').splitlines() if r.startswith('M\t')]
size=192
fps=24
def frame(raw):
    return cv2.add(raw[:,:,:3],cv2.cvtColor(238-(raw[:,:,3].astype(np.uint16)*238//255).astype(np.uint8),cv2.COLOR_GRAY2BGR))
def load(i):
    start=time.monotonic()
    path=src/f'{i:03}.csv'
    while not path.exists():
        if time.monotonic()-start>160:raise RuntimeError(str(path))
        time.sleep(.25)
    q=np.loadtxt(path,delimiter=',')
    r=np.memmap(src/f'{i:03}.bgra',dtype='uint8',mode='r').reshape(-1,size,size,4)
    assert len(q)==len(r)
    return r,q
def review():
    rows=[]
    pages=[]
    stats=[]
    def flush():
        if not rows:return
        name=f'page{len(pages):02}.png'
        cv2.imwrite(str(out/name),np.vstack(rows))
        pages.append(name)
        rows.clear()
    for i,label in enumerate(labels):
        r,q=load(i)
        active=np.where(q[:,1]==i)[0]
        assert active.size and np.all(np.diff(active)==1) and np.isfinite(q).all(),i
        a,b=active.min(),active.max()
        maxangle=q[:,2].argmax()
        edge=np.r_[0:a+8,b-7:len(q)]
        peak=edge[q[edge,2].argmax()]
        mask=r[:,:,:,3]>128
        heights=mask.any(axis=2)
        assert heights.any(axis=1).all(),f'Empty render in {i}'
        widths=mask.any(axis=1)
        floor=heights[:,::-1].argmax(axis=1)
        step=(mask[1:]^mask[:-1]).sum(axis=(1,2))/np.maximum(1,mask[:-1].sum(axis=(1,2)))
        clipped=(heights[:,0]|heights[:,-1]|widths[:,0]|widths[:,-1]).sum()
        stats.append([i,*label,len(q),a,b,round(q[maxangle,2],1),int(q[maxangle,3]),maxangle,round(q[peak,2],1),peak,int(clipped),int(floor.max()),int(np.abs(np.diff(floor)).max()),round(float(step.max()),2),int(step.argmax()+1),int(heights.sum(axis=1).min()),int(heights.sum(axis=1).max())])
        for j,img in enumerate(r):
            if j%40==0:
                row=np.full((41,1412,3),249,np.uint8)
                row[-1]=148
                cv2.putText(row,str(i),(2,16),0,.43,(30,20,10),1,cv2.LINE_AA)
                cv2.putText(row,str(j),(2,32),0,.34,(120,48,80),1,cv2.LINE_AA)
            x=49+j%40*34
            small=cv2.resize(img,(38,38),interpolation=cv2.INTER_AREA)
            row[1:39,x:x+34]=frame(small)[:,2:36]
            row[38:40,x:x+33]=(60,182,105) if a<=j<=b else (217,153,93)
            if q[j,2]>33:row[0:3,x:x+34]=(25,30,205)
            if j%40==39 or j==len(r)-1:
                rows.append(row)
                if len(rows)==32:flush()
        if i%10==0:print(i,len(pages),flush=True)
    flush()
    with (out/'stats.csv').open('w',newline='',encoding='utf8') as f:
        writer=csv.writer(f)
        writer.writerow('id group title frames start end peak joint frame edge edgeFrame clipped floor jump change changeFrame minHeight maxHeight'.split())
        writer.writerows(stats)
    print(len(pages),'sheets',sum(x[3] for x in stats),'frames')
if __name__=='__main__': review()
