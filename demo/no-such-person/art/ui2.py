# 界面设计图 → 部件
import sys;sys.path.insert(0,'art')
import numpy as np,os,json
from PIL import Image
from scipy import ndimage as nd
P='ref/ui/g-'
def load(f):return np.asarray(Image.open(P+f+'.webp').convert('RGB')).astype(float)
def boxes(m,mn,grow=3):
    l,n=nd.label(nd.binary_dilation(m,iterations=grow));sz=np.bincount(l.ravel());return [(o[1].start,o[0].start,o[1].stop,o[0].stop) for i,o in enumerate(nd.find_objects(l),1) if sz[i]>mn]
def mag(f):
    a=load(f);r,g,b=a[...,0],a[...,1],a[...,2];m=np.minimum(r,b)-g;al=1-np.clip((m-45)/(130-45),0,1)*(b>.6*r)
    ed=nd.distance_transform_edt(al>.5)<5;ex=np.maximum(m,0)*ed*(b>.55*r);a[...,0]-=ex*.8;a[...,2]-=ex*.95;return a,al
def save(a,al,b,name,w,q=84,sq=0):
    x0,y0,x1,y1=b;im=Image.fromarray(np.dstack([a,al*255]).clip(0,255).astype('uint8')[y0:y1,x0:x1])
    if sq:
        n=max(im.size);c=Image.new('RGBA',(n,n));c.paste(im,((n-im.width)//2,(n-im.height)//2));im=c
    im=im.resize((w,round(im.height*w/im.width)),Image.LANCZOS)
    if name:im.save(f'art/{name}.webp',quality=q,method=6);print(name,im.size,os.path.getsize(f'art/{name}.webp'))
    return im
def kit(f,names,mn=4000):
    a,al=mag(f);B=boxes(al>.5,mn);B.sort(key=lambda b:(b[1]//(60 if f!='hud' else 330),b[0]));print(f,B);assert len(B)>=len(names),len(B)
    for b,(n,w) in zip(B,names):save(a,al,b,n,w)
if __name__=='__main__':
    do=sys.argv[1:]
    if 'dlg' in do:kit('dlg',[('d1',1100),('d2',840),('d3',560),('who',320)])
    if 'hud' in do:kit('hud',[('goal',460),('date',300),('hint',500),('tag',90),('pocket',150)])
    if 'ring' in do:
        a=load('ring');al=np.clip((255-a[...,1]-8)/150,0,1);B=boxes(al>.25,900,4);B.sort(key=lambda b:(round((b[1]+b[3])/2/250),b[0]));print(B);assert len(B)==9
        a[...]=(158,26,30)
        for i,b in enumerate(B):save(a,al,b,f'r{i//3+1}{i%3+1}',[300,240,170][i//3],80)
    if 'get' in do:kit('get',[('getp',760)])
    if 'note' in do:kit('note',[('board',760)])
    if 'menu' in do:kit('menu',[('menu',640)])
    if 'icons' in do:
        a,al=mag('icons');H,W=al.shape;S=Image.new('RGBA',(4*112,3*112))
        for i in range(12):
            x,y=i%4,i//4;c=np.s_[H*y//3:H*(y+1)//3,W*x//4:W*(x+1)//4];q=al[c];l,n=nd.label(q>.5);sz=np.bincount(l.ravel());sz[0]=0;k=sz>300;k=k[l];ys,xs=np.nonzero(k);im=save(a[c],q*nd.binary_dilation(k,iterations=2),(xs.min(),ys.min(),xs.max()+1,ys.max()+1),'',104,sq=1);S.paste(im,(x*112+4,y*112+4))
        S.save('art/icons.webp',quality=88,method=6);print('icons',os.path.getsize('art/icons.webp'))
    for f,n in(('people','ppl'),('items','itm')):
        if n not in do:continue
        a=load(f)
        if n=='ppl':d=a.max(-1)<26;l,_=nd.label(d);e=set(np.r_[l[0],l[-1],l[:,0],l[:,-1]])-{0};al=1-np.isin(l,list(e))*1.
        else:yy,xx=np.mgrid[0:756,0:1344];q=np.minimum(np.minimum(xx,1343-xx),np.minimum(yy,755-yy));al=np.clip(q/22,0,1)
        Image.fromarray(np.dstack([a,nd.uniform_filter(al,3)*255]).astype('uint8')).save(f'art/{n}.webp',quality=80,method=6);print(n,os.path.getsize(f'art/{n}.webp'))
    if 'post' in do:
        from mbox import key
        D='ref/signs/'
        for k in 'n_find n_teach n_open n_mine n_reg n_big h_top h_film h_loan h_job h_fraud h_blood'.split():
            a=np.asarray(Image.open(D+k+'.webp').convert('RGB')).astype(float);r,g,b=a[...,0],a[...,1],a[...,2];m=np.minimum(r,b)-g;al=1-np.clip((m-45)/85,0,1)*(b>.6*r);ex=np.maximum(m,0)*(nd.distance_transform_edt(al>.5)<4)*(b>.55*r);a[...,0]-=ex*.8;a[...,2]-=ex*.95;B=boxes(al>.5,3000);save(a,al,(min(q[0] for q in B)+3,min(q[1] for q in B)+3,max(q[2] for q in B)-3,max(q[3] for q in B)-3),'w_'+k,440,72)
