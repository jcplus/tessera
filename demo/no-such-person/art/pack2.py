# 八方向与动作：每张 6 列的动作图切成小人，按同一把尺子缩小，拼成图集
import json,os,sys
import numpy as np
from PIL import Image,ImageFilter,ImageDraw
from scipy import ndimage as nd
D='ref/people2/'
CW,CH,COLS=84,90,48
have={f[:-5] for f in os.listdir(D)}
def load(n,rows):
    a=np.asarray(Image.open(D+n+'.webp').convert('RGB')).astype(int);r,g,b=a[...,0],a[...,1],a[...,2];H,W=r.shape
    m=~((np.minimum(r,b)-g>58)&(r>90));m[:3]=m[-3:]=0;m[:,:3]=m[:,-3:]=0
    lab,k=nd.label(m,np.ones((3,3)));sz=np.bincount(lab.ravel());ob=nd.find_objects(lab)
    big=[i for i in range(1,k+1) if sz[i]>2500];big.sort(key=lambda i:-sz[i])
    slot={}
    for i in big:
        o=ob[i-1];cy=(o[0].start+o[0].stop)/2;cx=(o[1].start+o[1].stop)/2;s=(min(rows-1,int(cy/H*rows)),min(5,int(cx/W*6)));slot.setdefault(s,[]).append(i)
    box={s:[ob[v[0]-1][0].start,ob[v[0]-1][0].stop,ob[v[0]-1][1].start,ob[v[0]-1][1].stop] for s,v in slot.items()}
    for i in range(1,k+1): # 零碎的小块归最近的人
        if i in big or sz[i]<25:continue
        o=ob[i-1];cy=(o[0].start+o[0].stop)/2;cx=(o[1].start+o[1].stop)/2
        d=[(max(b_[0]-cy,0,cy-b_[1])**2+max(b_[2]-cx,0,cx-b_[3])**2,s) for s,b_ in box.items()]
        if d and min(d)[0]<900:slot[min(d)[1]].append(i)
    out={}
    for s,v in slot.items():
        y0=min(ob[i-1][0].start for i in v);y1=max(ob[i-1][0].stop for i in v);x0=min(ob[i-1][1].start for i in v);x1=max(ob[i-1][1].stop for i in v)
        out[s]=(a[y0:y1,x0:x1].astype(float),np.isin(lab[y0:y1,x0:x1],v),y1)
    if len(out)!=rows*6:print('!!',n,'缺',[(r,c) for r in range(rows) for c in range(6) if (r,c) not in out])
    return out
def small(rgb,mm,s):
    rgb=rgb.copy();ex=np.minimum(rgb[...,0],rgb[...,2])-rgb[...,1];edge=np.array(Image.fromarray((mm*255).astype('uint8')).filter(ImageFilter.MinFilter(5)))<128
    v=rgb.min(-1);bad=edge&(ex>26)
    for q in range(3):rgb[...,q]=np.where(bad,v*.8,rgb[...,q])
    H,W=mm.shape;w,h=max(1,round(W*s)),max(1,round(H*s));A=np.asarray(Image.fromarray((mm*255).astype('uint8')).resize((w,h),Image.BOX)).astype(float)/255;o=np.zeros((h,w,3))
    for q in range(3):o[...,q]=np.asarray(Image.fromarray((rgb[...,q]*mm).astype('float32')).resize((w,h),Image.BOX))/np.maximum(A,.05)
    return np.clip(o,0,255).astype('uint8'),A>.5
# 侧面图头偏小、裤子偏蓝：头按 kh 放大，身体按总高压回，横向在脖子处平滑过渡；裤子去掉多余的蓝
FIX=dict(me_sw=(.222,1.2,1.1,.42,.84),me_st=(.235,1.14,1.08,.36,.8),me_sr=(.27,1.1,1.05,1,1),
    me_fw=(.24,1.2,1.08,.4,.84),me_ft=(.235,1.22,1.08,.42,.86),me_fr=(.25,1.12,1.05,.42,.85),
    me_bw=(.235,1.13,1.06,.42,.74),me_bt=(.235,1.13,1.06,.42,.74),me_br=(.23,1.1,1.05,1,1))
