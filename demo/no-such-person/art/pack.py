import sys,json;sys.path.insert(0,'art')
from cut import *
import os
CW,CH,COLS=84,90,24
box=json.load(open('art/box.json'));cache={}
SC=dict(zip(('p1-family','p2','p3','p4','p5','p6','p7','p8','p9','poses','walk-me','walk-torch','walk-child','sits'),(.238,.25,.245,.238,.222,.248,.245,.235,.234,.152,.23,.23,.247,.079)))
def get(f,i,flip=0,fix=None):
    if f not in cache:cache[f]=key(f)
    a,m=cache[f];x0,y0,x1,y1=box[f][i];pad=3
    c=comps(m[y0:y1,x0:x1]) # 只留最大的一块
    cs,l=c;mm=m[y0:y1,x0:x1].copy();big=[q[4] for q in cs]
    big=[q for q in big]
    H,W=mm.shape;mm&=np.isin(l,big)
    rgb=a[y0:y1,x0:x1].astype(float).copy()
    if y1>1080 and x1>1835 and f in('p1-family','p3','p4','p5','p6','p7','p8','p9') and i==17: # 右下角压了字，脚用同一人正面图的脚
        X0,Y0,X1,Y1=box[f][5];n=y1-1080;fa=a[Y1-n:Y1,X0:X1];fm=m[Y1-n:Y1,X0:X1]
        up=np.nonzero(mm[H-n-40:H-n].any(0))[0];cu=(up[0]+up[-1])//2;fu=np.nonzero(m[Y1-n-40:Y1-n,X0:X1].any(0))[0];cf=(fu[0]+fu[-1])//2
        mm[H-n:]=0
        for x in range(X1-X0):
            q=x-cf+cu
            if 0<=q<W:mm[H-n:,q]=fm[:,x];rgb[H-n:,q]=fa[:,x]
    # 去洋红边
    g=rgb[...,1];ex=np.minimum(rgb[...,0],rgb[...,2])-g;edge=np.array(Image.fromarray((mm*255).astype('uint8')).filter(ImageFilter.MinFilter(7)))<128
    bad=edge&(ex>26);v=rgb.min(-1);
    for q in range(3):rgb[...,q]=np.where(bad,v*.8,rgb[...,q])
    s=(SC.get(f) or SI[f,i])*KD.get((f,i),1)
    if (f,i) in WP:rgb,mm=warp(rgb,mm,s,*WP[f,i]);H,W=mm.shape
    w,h=max(1,round(W*s)),max(1,round(H*s))
    al=Image.fromarray((mm*255).astype('uint8')).resize((w,h),Image.BOX);A=np.asarray(al).astype(float)/255
    out=np.zeros((h,w,4),'uint8')
    for q in range(3):
        z=np.asarray(Image.fromarray((rgb[...,q]*mm).astype('float32')).resize((w,h),Image.BOX));out[...,q]=np.clip(z/np.maximum(A,.05),0,255)
    im=Image.fromarray(out[...,:3]).filter(ImageFilter.UnsharpMask(.8,70,0)).quantize(48,dither=0).convert('RGB')
    o=np.dstack([np.asarray(im),((A>.5)*255).astype('uint8')]);
    if flip:o=o[:,::-1]
    return o
# 头身比例统一：头（到下巴）按目标头宽等比放大，下巴以下按目标身高压缩，横向在脖子处平滑过渡
WP={}
def warp(rgb,mm,s,c,hw,B,HT=25,wb=None):
    H,W=mm.shape;sh=HT/hw;ch=c*H;hv=B/(s*(H-ch));bw=wb or 1+(sh-1)*.4
    n1=round(ch*sh);n2=round((H-ch)*hv);N=n1+n2;y=np.arange(N)+.5;src=np.where(y<n1,y/sh,ch+(y-n1)/hv);src=np.clip(src.astype(int),0,H-1)
    u=np.clip((y-n1+1.5/s)/(6/s),0,1);u=u*u*(3-2*u);k=sh+(bw-sh)*u
    q=mm[int(ch*.45):max(int(ch*.95),int(ch*.45)+1)];xs=np.nonzero(q.any(0))[0];cx=float(np.average(np.arange(W),weights=q.sum(0)+1e-6)) if len(xs) else W/2
    M_=max(sh,bw,1);L=int(np.ceil(cx*M_))+2;R=int(np.ceil((W-cx)*M_))+2;X=(np.arange(-L,R)+.5)[None]/k[:,None]+cx;xi=np.floor(X).astype(int);ok=(xi>=0)&(xi<W);xi=np.clip(xi,0,W-1);yy=src[:,None]
    m2=mm[yy,xi]&ok;c2=np.nonzero(m2.any(0))[0];r2=np.nonzero(m2.any(1))[0];sl=np.s_[r2[0]:r2[-1]+1,c2[0]:c2[-1]+1];return rgb[yy,xi][sl],m2[sl]
