# 立体件小样：俯角 38 度、三个转角，按各面贴图着色
import sys,os,json,base64;sys.path.insert(0,'art')
import numpy as np
from PIL import Image
from mbox import key
from scipy import ndimage as nd
def tex(a,s):
    i=nd.distance_transform_edt(~nd.binary_erosion(s,iterations=3),return_distances=False,return_indices=True);return a[i[0],i[1]].astype(float)
def shot(h,V,yaw,sz=330,pitch=.66):
    d=np.array(h['d']);p=np.frombuffer(base64.b64decode(h['v']),'<u2').reshape(-1,3)/4095;t=np.frombuffer(base64.b64decode(h['i']),'<u2').reshape(-1,3);c=np.frombuffer(base64.b64decode(h['c']),'u1')
    w=(p-[.5,0,.5])*d;cy,sy,cp,sp=np.cos(yaw),np.sin(yaw),np.cos(pitch),np.sin(pitch);X=w[:,0]*cy+w[:,2]*sy;Z=-w[:,0]*sy+w[:,2]*cy;Y=w[:,1]*cp-Z*sp;Q=w[:,1]*sp+Z*cp;k=sz*.86/max(np.ptp(X),np.ptp(Y));X=(X-(X.max()+X.min())/2)*k+sz/2;Y=sz/2-(Y-(Y.max()+Y.min())/2)*k
    I=np.full((sz,sz,3),70.);B=np.full((sz,sz),-1e9)
    for tr,cl in zip(t,c):
        x,y,q=X[tr],Y[tr],Q[tr];A=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0])
        if A>=0:continue
        x0,x1,y0,y1=max(0,int(x.min())),min(sz-1,int(x.max())+1),max(0,int(y.min())),min(sz-1,int(y.max())+1);gx,gy=np.meshgrid(np.arange(x0,x1+1),np.arange(y0,y1+1))
        b=((gx-x[0])*(y[2]-y[0])-(x[2]-x[0])*(gy-y[0]))/A;g=((x[1]-x[0])*(gy-y[0])-(gx-x[0])*(y[1]-y[0]))/A;a=1-b-g;zz=a*q[0]+b*q[1]+g*q[2];m=(a>=-.01)&(b>=-.01)&(g>=-.01)&(zz>B[gy,gx])
        if not m.any():continue
        P=[a*p[tr[0],j]+b*p[tr[1],j]+g*p[tr[2],j] for j in range(3)];up=h.get('up')
        if cl in(0,4):n='b' if cl==4 and 'b' in V else 'f';u,v=(P[0] if n=='f' else 1-P[0]),1-P[1]
        elif cl in(1,2):n='s';u,v=1-P[2],1-P[1]
        elif 't' not in V:n='f';u,v=P[0],1-P[1]
        else:n='t';u,v=(1-P[0],1-P[2]) if up else (P[0],P[2])
        tc=h.get('tc');
        if n=='t' and tc:u=tc[0]+(tc[2]-tc[0])*u;v=tc[1]+(tc[3]-tc[1])*v
        im=V.get(n,V['f']);H,W=im.shape[:2];C=im[np.clip((v*H).astype(int),0,H-1),np.clip((u*W).astype(int),0,W-1)]*{0:1,1:.8,2:.7,3:1.08,4:.5}[int(cl)]
        yy,xx=gy[m],gx[m];B[yy,xx]=zz[m];I[yy,xx]=C[m]
    return np.clip(I,0,255).astype('uint8')
if __name__=='__main__':
    MB=json.load(open('art/mbox.json'));HL=json.load(open('art/hull.json'));R=[]
    for k in sys.argv[2:]:
        a,s=key(k);T=tex(a,s);cut=lambda q:T[q[1]:q[3],q[0]:q[2]];b=MB[k];V=dict(f=cut(b[0]),s=cut(b[1]),t=cut(b[2]))
        if k in('wreath','barr','cross'):V.pop('t')
        if k=='wagon':V=dict(f=cut(b[0]),s=cut(b[2]),t=np.rot90(cut(b[1]),1))
        R.append(np.concatenate([shot(HL[k],V,y) for y in(0,.7,-1.57)],1))
    if len(R)%2:R.append(R[0]*0)
    Image.fromarray(np.concatenate([np.concatenate(R[i:i+2],1) for i in range(0,len(R),2)],0)).save(sys.argv[1])