# 个别帧远处那条腿没画暗：下半身里圈出它（按下半身宽高的比例），压暗
FAR=dict(me_br=(0,((.47,.3),(.52,.18),(.7,.18),(.7,.42),(1,.42),(1,.75),(.55,.65))),me_fr=(0,((.66,.3),(.9,.15),(1,.15),(1,.45),(.62,.5),(.56,.43))),
    me_bt=(0,((.53,.3),(.58,.13),(.78,.13),(.8,.5),(1,.8),(1,1),(.7,1),(.7,.8))),me_fw=(2,((.42,.24),(.34,.09),(.16,.09),(0,.5),(.25,.9),(.49,.88),(.5,.58),(.32,.42))),
    me_ft=(2,((.52,.28),(.48,.18),(.33,.18),(.25,.5),(.45,.9),(.5,.95),(.55,.85),(.55,.6),(.5,.5))))
def far(o,m,poly):
    H,W=m.shape;h=int(H*.5);p=Image.new('L',(W,H));ImageDraw.Draw(p).polygon([(x*W,h+y*(H-h)) for x,y in poly],fill=255)
    j=(np.asarray(p)>0)&(o[...,0]<o[...,2]+30);o=o.copy();o[j]*=.5;return o
def prop(o,m,chin,kh,kw,sat,lum):
    H,W=m.shape;o=o.copy();yy=np.arange(H)[:,None]/H;j=m&(yy>.53)&(o[...,2]>o[...,0]+6)
    g=o.mean(-1,keepdims=True);o=np.where(j[...,None],(g+(o-g)*sat)*lum,o)
    ch=chin*H;n1=ch*kh;y=np.arange(H)+.5;src=np.clip(np.where(y<n1,y/kh,ch+(y-n1)*(H-ch)/(H-n1)).astype(int),0,H-1)
    u=np.clip((y-n1+H*.01)/(H*.07),0,1);u=u*u*(3-2*u);k=kh+(kw-kh)*u
    q=np.nonzero(m[int(ch*.3):int(ch*.9)].any(0))[0];cx=(q[0]+q[-1])/2;L=int(cx*1.25)+2;R=int((W-cx)*1.25)+2
    xi=np.floor((np.arange(-L,R)+.5)[None]/k[:,None]+cx).astype(int);ok=(xi>=0)&(xi<W);xi=np.clip(xi,0,W-1);yy=src[:,None];M=m[yy,xi]&ok;c=np.nonzero(M.any(0))[0];s=np.s_[:,c[0]:c[-1]+1]
    return o[yy,xi][s],M[s]