cells=[];idx={}
def cell(f,i,flip=0,cx=None):
    k=(f,i,flip)
    if k in idx:return idx[k]
    o=get(f,i,flip);h,w=o.shape[:2];c=np.zeros((CH,CW,4),'uint8')
    # 以头部中心对齐
    top=np.nonzero(o[:int(h*.3),:,3].any(0))[0];hx=(top[0]+top[-1])/2 if f not in('poses','sits') else w/2
    ft=np.nonzero(o[-6:,:,3].any(0))[0];bx=(ft[0]+ft[-1])/2 if len(ft) else hx
    ox=int(round(CW/2-(hx*.75+bx*.25)));ox=max(1-0,min(ox,CW-w-1)) if w<CW-2 else (CW-w)//2;oy=CH-2-h
    for y in range(h):
        for x in range(w):
            X,Y=x+ox,y+oy
            if o[y,x,3] and 0<=X<CW and 0<=Y<CH:c[Y,X]=o[y,x]
    idx[k]=len(cells);cells.append(c);return idx[k]
M={}
def std(f,ids):
    for i,k in enumerate(ids):
        if k:M[k]=dict(f=(f,i),s=(f,i+6),b=(f,i+12))
std('p1-family',['me','father','mother','uncle','shop','guard'])
M['d01']=dict(f=('p2',0),s=('p2',1),b=('p2',18));M['d04']=dict(f=('p2',2),s=('p2',10),b=('p2',2));M['d03']=dict(f=('p2',3),s=('p2',11),b=('p2',19))
M['d05']=dict(f=('p2',4),s=('p2',12),b=('p2',20));M['d06']=dict(f=('p2',5),s=('p2',13),b=('p2',21));M['d08']=dict(f=('p2',7),s=('p2',14),b=('p2',23))
std('p3',['d09','d10','d11','d12','yan','teach']);M['teach']['s']=M['teach']['f']
std('p4',['q01','q02','q03','q04','q05','q06']);std('p5',['q07','q08','q09','q10','q11','q12'])
std('p6',['q13',None,'q15','q16','q17','q18']);M['q13']['s']=('p6',1);M['q14']=dict(f=('p6',6),s=('p6',7),b=('p6',7));M['q16']['s']=M['q16']['f']
std('p7',['q19','q20','q21','q22','q23','q24'])
for k in('q19','q20','q21'):M[k]['s']=M[k]['f']
std('p8',['q25','q26','q27','q28','q29','cold']);std('p9',['kiln','paperA','paperB','paperC','h3','h4']);M['paperA']['s']=M['paperA']['f']
KD={}
M['h1']=dict(M['father']);M['h2']=dict(M['mother'])
for i,k in enumerate(['me','h1','h2','h3','h4']):M[k]['k']=('poses',i)
for i,k in enumerate(['d02','d07','d07b']):M[k]=dict(f=('poses',5+i),s=('poses',5+i),b=('poses',5+i),c=('poses',5+i))
if 'sits' in box:
    for i,k in enumerate(['q05','q28','q17']):M[k]['c']=('sits',i)
SI={}
for f,ks in(('more-a',['d06','d09','teach','q04','q05','q07','q12']),('more-b',['q16','q19','q20','q21','q25','cold','paperA'])):
    for i,k in enumerate(ks):
        F,j=M[k]['f'];b=box[F][j];q=box[f][i];SI[f,i]=(b[3]-b[1])*SC[F]/(q[3]-q[1]);M[k]['s']=(f,i)
for k,fl in(('d04',0),('d10',1),('q14',0),('q26',1)): # 背面单图；拿东西的两人翻过来，东西仍在右手
    n='k_'+k+'b';F,j=M[k]['f'];b=box[F][j];q=box[n][0];SI[n,0]=(b[3]-b[1])*SC[F]/(q[3]-q[1]);M[k]['b']=(n,0,fl)
# 名字: 下巴位置（占全高）, 头宽像素, 下巴以下的目标高度, 目标头宽
MEN,WO,OL,TE=53,49.5,48.5,49
PR=dict(father=(.36,23,50),mother=(.32,24.7,49),uncle=(.35,25.3,50),shop=(.33,24.5,51),guard=(.36,25,49),d01=(.27,19.6,OL,24),d04=(.255,18.6,MEN),d03=(.255,20.8,OL,24),d06=(.265,20,50),d08=(.28,20,MEN),d09=(.285,23.5,MEN),d11=(.3,24.6,WO),d12=(.36,23.3,48,24),
 yan=(.31,25,WO),teach=(.31,25,OL),q01=(.3,22.4,WO,24),q02=(.3,22.7,MEN),q03=(.31,24,51),q04=(.29,20.5,MEN),q05=(.29,21.9,51),q06=(.33,24.8,OL),q07=(.24,19.4,TE,24),q08=(.255,16.8,47,23.5),q09=(.29,19.6,MEN),q10=(.235,19.4,MEN),q11=(.245,19.4,MEN),q12=(.22,18.9,MEN),
 q13=(.35,25.5,50),q15=(.32,23.2,WO,24),q16=(.33,26,OL),q17=(.35,28,51,28),q18=(.35,24.5,51),q14=(.33,24.2,WO),q19=(.25,20.5,WO,24),q20=(.3,20.5,MEN),q21=(.28,20.5,MEN),q22=(.28,21.6,WO,24),q23=(.305,23.6,MEN),q24=(.28,21.6,50,24),q25=(.35,24.2,52),q26=(.36,26,49),q27=(.3,25.8,52),q28=(.3,23.6,51),q29=(.32,24.5,50),
 cold=(.3,26.5,WO),kiln=(.33,23.3,51),paperA=(.285,21.3,WO,24),paperB=(.29,20,WO,24),paperC=(.3,24.5,53),h3=(.38,22,48),h4=(.34,24.5,49))
