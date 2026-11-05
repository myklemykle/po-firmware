import cv2,numpy as np,json,sys,collections
OUT=sys.argv[1]; W,H=1600,640
keys=['com0','com1','com2','com3','segbit0','segbit1','segbit2','segbit3','segbit4','segbit5']
def enh(r): return cv2.createCLAHE(4.0,(8,8)).apply(cv2.cvtColor(r,cv2.COLOR_BGR2GRAY))
sift=cv2.SIFT_create(8000); ref=cv2.imread(f'{OUT}/all.png'); kr,dr=sift.detectAndCompute(enh(ref),None); bf=cv2.BFMatcher()
imgs={}
for k in keys:
    r=cv2.imread(f'{OUT}/{k}.png')
    for it in range(2):
        kp,de=sift.detectAndCompute(enh(r),None)
        ms=[a for a,b in bf.knnMatch(de,dr,k=2) if a.distance<.85*b.distance]
        s=np.float32([kp[m.queryIdx].pt for m in ms]); d=np.float32([kr[m.trainIdx].pt for m in ms])
        keep=np.linalg.norm(s-d,axis=1)<25
        Hh,inl=cv2.findHomography(s[keep],d[keep],cv2.RANSAC,2.0)
        r=cv2.warpPerspective(r,Hh,(W,H),flags=cv2.INTER_LINEAR)
    print(k,'pass2 inliers',int(inl.sum()))
    imgs[k]=r; cv2.imwrite(f'{OUT}/aligned_{k}.png',r)
def norm(img):
    g=cv2.cvtColor(img,cv2.COLOR_BGR2GRAY).astype(np.float32)
    # background: bright percentile in a big window
    small=cv2.resize(g,(W//8,H//8),interpolation=cv2.INTER_AREA)
    bg=cv2.dilate(small,np.ones((13,13),np.uint8)); bg=cv2.GaussianBlur(bg,(0,0),6)
    return g/np.maximum(cv2.resize(bg,(W,H),interpolation=cv2.INTER_LINEAR),1)
Nref=norm(ref)
N={k:norm(imgs[k]) for k in keys}
print('ref dark frac',float((Nref<.45).mean()))
for k in keys:
    v=N[k][Nref<.45]; print(k,'percentiles',np.percentile(v,[5,25,50,75,95]).round(2).tolist())
# histogram-based threshold per photo (Otsu over reference-dark pixels)
th={}
for k in keys:
    v=(N[k][Nref<.45]*255).clip(0,255).astype(np.uint8)
    t,_=cv2.threshold(v,0,255,cv2.THRESH_BINARY+cv2.THRESH_OTSU); th[k]=t/255
print('thresholds',{k:round(v,2) for k,v in th.items()})
mask=(Nref<.5).astype(np.uint8)
valid=mask>0
com=np.stack([N[f'com{c}']<th[f'com{c}'] for c in range(4)],-1)
bits=np.stack([N[f'segbit{b}']<th[f'segbit{b}'] for b in range(6)],-1)
seg=(bits*(1<<np.arange(6))).sum(-1)
np.savez_compressed(f'{OUT}/codes.npz',mask=mask,com=com,bits=bits,N=np.stack([N[k] for k in keys],-1),Nref=Nref)
cm=com.sum(-1)
print('pixels ref-dark',int(valid.sum()),'exactly-one-COM',int((valid&(cm==1)).sum()),'zero',int((valid&(cm==0)).sum()),'multi',int((valid&(cm>1)).sum()))
# per connected region vote
PINS={5:22,6:23,7:34,8:35,9:36,10:37,11:21,12:39,13:38,14:32,15:31,16:30,17:27,18:28,19:26,20:0,21:24,22:1,23:4,24:2,25:3,26:25,27:29,28:5,29:8,30:10,31:7,32:9,33:11,34:12,35:13,36:6,37:15,38:17}
SEG2PIN={v:k for k,v in PINS.items()}
n,lab,st,cen=cv2.connectedComponentsWithStats(mask,connectivity=4)
rows=[]
for i in range(1,n):
    x,y,w,h,a=st[i]
    if a<12: continue
    if x<3 or y<3 or x+w>W-3 or y+h>H-3: continue
    m=lab==i
    cs=com[m].mean(0); bs=bits[m].mean(0)
    c=int(cs.argmax()); s=int(((bs>.5)*(1<<np.arange(6))).sum())
    conf=min(cs[c],*[max(b,1-b) for b in bs])
    rows.append(dict(i=int(i),x=int(x),y=int(y),w=int(w),h=int(h),a=int(a),c=c,s=s,conf=round(float(conf),2),pin=SEG2PIN.get(s,-1),cs=[round(float(v),2) for v in cs],bs=[round(float(v),2) for v in bs]))
json.dump(rows,open(f'{OUT}/regions.json','w'),indent=0)
print('regions',len(rows),'low conf',sum(r['conf']<.8 for r in rows),'bad seg',sum(r['pin']<0 for r in rows))
print(collections.Counter((r['c'],r['s']) for r in rows).most_common(8))
