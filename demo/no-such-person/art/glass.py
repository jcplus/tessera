# 在立面贴图里认出玻璃，透明度记成 100；其余窗框、栏杆仍是实心。从未改过的贴图读起，可以反复跑
import json,os,sys
import numpy as np
from PIL import Image,ImageDraw
from scipy import ndimage as nd
os.chdir(os.path.dirname(os.path.abspath(__file__)));SRC='base/models.webp'
m=json.load(open('models.json'));a=np.array(Image.open(SRC).convert('RGBA'))
SKIP={'d01':{0},'d02':{0},'d03':{0},'d05':{0},'d06':{0},'d11':{0},'d09':{0},'shen':{0},'school':{0,9,10,11},'paper':{0},'flat':{0},'cold':{0,1},'site':{0},'back':{0,1,2}}
OPEN={('shop',0):[(.03,.06,.485,.97),(.525,.06,.97,.97)],('food',0):[(.06,.1,.95,.97)],('food',1):[(.06,.1,.94,.98)],('food',2):[(.05,.1,.93,.97)]}
V=[]
for k,b in m['b'].items():
    f=b['fu'];ux=(f[2]-f[0])/b['n'][0];uy=(f[3]-f[1])/b['n'][1]
    for i,r in enumerate(b['R']):
        if i in SKIP.get(k,()):continue
        x0,y0,x1,y1=[int(round(v)) for v in(f[0]+r[0]*ux,f[1]+r[1]*uy,f[0]+r[2]*ux,f[1]+r[3]*uy)];c=a[y0:y1,x0:x1];L=c[...,:3].astype(float).mean(-1);h,w=L.shape
        if (k,i) in OPEN:
            g=np.zeros((h,w),bool)
            for p,q,s,t in OPEN[k,i]:g[int(q*h):int(t*h),int(p*w):int(s*w)]=1
        else:
            P=np.pad(L,6,mode='constant',constant_values=0 if r[4] else 160)
            if r[4]: # 亮着灯：比近旁最亮处暗得多的细条是窗框和栏杆
                if r[4]==2 and k=='school':D=nd.grey_closing(P,(5,5))-P;T=P-nd.grey_opening(P,(5,5));b_=(T>22)&(P<200)|(D>40)
                else:cl=nd.maximum_filter(nd.gaussian_filter(P,.6),7);b_=P<cl*.62
            else: # 没亮灯：比近旁最暗处亮得多的是窗框
                op=nd.grey_opening(P,(7,7));b_=(P>np.maximum(op+13,op*1.33))|(P>105)
            g=~b_[6:-6,6:-6];g[:2]=g[-2:]=0;g[:,:2]=g[:,-2:]=0
            l,n=nd.label(g);z=np.bincount(l.ravel());z[0]=0;g=z[l]>=6;l,n=nd.label(~g,np.ones((3,3)));z=np.bincount(l.ravel());g|=(~g)&(z[l]<9)
            if r[4]:j=(~g)&(c[...,0].astype(int)-c[...,2]>80);c[j,:3]=(c[j,:3]*.5).astype('uint8')
        A=c[...,3];A[:]=np.where(g,100,np.where(A>130,130 if not r[4] or (k,i) not in OPEN else A,A));V.append((k+str(i),c[...,:3].copy(),g))
Image.fromarray(a).save('base/models_g.png')
O=Image.new('RGB',(12*110,(len(V)+11)//12*230),(60,60,60));d=ImageDraw.Draw(O)
for i,(n,c,g) in enumerate(V):
    x,y=i%12*110,i//12*230;q=min(104/c.shape[1],100/c.shape[0]);s=(max(1,int(c.shape[1]*q)),max(1,int(c.shape[0]*q)));e=c.copy();e[g]=(255,0,255)
    O.paste(Image.fromarray(c).resize(s,0),(x,y+12));O.paste(Image.fromarray(e).resize(s,0),(x,y+118));d.text((x,y),n)
O.save('/tmp/nsp-v1.png');print(len(V),'格')
