# 三视图 → 立体：正面、侧面、俯视三个轮廓相交成体，再取光滑外皮并减面。坐标 0..1：x 左→右，y 下→上，z 后→前
import sys,os,json,base64;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image,ImageDraw
from scipy import ndimage as nd
from skimage.measure import marching_cubes
import fast_simplification as fs
def rz(m,w,h):return np.asarray(Image.fromarray((m*255).astype('uint8')).resize((w,h),Image.BOX)).astype(float)/255
# F S T 是裁好的布尔轮廓；dim 是米；up=1 表示俯视图里车头朝上
def build(F,S,T,dim,n=64,tris=700,up=0,parts=(),ell=(),th=.42,fill=(),lim=(),bias=(1.,1.12,1.18)):
    W,H,D=dim;q=max(dim)/n;nx,ny,nz=[max(6,int(round(v/q))) for v in dim]
    f=rz(F,nx,ny)>th;s=rz(S,nz,ny)[:,::-1]>th;V=f[:,None,:]&s[:,:,None]   # y行(上→下), z(后→前), x
    if T is not None:
        t=rz(T,nx,nz)>th
        if up:t=t[::-1,::-1]
        t=nd.binary_dilation(t);V&=t[None]
    yy,zz,xx=np.meshgrid((np.arange(ny)+.5)/ny,(np.arange(nz)+.5)/nz,(np.arange(nx)+.5)/nx,indexing='ij')
    # parts：x 在 [a,b] 之间时，只留侧面图上这个多边形（侧面图坐标 0..1，左边是前）
    for a,b,poly in parts:
        im=Image.new('L',(nz*4,ny*4));ImageDraw.Draw(im).polygon([(p*nz*4,r*ny*4) for p,r in poly],fill=255);m=(np.asarray(im.resize((nz,ny),Image.BOX))>120)[:,::-1];sel=(xx>=a)&(xx<=b);V&=~sel|m[:,:,None]
    # ell：高度在 [y0,y1]（从上数）、x 在 [x0,x1] 的一段按椭圆截面收圆
    if lim: # lim：侧面图上一块区域（从上数的高度、从前数的深度）里，左右只留这么宽，后写的盖住先写的
        h_=np.full(V.shape,.5)
        for y0,y1,z0,z1,hw in lim:h_[(yy>=y0)&(yy<=y1)&(1-zz>=z0)&(1-zz<=z1)]=hw
        V&=abs(xx-.5)<=h_
    for y0,y1,x0,x1,*zr in ell:
        for j in range(ny):
            if not y0<=(j+.5)/ny<=y1:continue
            L=V[j]&(xx[j]>=x0)&(xx[j]<=x1)
            if zr:L&=(1-zz[j]>=zr[0])&(1-zz[j]<=zr[1])
            if not L.any():continue
            iz,ix=np.nonzero(L);cx,cz=(ix.min()+ix.max())/2,(iz.min()+iz.max())/2;rx,rz_=(ix.max()-ix.min()+1)/2,(iz.max()-iz.min()+1)/2;g=((np.arange(nx)-cx)/rx)[None]**2+((np.arange(nz)-cz)/rz_)[:,None]**2<=1.02;V[j]&=~((xx[j]>=x0)&(xx[j]<=x1))|g
    for a in fill:V|=(yy>=a[0])&(yy<=a[1])&(xx>=a[2])&(xx<=a[3])&(zz>=a[4])&(zz<=a[5])
    l,c=nd.label(V,np.ones((3,3,3)));z=np.bincount(l.ravel());z[0]=0;V=z[l]>max(12,V.sum()*.002)
    P=nd.gaussian_filter(np.pad(V,2).astype('float32'),.62);v,tr,_,_=marching_cubes(P,.42);v=v-1.5
    p=np.stack([v[:,2]/nx,1-v[:,0]/ny,v[:,1]/nz],1);w=p*np.array(dim)
    if len(tr)>tris:w,tr=fs.simplify(w.astype('float32'),tr.astype('int32'),target_count=tris,agg=5);
    e1,e2=w[tr[:,1]]-w[tr[:,0]],w[tr[:,2]]-w[tr[:,0]];N=np.cross(e1,e2);ar=np.linalg.norm(N,axis=1);ok=ar>1e-9;tr=tr[ok];N=N[ok]/ar[ok][:,None]
    vol=(w[tr[:,0]]*np.cross(w[tr[:,1]],w[tr[:,2]])).sum()
    if vol<0:tr=tr[:,::-1];N=-N
    K=np.array(bias);A=np.abs(N)*K;c=A.argmax(1);cl=np.where(c==0,np.where(N[:,0]>0,1,2),np.where(c==1,np.where(N[:,1]>0,3,6),np.where(N[:,2]>0,0,4)))   # 0正 1右 2左 3顶 4背 6底
    keep=cl!=6;tr,cl=tr[keep],cl[keep];p=np.clip(w/np.array(dim),0,1);u,inv=np.unique(tr,return_inverse=True);return p[u],inv.reshape(-1,3),cl
def pack(p,t,c,**o):
    b=lambda a:base64.b64encode(a.tobytes()).decode();assert len(p)<65536
    return dict(v=b((p*4095).round().astype('<u2')),i=b(t.astype('<u2')),c=b(c.astype('u1')),n=len(t),**o)
