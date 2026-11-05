import cv2,numpy as np,json,sys
from collections import Counter
OUT=sys.argv[1]; d=np.load(f'{OUT}/codes.npz'); Ns,Nref=d['N'],d['Nref']; W,H=1600,640
OFF=np.median(Ns,axis=-1)  # unused here
OFFV=0.88
mid=(Nref+OFFV)/2
on=Ns<mid[...,None]
valid=Nref<.74
com=on[...,:4]; bits=on[...,4:]
cm=com.sum(-1); seg=(bits*(1<<np.arange(6))).sum(-1); c=com.argmax(-1)
good=valid&(cm==1)
code=np.where(good,c*64+seg+1,0).astype(np.int32)
PINS={5:22,6:23,7:34,8:35,9:36,10:37,11:21,12:39,13:38,14:32,15:31,16:30,17:27,18:28,19:26,20:0,21:24,22:1,23:4,24:2,25:3,26:25,27:29,28:5,29:8,30:10,31:7,32:9,33:11,34:12,35:13,36:6,37:15,38:17}
VAL=set(PINS.values())
rng=np.random.RandomState(5)
vis=np.full((H,W,3),255,np.uint8); out=[]; tiny=[]
for u in np.unique(code):
    if u==0: continue
    ci,s=(u-1)//64,(u-1)%64
    m=(code==u).astype(np.uint8)
    n,lab,st,cen=cv2.connectedComponentsWithStats(m,connectivity=8)
    idx=[i for i in range(1,n) if st[i][4]>=12]
    if not idx: continue
    tot=sum(st[i][4] for i in idx)
    rec=dict(c=int(ci),s=int(s),area=int(tot),parts=[dict(x=int(st[i][0]),y=int(st[i][1]),w=int(st[i][2]),h=int(st[i][3]),a=int(st[i][4]),cx=round(float(cen[i][0]),1),cy=round(float(cen[i][1]),1)) for i in idx])
    out.append(rec)
    if s in VAL:
        col=tuple(int(x) for x in rng.randint(20,210,3))
        for i in idx: vis[lab==i]=col
json.dump(out,open(f'{OUT}/codes2.json','w'))
out.sort(key=lambda o:-o['area'])
cells=[o for o in out if o['s'] in VAL and o['area']>=40]
print('cells on valid lines',len(cells))
bad=[(o['s'],o['c'],o['area']) for o in out if o['s'] not in VAL and o['area']>=40]; print('on invalid lines',sorted(bad))
for o in cells:
    p=max(o['parts'],key=lambda p:p['a'])
    t=f"{o['c']}.{o['s']}"
    x,y=int(p['cx'])-16,int(p['cy'])+5
    cv2.putText(vis,t,(x,y),0,.42,(255,255,255),3,cv2.LINE_AA); cv2.putText(vis,t,(x,y),0,.42,(0,0,0),1,cv2.LINE_AA)
cv2.imwrite(f'{OUT}/viz2.png',vis)
tab={}
for o in cells: tab.setdefault(o['s'],{})[o['c']]=o['area']
for s in sorted(VAL): print('seg',s,'pin',next(k for k,v in PINS.items() if v==s),{c:tab.get(s,{}).get(c,0) for c in range(4)})