for k,v in PR.items():
    for d in 'fsb':WP[M[k][d][:2]]=v
for i,v in enumerate([(.2,17,43),(.25,16,42),(.23,17,41,24),(.34,17,43),(.27,15.5,41,23)]):WP['poses',i]=(*v,*([25] if len(v)<4 else []),1.12)
for i,v in enumerate([(.28,18.5,50),(.27,17.8,51),(.26,18,51)]):WP['poses',5+i]=(*v,25,1.08)
for i,v in enumerate([(.19,13.5,49,24,1.27),(.23,13,48,22,1.3),(.24,15.5,47,25,1.18)]):WP['sits',i]=v
# 小孩：站着和走路一样高
def fit(f,i,h):q=box[f][i];return h/((q[3]-q[1])*(SC.get(f) or SI[f,i]))
KD={}
for d in 'fbs':KD[M['d05'][d][:2]]=fit(*M['d05'][d][:2],62)
for o in(0,6,12):
    z=np.mean([fit('walk-child',o+j,62) for j in range(6)])
    for j in range(6):KD['walk-child',o+j]=z if o else (z+fit('walk-child',j,62)*2)/3
for f in('walk-me','walk-torch'):
    for j in range(12,18):KD[f,j]=.97
W_={'me':dict(f=[1,1,3,2,2,0],s=[0,4,None,3,4,None],b=[2,2,1,4,4,1],sh='walk-me'),'d05':dict(f=[2,2,0,5,5,0],s=[2,3,4,5,3,4],b=[1,1,0,(4,1),(4,1),0],sh='walk-child')}
SP={}
for k,v in M.items():
    e=[]
    for d in 'fbs':
        e.append([cell(*v[d])])
        if k in W_:
            for q in W_[k][d]:
                fl=0
                if q is None:e[-1].append(cell(*v[d]));continue
                if isinstance(q,tuple):q,fl=q
                e[-1].append(cell(W_[k]['sh'],q+{'f':0,'s':6,'b':12}[d],fl))
    e.append(cell(*v['k']) if 'k' in v else -1);e.append(cell(*v['c']) if 'c' in v else -1);SP[k]=e
# 拿手电的一套：走路取新图；侧面站立把手电与小臂接到原站姿上
T='walk-torch';side=cells[cell(*M['me']['s'])].copy();wk=cells[cell(T,6)];hit=np.zeros((CH,CW),bool)
xf=np.nonzero(side[44:58,:,3].any(0))[0][0]+3
for y in range(42,68):
    for x in range(CW):
        if wk[y,x,3] and x<=xf:side[y,x]=wk[y,x]
cells.append(side);SI_=len(cells)-1
SP['meT']=[[cell(T,0)]+[cell(T,q) for q in(1,1,4,2,2,0)],[cell(T,12)]+[cell(T,12+q) for q in(2,2,1,4,4,1)],[SI_]+[SI_ if q is None else cell(T,6+q) for q in(0,4,None,3,4,None)],SP['me'][3],-1]
c=cells[M['q18'] and idx[('p6',5,0)]] # 帽徽与臂章抹掉
for x0,y0,x1,y1,sx,sy in((35,12,45,22,30,17),(57,42,65,50,57,53)):
    for y in range(y0,y1):
        for x in range(x0,x1):
            if c[y,x,3] and c[y,x,:3].astype(int).sum()>150:c[y,x,:3]=c[sy,sx,:3]
R=-(-len(cells)//COLS);S=np.zeros((R*CH,COLS*CW,4),'uint8')
for i,c in enumerate(cells):S[i//COLS*CH:(i//COLS+1)*CH,i%COLS*CW:(i%COLS+1)*CW]=c
im=Image.fromarray(S);im.save('art/people.webp',lossless=True,quality=100,method=4);json.dump(SP,open('art/people.json','w'),separators=(',',':'))
bg=Image.new('RGBA',im.size,(96,104,120,255));bg.alpha_composite(im);bg.convert('RGB').save('/tmp/nsp-people-view.png')
print(len(cells),im.size,os.path.getsize('art/people.webp'))
