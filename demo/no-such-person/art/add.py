# 在原图集下面接着放：缺的视图、室内的后墙与家具、地面。原有格子的位置不变
import sys,os,json;sys.path.insert(0,'art')
import numpy as np
from PIL import Image,ImageFilter
from scipy import ndimage as nd
import importlib.util
from hull import build,pack
MB=json.load(open('art/mbox.json'));D='ref/';HP='art/hull.json';HL=json.load(open(HP))
src=open('art/models.py').read();ns={'nd':nd,'np':np,'Image':Image,'ImageFilter':ImageFilter};exec(src[src.index('def clean('):src.index('def hot(')],ns);clean,small=ns['clean'],ns['small']
from mbox import key
J=json.load(open('art/base/models.json'));A=np.array(Image.open('art/base/models_g.png').convert('RGBA')).astype(float);cells=[]
def pinkmask(a):
    r,g,b=a[...,0],a[...,1],a[...,2];return ~((np.minimum(r,b)-g>75)&(r>120)&(b>.62*r))
def cell(k,n,a,s,q,z):
    x0,y0,x1,y1=q;rgb,s2=clean(a[y0:y1,x0:x1].copy(),s[y0:y1,x0:x1].copy());o=small(rgb,s2,max(4,round((x1-x0)*z)),max(4,round((y1-y0)*z)));cells.append((k,n,o));J['g'].setdefault(k,{})[n]=dict(s=[int(x1-x0),int(y1-y0)],r=[],t=[])
a,s=key('cross');cell('cross','s',a,s,MB['cross'][1],.26)
a,s=key('chess');cell('chess','qs',a,s,MB['chess'][3],.13);cell('chess','qt',a,s,MB['chess'][5],.13)
f=D+'models/v_van.webp'
if os.path.exists(f):
    a=np.asarray(Image.open(f).convert('RGB')).astype(int);s=pinkmask(a);l,n=nd.label(s);z=np.bincount(l.ravel());z[0]=0;s=nd.binary_fill_holes(l==z.argmax());i=np.nonzero(s);q=[i[1].min(),i[0].min(),i[1].max()+1,i[0].max()+1];v=a.min(-1);p=(np.minimum(a[...,0],a[...,2])-a[...,1]>18)&s
    for j,c in((0,.55),(1,.7),(2,.95)):a[...,j]=np.where(p,v*c,a[...,j])
    cell('van','b',a,s,q,112/(q[2]-q[0]))
# 室内
FU=json.load(open('art/furn.json')) if os.path.exists('art/furn.json') else {}
prev=[]
for k,items in FU.items():
    f=D+'rooms/f_'+k+'.webp'
    if not os.path.exists(f):print('缺',f);continue
    a=np.asarray(Image.open(f).convert('RGB')).astype(int);s=pinkmask(a);H,W=s.shape;l,n=nd.label(nd.binary_dilation(s,iterations=2));z=np.bincount(l.ravel());bs={}
    for i,o in enumerate(nd.find_objects(l),1):
        if z[i]<700:continue
        cy,cx=(o[0].start+o[0].stop)/2,(o[1].start+o[1].stop)/2;r,c=min(2,int(cy/H*3)),min(2,int(cx/W*3));q=bs.get((r,c));n4=[o[1].start+2,o[0].start+2,o[1].stop-2,o[0].stop-2];bs[r,c]=n4 if not q else [min(q[0],n4[0]),min(q[1],n4[1]),max(q[2],n4[2]),max(q[3],n4[3])]
    for r,it in enumerate(items):
        for c,m in enumerate(it.get('mir',[])): # 图上朝向反了的一格左右翻过来
            if m:b=bs[r,c];Y,X=slice(b[1],b[3]),slice(b[0],b[2]);a[Y,X]=a[Y,X][:,::-1].copy();s[Y,X]=s[Y,X][:,::-1].copy()
        if it.get('solid'): # 镂空的骨架：外形按实心算，空处涂暗
            for c in range(3):b=bs[r,c];Y,X=slice(b[1],b[3]),slice(b[0],b[2]);m=nd.binary_fill_holes(nd.binary_closing(np.pad(s[Y,X],9),iterations=it['solid']))[9:-9,9:-9];a[Y,X]=np.where((m&~s[Y,X])[...,None],[34,25,18],a[Y,X]);s[Y,X]=m|s[Y,X];q=a[Y,X];p=np.minimum(q[...,0],q[...,2])-q[...,1]>12;q[...,1]=np.where(p,q[...,0]*.68,q[...,1]);q[...,2]=np.where(p,q[...,0]*.38,q[...,2]);a[Y,X]=q
        it={k_:v for k_,v in it.items() if k_ not in('mir','solid')};nm='f_'+k+str(r);d=it.pop('d');q=it.pop('box',None) or [bs[r,c] for c in range(3)];cut=lambda b:s[b[1]:b[3],b[0]:b[2]];T=it.pop('T',1);ho=it.pop('hull',{});ro=ho.pop('rot',0);tm=cut(q[2]);tm=np.rot90(tm,ro)
        for n,b,wd in(('f',q[0],d[0]),('s',q[1],d[2]),('t',q[2],d[2] if ro%2 else d[0])):
            if ro and n=='t':a2,s2=np.rot90(a[b[1]:b[3],b[0]:b[2]],ro).copy(),tm.copy();cell(nm,n,a2,s2,[0,0,s2.shape[1],s2.shape[0]],d[0]*62/s2.shape[1])
            else:cell(nm,n,a,s,b,wd*62/(b[2]-b[0]))
        R=build(cut(q[0]),cut(q[1]),tm if T else None,d,**{'tris':520,'n':56,**ho});HL[nm]=pack(*R,d=d,up=ho.get('up',0));prev.append((nm,HL[nm]))
