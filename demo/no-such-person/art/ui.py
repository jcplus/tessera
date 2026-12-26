import sys;sys.path.insert(0,'art')
import numpy as np,os
from PIL import Image
from scipy import ndimage as nd
P='ref/ui/'
C={}
def cut(f,box,w,name,lo=40,hi=72,q=82):
    if f not in C:C[f]=np.asarray(Image.open(P+f+'.png').convert('RGB')).astype(float)
    x0,y0,x1,y1=box;a=C[f][y0:y1,x0:x1].copy();r,g,b=a[...,0],a[...,1],a[...,2];m=np.minimum(r,b)-g
    al=1-np.clip((m-lo)/(hi-lo),0,1)*(b-g>.33*(r-g));l,n=nd.label(al>.5);sz=np.bincount(l.ravel());sz[0]=0;keep=nd.binary_dilation(l==sz.argmax(),iterations=2);al*=keep
    al=np.minimum(al,nd.uniform_filter(al,3))
    ra=(b-g)/np.maximum(r-g,1);ed=nd.distance_transform_edt(al>.02)<7;pk=((m>0)&(ra>.2)&~((r-g>90)&(ra<.4)))|(ed&(r-g>28)&(ra>.06))|((nd.distance_transform_edt(al>.02)<20)&(g<110)&(r-g>25)&(ra>.02));v=g+np.maximum(m,0)*.4;a[...,0]=np.where(pk,v*1.03,r);a[...,1]=np.where(pk,v,g);a[...,2]=np.where(pk,v*.93,b)
    ys,xs=np.nonzero(al>.4);s=np.s_[ys.min():ys.max()+1,xs.min():xs.max()+1]
    im=Image.fromarray(np.dstack([a,al*255]).clip(0,255).astype('uint8')[s]);h=round(im.height*w/im.width);im=im.resize((w,h),Image.LANCZOS);im.save(f'art/{name}.webp',quality=q,method=6);print(name,im.size,(x0+xs.min(),y0+ys.min(),x0+xs.max(),y0+ys.max()),os.path.getsize(f'art/{name}.webp'));return im
D='kit-dialog';k=dict(lo=26,hi=42)
I=[cut(D,(100,40,1960,515),1240,'dlg',**k),cut(D,(255,520,870,800),400,'who',**k),cut(D,(1020,510,1800,840),460,'hint',**k),cut(D,(150,815,985,1080),560,'on',**k),cut(D,(1080,840,1930,1110),560,'off',**k)]
H='kit-hud'
I+=[cut(H,(80,30,580,410),440,'goal'),cut(H,(645,55,1215,455),380,'date'),cut(H,(1250,130,1985,335),420,'strip'),cut(H,(130,430,525,810),300,'stick'),cut(H,(730,525,930,720),130,'knob'),cut(H,(1145,505,1390,745),190,'eye'),cut(H,(1550,505,1790,745),170,'bk')]
for i,x in enumerate((130,440,750,1055,1365,1672)):I.append(cut(H,(x,830,x+248,1088),110,'p%d'%i))
T='kit-title'
I+=[cut(T,(50,30,1000,1100),760,'paper'),cut(T,(1040,230,1600,400),440,'btn'),cut(T,(1040,455,1735,645),440,'btnon'),cut(T,(1040,705,1990,925),700,'keys')]
I.append(cut('kit-book',(80,30,1945,1130),1500,'book',q=80))
Image.open(P+'kit-map.png').convert('RGB').crop((0,0,1773,1235)).resize((1190,829),Image.LANCZOS).point([min(255,round(i*1.13)) for i in range(256)]*3).save('art/map.webp',quality=78,method=6)
Image.open(P+'kit-card.png').convert('RGB').resize((1600,900),Image.LANCZOS).save('art/card.webp',quality=80,method=6)
S=Image.new('RGB',(1900,1900),(60,80,110));x=y=h=0
for im in I:
    im=im.resize((im.width*2//3,im.height*2//3))
    if x+im.width>1900:x=0;y+=h+8;h=0
    S.paste(im,(x,y),im);x+=im.width+8;h=max(h,im.height)
S.crop((0,0,1900,min(1900,y+h))).save('/tmp/nsp-ui-view.png')
