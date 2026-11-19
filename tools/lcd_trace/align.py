import cv2,numpy as np,json,sys
D=sys.argv[2].rstrip('/')+'/' if len(sys.argv)>2 else './'; OUT=sys.argv[1]  # photos IMG_<n>.JPG in D
W,H=1600,640; K=4032/2000
# rough LCD corners TL,TR,BR,BL read from the 1500x2000 previews
C=dict(
 all=(5096,[(297,620),(1203,620),(1195,985),(290,985)]),
 com0=(5097,[(222,462),(1205,462),(1195,845),(235,845)]),
 com1=(5098,[(185,272),(1365,272),(1330,745),(185,745)]),
 com2=(5099,[(290,360),(1312,350),(1310,768),(298,772)]),
 com3=(5100,[(190,528),(1240,510),(1225,940),(195,945)]),
 segbit0=(5101,[(325,395),(1195,395),(1195,760),(325,745)]),
 segbit1=(5102,[(195,288),(1320,288),(1305,730),(208,730)]),
 segbit2=(5103,[(170,210),(1350,210),(1335,685),(178,685)]),
 segbit3=(5104,[(195,365),(1232,365),(1218,780),(190,780)]),
 segbit4=(5105,[(185,395),(1405,395),(1385,880),(210,880)]),
 segbit5=(5106,[(160,338),(1305,335),(1285,795),(165,790)]),
)
dst=np.float32([[0,0],[W,0],[W,H],[0,H]])
rough={}
for k,(n,c) in C.items():
    img=cv2.imread(f'{D}IMG_{n}.JPG')
    M=cv2.getPerspectiveTransform(np.float32(c)*K,dst)
    rough[k]=(img,M,cv2.warpPerspective(img,M,(W,H),flags=cv2.INTER_AREA))
def enh(r):
    g=cv2.cvtColor(r,cv2.COLOR_BGR2GRAY)
    return cv2.createCLAHE(4.0,(8,8)).apply(g)
sift=cv2.SIFT_create(6000)
ref=enh(rough['all'][2]); kr,dr=sift.detectAndCompute(ref,None)
bf=cv2.BFMatcher()
final={}
for k,(img,M,r) in rough.items():
    if k=='all':
        final[k]=M; cv2.imwrite(f'{OUT}/{k}.png',r); continue
    g=enh(r); kp,de=sift.detectAndCompute(g,None)
    ms=[a for a,b in bf.knnMatch(de,dr,k=2) if a.distance<.8*b.distance]
    src=np.float32([kp[m.queryIdx].pt for m in ms]); d=np.float32([kr[m.trainIdx].pt for m in ms])
    keep=np.linalg.norm(src-d,axis=1)<90
    H2,inl=cv2.findHomography(src[keep],d[keep],cv2.RANSAC,3.0)
    print(k,'matches',len(ms),'inliers',int(inl.sum()),'median disp',round(float(np.median(np.linalg.norm(src-d,axis=1))),1))
    F=H2@M; final[k]=F
    cv2.imwrite(f'{OUT}/{k}.png',cv2.warpPerspective(img,F,(W,H),flags=cv2.INTER_AREA))
np.save(f'{OUT}/hom.npy',final,allow_pickle=True)
# check: blink-like overlay: reference in red channel, each photo in green
base=cv2.cvtColor(cv2.imread(f'{OUT}/all.png'),cv2.COLOR_BGR2GRAY)
rows=[];row=[]
for k in C:
    g=cv2.cvtColor(cv2.imread(f'{OUT}/{k}.png'),cv2.COLOR_BGR2GRAY)
    ov=np.dstack((g,g,base)); ov=cv2.resize(ov,(800,320),interpolation=cv2.INTER_AREA)
    cv2.putText(ov,k,(6,312),0,.7,(0,255,255),2); row.append(ov)
    if len(row)==2: rows.append(np.hstack(row)); row=[]
if row: rows.append(np.hstack(row+[np.zeros_like(row[0])]))
cv2.imwrite(f'{OUT}/overlay.png',np.vstack(rows))