json.dump(HL,open(HP,'w'))
WALL=json.load(open('art/walls.json')) if os.path.exists('art/walls.json') else {}
for k,c in WALL.items():
    f=D+'rooms/w_'+k+'.webp'
    if not os.path.exists(f):print('缺',f);continue
    im=Image.open(f).convert('RGB');W,H=im.size
    if k=='school': # 侧墙用左半边，相框那一条用上面的白墙补掉
        q=np.asarray(im.crop([0,int(c[1]*H),int(.38*W),int(c[3]*H)])).copy();h0,h1=[int((v-c[1])*H) for v in(.44,.55)];n_=h1-h0;q[h0:h1]=q[h0-n_:h0][::-1];q=Image.fromarray(q);w=150;h=round(w*q.height/q.width);o=np.full((h,w,4),130.);o[...,:3]=np.asarray(q.resize((w,h),Image.BOX));cells.append(('ws_school','f',o));J['g']['ws_school']={'f':dict(s=[q.width,q.height],r=[],t=[])}
    im=im.crop([int(c[0]*W),int(c[1]*H),int(c[2]*W),int(c[3]*H)]);w=400;h=round(w*im.height/im.width);o=np.zeros((h,w,4));o[...,:3]=np.asarray(im.resize((w,h),Image.BOX).filter(ImageFilter.UnsharpMask(.8,55,0)));L=o[...,:3].mean(-1)
    E=np.zeros((h,w))
    for e in c[4:]: # 会发光的一块：[x0,y0,x1,y1,强度]
        x0,y0,x1,y1=[int(v) for v in(e[0]*w,e[1]*h,e[2]*w,e[3]*h)];E[y0:y1,x0:x1]=np.clip((L[y0:y1,x0:x1]-e[5] if len(e)>5 else L[y0:y1,x0:x1]-60)/110,0,1)*e[4]
    o[...,3]=130+125*E;cells.append(('w_'+k,'f',o));J['g']['w_'+k]={'f':dict(s=[im.width,im.height],r=[],t=[])}
f=D+'rooms/floor.webp'
if os.path.exists(f):
    im=Image.open(f).convert('RGB');W,H=im.size
    for i,n in enumerate('terra tile cement vinyl wood beige'.split()):
        x,y=i%3*W/3,i//3*H/2;t=im.crop([int(x+W*.02),int(y+H*.03),int(x+W*.313),int(y+H*.47)]);w=150;h=round(w*t.height/t.width);o=np.full((h,w,4),130.);o[...,:3]=np.asarray(t.resize((w,h),Image.BOX).filter(ImageFilter.UnsharpMask(.8,50,0)));cells.append(('fl_'+n,'f',o));J['g']['fl_'+n]={'f':dict(s=[w,h],r=[],t=[])}
AW,P=A.shape[1],5;x=P;y=A.shape[0]+P;hh=0;pos=[]
for k,n,o in sorted(cells,key=lambda c:-c[2].shape[0]):
    h,w=o.shape[:2]
    if x+w+P>AW:x=P;y+=hh+P*2;hh=0
    pos.append((k,n,o,x,y));x+=w+P*2;hh=max(hh,h)
AH=-(-(y+hh+P)//64)*64;S=np.zeros((AH,AW,4));S[:A.shape[0]]=A
for k,n,o,x,y in pos:S[y:y+o.shape[0],x:x+o.shape[1]]=o;J['g'][k][n]['u']=[x,y,x+o.shape[1],y+o.shape[0]]
B=S[A.shape[0]:];i=nd.distance_transform_edt(B[...,3]==0,return_distances=False,return_indices=True);B[...,:3]=B[...,:3][i[0],i[1]]
for k,n,o,x,y in pos:h,w=o.shape[:2];S[y-P:y+h+P,x-P:x+w+P,3]=np.pad(o[...,3],P,mode='edge')
J['z']=[AW,AH];json.dump(J,open('art/models.json','w'),separators=(',',':'));Image.fromarray(np.clip(S,0,255).astype('uint8')).save('art/models.webp',quality=88,method=4,exact=True,alpha_quality=100);print(len(cells),AW,AH,os.path.getsize('art/models.webp'))
if prev:
    from pv import shot
    T=[]
    for nm,h in prev:
        V={}
        for n in'fst':
            u=J['g'][nm][n]['u'];V[n]=S[u[1]:u[3],u[0]:u[2],:3]
        T.append(np.concatenate([shot(h,V,y,230) for y in(0,.6)],1))
    while len(T)%4:T.append(T[0]*0)
    Image.fromarray(np.concatenate([np.concatenate(T[i:i+4],1) for i in range(0,len(T),4)],0)).save('/tmp/nsp-fv.png')
