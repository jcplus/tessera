# 行道树：树冠的外形、树干粗细取自设计图，枝条按空间占据法长出来。输出折线管：每节两端位置、粗细
import sys,os,json,base64;sys.path.insert(0,'art')
import numpy as np
from mbox import key
MB=json.load(open('art/mbox.json'));a,s=key('tree');b=MB['tree'][0];M=s[b[1]:b[3],b[0]:b[2]];H,W=M.shape;Z=6.4;k=Z/H
def row(y):
    i=np.nonzero(M[min(H-1,int(y))])[0];return (i[0]/W,i[-1]/W) if len(i) else (.5,.5)
base=np.nonzero(M[int(H*.93)])[0];cx=(base[0]+base[-1])/2
env=[(1-j/40,(lambda r:max(abs(r[0]*W-cx),abs(r[1]*W-cx))*k)(row(H*j/40))) for j in range(41)]
R=lambda y:float(np.interp(y/Z,[e[0] for e in env[::-1]],[e[1] for e in env[::-1]]))
OUT=[]
for seed in(3,11,27):
    r=np.random.default_rng(seed);P=[np.array([0,0,0.])];pa=[-1]
    for i in range(1,17):
        y=i*.2;P.append(np.array([.05*np.sin(i*.5+seed),y,.05*np.cos(i*.42+seed)]));pa.append(i-1)
    A=[]
    while len(A)<520:
        y=r.uniform(2.0,Z);q=r.uniform(0,TAU:=6.2832);d=R(y)*np.sqrt(r.uniform(.02,1))*(.92 if y>2.6 else .6);A.append([d*np.cos(q),y,d*np.sin(q)])
    A=np.array(A);D=.21
    for it in range(60):
        N=np.array(P);d=np.linalg.norm(A[:,None]-N[None],axis=2);n=d.argmin(1);m=d.min(1);A=A[m>.26];n=n[m>.26];m=m[m>.26];new=[]
        if not len(A):break
        for i in np.unique(n[m<1.7]):
            if P[i][1]<1.9:continue
            v=(A[(n==i)&(m<1.7)]-P[i]);v/=np.linalg.norm(v,axis=1)[:,None];v=v.sum(0)+np.array([0,.25,0])+r.normal(0,.35,3);v/=np.linalg.norm(v);q=P[i]+v*D
            if min(np.linalg.norm(np.array(P)-q,axis=1))>.1:new.append((q,i))
        if not new or len(P)>900:break
        for q,i in new:P.append(q);pa.append(i)
    P=np.array(P);ch=[[] for _ in P]
    for i,q in enumerate(pa):
        if q>=0:ch[q].append(i)
    w=np.zeros(len(P))
    for i in range(len(P)-1,-1,-1):w[i]=max(.011,sum(w[c]**2.25 for c in ch[i])**(1/2.25)) if ch[i] else .011
    tr=.17/w[1];w=np.where(w>.05,w*min(tr,1.25),w)
    for i in range(17):w[i]=max(w[i],.17-.0045*i)
    w[0]=.25;w[1]=.19
    # 把一串单枝并成一段一段：弯得少的中间点去掉
    seg=[];st=[(0,c) for c in ch[0]]
    while st:
        i,c=st.pop();q=[i,c]
        while len(ch[q[-1]])>=1:
            x=max(ch[q[-1]],key=lambda j:w[j])
            for o in ch[q[-1]]:
                if o!=x:st.append((q[-1],o))
            q.append(x)
        keep=[q[0]]
        for n,j in enumerate(q[1:-1],1):
            u=P[j]-P[keep[-1]];v=P[q[n+1]]-P[j];cs=u@v/np.linalg.norm(u)/np.linalg.norm(v)
            if cs<.93 or np.linalg.norm(u)>.62 or P[j][1]<.45:keep.append(j)
        keep.append(q[-1]);first=1
        for x,y in zip(keep,keep[1:]):
            w0=min(w[x],w[y]*1.35) if first and x!=0 else w[x];seg.append([*P[x],w0,*P[y],w[y] if y!=q[-1] else .006]);first=0
    S=np.array(seg);tri=sum(2*(9 if q[3]>.12 else 6 if q[3]>.05 else 4 if q[3]>.022 else 3) for q in S);OUT.append(base64.b64encode((np.clip(S,-8,8)*4000).round().astype('<i2').tobytes()).decode());print(len(P),len(S),tri,round(float(np.abs(P[:,0]).max()),2),round(float(P[:,1].max()),2))
u=json.load(open('art/hull.json'));u['tree']=OUT;json.dump(u,open('art/hull.json','w'))