cells=[]
def sheet(n,rows,tall,anchor,ref):
    """tall: 站直时的像素高；ref: 用哪些格子量身高；anchor: 每行按头(h)还是按脚(f)对齐"""
    F=load(n,rows)
    if n=='n_q18': # 帽徽、肩章、臂章抹成衣料
        for o,m,_ in F.values():
            h=o.shape[0];g=(o.max(-1)-o.min(-1)<34)&(o.sum(-1)>210)&m;yy=np.arange(h)[:,None]/h
            for a,b,c in((0,.13,(36,46,68)),(.27,.42,(52,68,88))):o[g&(yy>=a)&(yy<b)&(np.asarray(o[...,2]>=o[...,0]-6))]=c
    if n in FAR:k=(0,FAR[n][0]);F[k]=(far(*F[k][:2],FAR[n][1]),*F[k][1:])
    if n in FIX:F={k:(*prop(o,m,*FIX[n]),y) for k,(o,m,y) in F.items()}
    s=tall/np.median([F[k][1].shape[0] for k in ref if k in F]);T=[];idx={}
    for k in sorted(F):
        o,m=small(F[k][0],F[k][1],s);h,w=m.shape
        if anchor[k[0]]=='h':t=np.nonzero(m[:int(h*.3)].any(0))[0];bx=(t[0]+t[-1])/2;t=np.nonzero(m[int(h*.4):int(h*.65)].any(0))[0];bx=bx*.6+(t[0]+t[-1])/2*.4
        else:t=np.nonzero(m[-max(4,h//9):].any(0))[0];bx=(t[0]+t[-1])/2
        c=np.zeros((CH,CW,4),'uint8');ox=int(round(CW/2-bx));oy=CH-2-h
        if w<=CW-2:ox=max(1,min(ox,CW-w-1))
        for y in range(max(0,-oy),h):
            q=np.nonzero(m[y])[0];q=q[(q+ox>=0)&(q+ox<CW)];c[y+oy,q+ox,:3]=o[y,q];c[y+oy,q+ox,3]=255
        T.append(c);idx[k]=len(cells)+len(T)-1
    st=np.concatenate(T,1);im=np.asarray(Image.fromarray(st[...,:3]).filter(ImageFilter.UnsharpMask(.8,70,0)).quantize(96,dither=0).convert('RGB'))
    for i,c in enumerate(T):c[...,:3]=im[:,i*CW:(i+1)*CW]*(c[...,3:]>0);cells.append(c)
    ex=next(iter(idx.values()));return lambda r,c:idx.get((r,c),ex)
R1=[(0,i) for i in range(5)]
C={}
A1='pant hand phone call warm shiver pick touch push give cough back fright cover kneel bow paper rise'.split()
A2='push knock pick touch give fright kneel bow paper rise droop wipe'.split()
def walkset(o,key,a,b,tall,ref=None):
    if a not in have or b not in have:return
    f=sheet(a,3,tall,'hhh',[(r,i) for r in range(3) for i in range(6)]);g=sheet(b,2,tall,'hh',[(r,i) for r in range(2) for i in range(6)])
    o[key]=[[f(r,i) for i in range(6)] for r in range(3)]+[[g(r,i) for i in range(6)] for r in range(2)]
ME=77
me=C['me']={};mt=C['meT']={}
walkset(me,'w','me_w1','me_w2',ME);walkset(me,'r','me_r1','me_r2',ME-4);walkset(mt,'w','me_t1','me_t2',ME)
if 'me_s' in have:
    f=sheet('me_s',2,ME,'hh',R1);me['d']=[f(0,i) for i in range(5)];mt['d']=[f(1,i) for i in range(5)];me['a']={'look':f(0,5)};mt['a']={'look':f(1,5)};mt['d'][3]=mt['w'][3][2]
else:
    for o in(me,mt):
        if 'w' in o:o['d']=[w[2] for w in o['w']]
        o['a']={}
if 'me_a1' in have:
    f=sheet('me_a1',3,ME,'fff',[(0,i) for i in(1,2,3,4)]);me['a'].update({k:f(i//6,i%6) for i,k in enumerate(A1)})
if 'me_a2' in have:
    f=sheet('me_a2',2,ME,'ff',[(0,0),(0,1),(1,4),(1,5)]);me['b']={k:f(i//6,i%6) for i,k in enumerate(A2)}
# 侧面走、跑另出的单行图：左右腿真的交替
SIDE=[(0,i) for i in range(6)]
for o,key,n,tall in((me,'w','me_sw',ME),(mt,'w','me_st',ME),(me,'r','me_sr',ME-4)):
    if n in have and key in o:f=sheet(n,1,tall,'h',SIDE);o[key][2]=[f(0,i) for i in range(6)]
# 斜前（行号 1）、斜后（行号 3）同样另出
for q,v in((1,'f'),(3,'b')):
    for o,key,k,tall in((me,'w','w',ME),(mt,'w','t',ME),(me,'r','r',ME-4)):
        n=f'me_{v}{k}'
        if n in have and key in o:f=sheet(n,1,tall,'h',SIDE);o[key][q]=[f(0,i) for i in range(6)]
KID=57
TALL=dict(d05=KID,mother=72,uncle=76,shop=75,father=76,d01=69,d03=69,d06=72,d09=77,d11=73,d12=69,yan=73,teach=74,q01=72,q04=76,q06=69,q07=71,q08=74,q14=72,q15=73,q16=69,q19=73,q20=74,q22=73,q24=73,q25=77,q26=73,cold=73,h3=75,h4=73)
SEAT=dict(d02=61,d07=61,d07b=61,q05=65,q17=62,q28=65)
kid=C['d05']={}
walkset(kid,'w','kid_w1','kid_w2',KID)
T='say low no sigh fright own'.split()
for n in sorted(have):
    if n[:2]!='n_':continue
    k=n[2:]
    if k in('h1','h2'):f=sheet(n,2,55,'ff',[(1,i) for i in range(5)]);C[k]=dict(d=[f(1,i) for i in range(5)],h=[f(0,i) for i in range(6)],hb=1,a=dict(look=f(1,5)));continue
    if k in('h3','h4'):f=sheet(n,3,TALL[k],'fff',R1);C[k]=dict(d=[f(2,i) for i in range(5)],h=[f(1,i) for i in range(6)],hb=1,a=dict(own=f(2,5),look=f(2,1)));continue
    if k in SEAT:f=sheet(n,3,SEAT[k],'fff',R1);C[k]=dict(d=[f(0,0),f(0,1),f(0,2),f(0,1),f(0,0)],h=[f(1,i) for i in range(6)],a=dict(look=f(0,4),lookl=f(0,3),down=f(0,5),**{t:f(2,i) for i,t in enumerate(T)}));continue
    f=sheet(n,3,TALL.get(k,77),'hff',R1);C.setdefault(k,{}).update(d=[f(0,i) for i in range(5)],h=[f(1,i) for i in range(6)],a=dict(look=f(0,5),**{t:f(2,i) for i,t in enumerate(T)}))
for k in('d03','q29'):
    if k in C:C[k]['a'].pop('look',0) # 回头画成了背影
for k in('d09','d12','father','mother','q12','q14','q21','kiln'):
    if 'own' in C.get(k,{}).get('a',{}):C[k]['a']['down']=C[k]['a'].pop('own') # 蹲下或跪下的，说话时不用
if 'yan' in C:h=C['yan']['h'];C['yan']['h']=[h[0],h[0],h[1],h[1],h[0],C['yan']['d'][1]]
# 三个纸人不动，沿用原图
old=json.load(open('art/base/people.json'));om=np.asarray(Image.open('art/base/people.webp').convert('RGBA'))
def oc(i):cells.append(om[i//24*90:(i//24+1)*90,i%24*84:(i%24+1)*84].copy());return len(cells)-1
for k in('paperA','paperB','paperC'):f,b,s=[oc(old[k][q][0]) for q in range(3)];C[k]=dict(d=[f,f,s,b,b])
for k in old:
    if 'd' not in C.get(k,{}): # 还没有新图的先用旧图
        f,b,s=[oc(old[k][q][0]) for q in range(3)];x=old[k][4] if old[k][4]>=0 else old[k][3] if k[0]=='h' else -1
        if x>=0:f=b=s=oc(x)
        C.setdefault(k,{}).update(d=[f,f,s,b,b]);print('旧图',k,end=' ')
R=-(-len(cells)//COLS);S=np.zeros((R*CH,COLS*CW,4),'uint8')
for i,c in enumerate(cells):S[i//COLS*CH:(i//COLS+1)*CH,i%COLS*CW:(i%COLS+1)*CW]=c
im=Image.fromarray(S);im.save('art/people.webp',lossless=True,quality=90,method=4);json.dump(C,open('art/people.json','w'),separators=(',',':'))
bg=Image.new('RGBA',im.size,(96,104,120,255));bg.alpha_composite(im);bg.convert('RGB').save('/tmp/nsp-people-view.png')
print(len(cells),im.size,os.path.getsize('art/people.webp'))
