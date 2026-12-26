# 单件设计图 → 贴图集 models.webp 与尺寸表 models.json。坐标均为原图像素
import sys,json,os;sys.path.insert(0,'art')
import numpy as np
from PIL import Image,ImageFilter
from scipy import ndimage as nd
from mbox import key
MB=json.load(open('art/mbox.json'))
# w 墙左右缘；t 顶；e 檐口（平顶为压顶下缘）；g 地面；c 裁掉的列；sy 米/像素；R 凹进[矩形,亮,深]；P 凸出[矩形,厚]；A 雨棚[矩形,挑出]；pl 勒脚上缘
B={
'd01':dict(w=(110,1235),t=258,e=495,g=884,m=7,sy=.0081,c=[(400,540),(830,940)],pl=858,R=[(590,585,765,850,0,.3),(222,578,385,752,1),(955,578,1118,752,1)],P=[(543,550,808,572,.45)]),
'd02':dict(w=(110,1225),t=253,e=497,g=888,m=8,sy=.0079,c=[(860,930),(384,404)],pl=860,R=[(585,580,728,850,0,.3),(252,588,375,740,1),(945,588,1065,740,1)],P=[(555,560,755,580,.2)]),
'd03':dict(w=(205,1265),t=150,e=210,g=1005,m=8,sy=.0078,c=[],pl=985,patch=[((560,600,860,692),(560,480))],R=[(640,697,820,985,0,.25),(312,680,525,868,1),(940,680,1150,868,1),(382,284,575,460,1),(888,284,1082,460,1)],P=[(180,572,1290,600,.14),(360,424,598,462,.3),(868,424,1102,462,.3)]),
'd05':dict(w=(110,1270),t=216,e=475,g=915,m=7,sy=.0077,c=[(460,612),(850,932)],pl=896,R=[(645,600,800,890,0,.35),(298,576,432,740,0),(945,576,1128,740,0)],P=[(142,528,260,610,.4)],A=[(612,548,845,585,.7)]),
'd06':dict(w=(100,1340),t=120,e=185,g=1090,m=9.5,sy=.0072,c=[],pl=1058,patch=[((815,712,1012,806),(815,806))],R=[(612,710,790,1050,0,.3),(228,720,425,903,1),(1018,720,1212,903,1),(230,270,422,458,0),(645,270,765,420,0),(1018,270,1212,458,1)],P=[(80,575,1360,598,.12)],A=[(518,635,888,680,.9)]),
'd11':dict(w=(210,1205),t=215,e=292,g=935,m=9,sy=.0090,c=[],pl=915,R=[(575,685,728,910,0,.3),(345,680,440,776,1),(925,662,1088,812,1),(380,366,488,492,1),(670,366,776,492,1),(964,366,1070,492,1)],P=[(280,408,366,476,.4),(568,408,654,476,.4),(862,408,948,476,.4),(200,590,1215,606,.12),(240,300,264,910,.12)],A=[(525,634,782,672,.9)]),
'shen':dict(w=(75,1290),t=265,e=498,g=865,m=14,sy=.0112,c=[],pl=812,R=[(612,575,756,808,1,.5),(200,575,312,682,1),(415,575,522,682,1),(845,575,952,682,1),(1058,575,1178,682,1)],P=[],steps=(562,820,800,878)),
'gov':dict(w=(148,1300),t=167,e=200,g=986,m=9,sy=.0093,c=[(165,245),(1215,1290)],pl=968,R=[(585,752,870,966,1,.35),(252,705,442,866,0),(1010,705,1202,866,0),(252,288,440,462,0),(632,288,820,462,0),(1010,288,1202,462,0)],P=[(498,650,952,742,.3)],A=[(450,595,998,648,1.1)]),
'school':dict(w=(105,1118),t=150,e=205,g=993,m=8,sy=.0117,c=[(290,520)],x1=1125,pl=965,R=[(737,800,862,965,0,.4),(730,275,892,382,2),(730,540,892,642,2),(985,280,1108,382,2),(985,540,1108,642,2),(985,790,1108,892,2),(528,280,635,382,0),(528,540,635,642,2),(528,790,635,895,0),(130,255,285,445,0,.9),(130,497,285,708,0,.9),(130,745,285,965,0,.9)],P=[(130,385,985,446,.35),(130,644,1118,710,.35),(646,665,942,752,.5)]),
'shop':dict(w=(160,1170),t=242,e=296,g=902,m=7,sy=.0072,c=[],pl=895,R=[(538,575,968,890,1,.35)],P=[(452,408,1060,535,.22),(530,768,664,893,.55),(325,825,425,900,.45),(435,825,528,900,.45),(390,772,478,826,.35)],A=[(388,334,1212,398,1.2)]),
'hosp':dict(w=(100,1305),t=320,e=372,g=858,m=15.5,sy=.0128,c=[],pl=846,R=[(578,668,812,846,1,.4),(182,672,382,780,1),(1038,672,1222,780,1),(182,424,292,542,0),(412,424,522,542,0),(640,424,750,542,0),(868,424,978,542,0),(1100,424,1212,542,0)],P=[(432,264,956,370,.35)],A=[(410,594,962,646,1.2)]),
'paper':dict(w=(110,1270),t=172,e=490,g=955,m=7.5,sy=.0090,c=[(170,250),(455,560),(850,940),(1140,1220)],pl=918,R=[(612,662,795,908,0,.3),(268,606,448,776,1),(955,606,1128,776,1)],P=[(572,550,832,638,.2)]),
'data':dict(w=(130,1230),t=236,e=296,g=928,m=11,sy=.0099,c=[],pl=912,R=[(575,690,812,908,1,.35),(218,362,368,500,1),(470,362,618,500,1),(742,362,890,500,1),(995,362,1135,500,1),(212,676,462,830,0),(915,676,1140,830,0)],P=[(528,572,846,648,.2),(500,656,870,674,.5),(376,452,458,508,.4),(898,452,972,508,.4),(1052,524,1138,582,.4),(126,670,200,722,.4)]),
'flat':dict(w=(140,1310),t=114,e=168,g=1022,m=10,sy=.0126,c=[(165,385),(1080,1262)],pl=1000,R=[(672,882,772,1012,0,.35),(398,205,560,318,0),(596,218,680,312,0),(784,218,850,312,1),(906,205,1066,312,0),(398,420,560,512,0),(596,420,680,515,0),(776,420,862,522,1),(906,420,1052,512,1),(398,630,560,712,0),(596,626,682,722,1),(776,630,862,722,0),(906,630,1056,712,1),(398,836,560,932,1),(890,836,1062,936,0)],P=[(590,798,842,858,.25),(782,322,848,368,.4),(902,528,960,574,.4),(902,732,960,775,.4),(710,752,768,792,.4),(384,300,566,316,.3),(384,508,566,524,.3),(384,712,566,726,.3)]),
'care':dict(w=(170,1385),t=194,e=442,g=942,m=10,sy=.0084,c=[],pl=912,R=[(665,602,855,880,1,.35),(465,606,590,706,0),(925,606,1046,706,0)],P=[(485,482,1026,580,.2),(240,546,382,642,.45)]),
'food':dict(w=(215,1230),t=300,e=335,g=930,m=8,sy=.0080,c=[],pl=912,fx=(128,1300),sd=(1385,1940),R=[(430,565,600,808,1),(612,565,908,902,1,.9),(920,565,1080,808,1)],P=[(365,190,1066,408,.22),(182,408,1252,452,.4)],A=[(358,464,1140,535,1.0)]),
'cold':dict(w=(130,1275),t=276,e=440,g=905,m=14.5,sy=.0108,c=[],patch=[((130,268,350,345),(560,276)),((1160,268,1280,306),(1000,276))],pl=893,R=[(512,630,820,890,0,.35),(268,665,390,886,0,.2),(955,684,1068,786,1)],P=[(432,482,908,600,.25),(1092,518,1222,602,.45)]),
'd09':dict(w=(110,1215),t=241,e=495,g=892,m=8,sy=.0079,c=[],pl=862,R=[(590,560,765,855,0,.3),(252,574,376,706,1),(955,574,1082,706,1)],P=[(550,548,800,562,.2)]),
'bank':dict(w=(110,1295),t=86,e=165,g=1055,m=9.5,sy=.0082,c=[],pl=1036,R=[(552,738,820,1030,1,.35),(970,730,1168,925,0),(238,290,420,466,0),(620,290,800,466,0),(970,290,1155,466,0)],P=[(100,472,910,688,.35),(222,768,362,930,.18),(538,700,834,732,.2)]),
'site':dict(w=(135,1250),t=376,e=458,g=802,m=9,sy=.0092,c=[],pl=788,fx=(108,1290),sd=(1335,2000),R=[(600,540,735,782,0,.14),(290,548,425,664,1,.1),(938,548,1070,664,1,.1)],P=[(615,476,718,524,.08),(268,530,440,548,.08),(918,530,1090,548,.08),(755,748,808,792,.35),(812,742,864,792,.35)]),
'booth':dict(w=(200,1040),t=139,e=235,g=1010,m=2.2,sy=.0031,dens=70,c=[],pl=1000,R=[(490,462,755,662,1,.1)],P=[(362,310,872,408,.05),(436,698,808,722,.18)],A=[(202,258,1022,310,.4)]),
'rail':dict(w=(125,1205),t=292,e=345,g=936,m=2.8,sy=.0042,dens=60,c=[(135,185),(560,625),(850,1060)],pl=860,R=[(645,476,820,640,1,.12)],P=[(195,672,548,775,.05),(612,642,846,672,.12)]),
'back':dict(w=(100,1265),t=200,e=462,g=936,m=8,sy=.0070,dens=30,c=[],pl=912,R=[(258,604,382,740,0),(622,604,755,742,1),(965,604,1088,740,0)],P=[]),
}
SW={'d01':(1360,1925),'d02':(1350,1945),'d03':(1388,1880),'d05':(1385,1955),'d06':(1445,1985),'d11':(1355,1875),'shen':(1385,1985),'gov':(1450,1945),'school':(1570,1965),'shop':(1365,1900),'hosp':(1425,1975),'paper':(1385,1965),'data':(1365,1935),'flat':(1415,1910),'care':(1530,2276),'food':(1440,1905),'cold':(1420,1960),'d09':(1335,1970),'bank':(1440,1965),'site':(1375,1960),'booth':(1230,1880),'rail':(1370,1945),'back':(1370,1950)}
# 道具：[视图名:第几块]，像素密度（原图→图集的缩放）
G=dict(gate='fst',tent='fst',wlan='f',rlan='f',pole='fst',tree='fs',van='fst',ebike='fst',bench='fsa',bin='fst',freezer='fst',stove='fst',wreath='fs',cage='fst',chess='fq_nst'.replace('_',''),rtable='fqxt',wallr='fst',wallg='fst',hoard='fs',rail2='fst',barr='fs',cross='f',wagon='fts',kgate='fs',chim='fs',boat='fst',grave='fst',wood='fst',queue='fst',coffin='fst',altar='fst',drape='f',brazier='fst',mat='fst',rdtable='fst',kstove='fst',fridge='fst',bed='fst',ward='fst',phone='fst')
SCALE=dict(gate=.24,tent=.27,wlan=.12,rlan=.12,pole=.30,tree=.34,van=.24,ebike=.15,bench=.14,bin=.10,freezer=.13,stove=.13,wreath=.14,cage=.16,chess=.13,rtable=.13,wallr=.22,wallg=.24,hoard=.30,rail2=.18,barr=.24,cross=.26,wagon=.32,kgate=.3,chim=.24,boat=.16,grave=.18,wood=.12,queue=.12,coffin=.26,altar=.26,drape=.42,brazier=.13,mat=.10,rdtable=.17,kstove=.30,fridge=.16,bed=.26,ward=.18,phone=.15)
GLOW=dict(wlan=('all',.75),rlan=('all',.7),barr=('hot',(270,235,340,335)),kstove=('hot',(140,560,440,800)),altar=('hot',(300,340,500,460)),brazier=('no',0))
cells=[]
def clean(a,s): # 去洋红边
    s=nd.binary_erosion(s,iterations=2,border_value=1);rgb=a.astype(float);ex=np.minimum(rgb[...,0],rgb[...,2])-rgb[...,1];ed=~nd.binary_erosion(s,iterations=6,border_value=1);bad=ed&(ex>24);v=rgb.min(-1)
    for q in range(3):rgb[...,q]=np.where(bad,v*.85,rgb[...,q])
    return rgb,s
def small(rgb,s,w,h):
    A=np.asarray(Image.fromarray((s*255).astype('uint8')).resize((w,h),Image.BOX)).astype(float)/255;o=np.zeros((h,w,4))
    for q in range(3):o[...,q]=np.asarray(Image.fromarray((rgb[...,q]*s).astype('float32')).resize((w,h),Image.BOX))/np.maximum(A,.04)
    im=np.asarray(Image.fromarray(np.clip(o[...,:3],0,255).astype('uint8')).filter(ImageFilter.UnsharpMask(.8,55,0)));o[...,:3]=im;o[...,3]=np.where(A>.5,130,0);return o
def hot(c,kind=1):
    r,g,b=c[...,0],c[...,1],c[...,2];l=r*.3+g*.59+b*.11;warm=np.clip((r-150)/90,0,1)*np.clip((r-b-50)/70,0,1)*np.clip((g-90)/80,0,1);cold=np.clip((l-165)/60,0,1);return np.maximum(warm,cold if kind else 0)
def add(name,o):cells.append((name,o))
OUT={'b':{},'g':{}}
def cutf(c):
    return lambda x:x-sum(max(0,min(x,b)-a) for a,b in c)
for k,b in B.items():
    a,s=key(k);bx=b.get('fx')
    if not bx:q=MB[k][0];bx=(q[0],b.get('x1',q[2]))
    if k=='back':bx=(67,1288)
    for (x0,y0,x1,y1),(sx,sy) in b.get('patch',[]):a[y0:y1,x0:x1]=a[sy:sy+y1-y0,sx:sx+x1-x0]*(.88 if k=='d03' else 1)
    lt=min([b['t']]+[p[1] for p in b['P']]);rgb,s=clean(a,s);keep=np.ones(rgb.shape[1],bool);keep[:bx[0]]=0;keep[bx[1]:]=0
    for p,q in b['c']:keep[p:q]=0
    F=cutf([(0,bx[0])]+b['c']);R,S=rgb[lt:b['g']][:,keep],s[lt:b['g']][:,keep];wx=(F(b['w'][0]),F(b['w'][1]));sx=b['m']/(wx[1]-wx[0]);d=b.get('dens',42)
    W,H=round(R.shape[1]*sx*d),round(R.shape[0]*b['sy']*d);o=small(R,S,W,H);fx,fy=W/R.shape[1],H/R.shape[0]
    rec=lambda q:[F(q[0]),q[1]-lt,F(q[2]),q[3]-lt]
    for q in b['R']:
        if q[4]:
            x0,y0,x1,y1=rec(q);X0,Y0,X1,Y1=int(x0*fx),int(y0*fy),int(x1*fx),int(y1*fy);c=o[Y0:Y1,X0:X1];c[...,3]=np.where(c[...,3]>0,130+125*hot(c),0)
    fa=o[...,3]>0;c0,c1=int(W*.08),int(W*.92);e1=int((b['e']-lt)*fy*.93);full=fa[:,c0:c1].mean(1)>.99;r1=max(e1,2)
    while r1>1 and not full[r1-1]:r1-=1
    r0=r1
    while r0>0 and full[r0-1]:r0-=1
    RC=[c0/fx,(r0+1)/fy,c1/fx,r1/fy];add('b.'+k+'.f',o);q=b.get('sd') or (MB[k][-1][0],MB[k][-1][2])
    sl=min(b['t'],MB[k][-1][1]) if k!='food' else 200;R,S=rgb[sl:b['g'],q[0]:q[1]],s[sl:b['g'],q[0]:q[1]]
    if k=='care':h=1903-q[0];R=np.concatenate([R[:,:h],R[:,:h][:,::-1]],1);S=np.concatenate([S[:,:h],S[:,:h][:,::-1]],1)
    sw=SW[k];dd={'shen':6,'bank':4.6,'booth':1.2,'rail':1.8,'back':4}.get(k,7);ssx=dd/(sw[1]-sw[0]) if k!='care' else dd/746;o=small(R,S,round(R.shape[1]*ssx*28),round(R.shape[0]*b['sy']*28));add('b.'+k+'.s',o)
    OUT['b'][k]=dict(w=wx,n=[F(bx[1]),b['g']-lt],t=b['t']-lt,e=b['e']-lt,pl=b['pl']-lt,m=b['m'],sy=b['sy'],R=[rec(q)+[q[4],q[5] if len(q)>5 else .16] for q in b['R']],P=[rec(q)+[q[4]] for q in b['P']],A=[rec(q)+[q[4]] for q in b.get('A',[])],s=[R.shape[1],R.shape[0],sw[0]-q[0],sw[1]-q[0]])
    # 侧墙的墙身：取侧面图里完全实心的一块，用来垫在轮廓不规则的侧面图后面
    al=o[...,3]>0;hh,ww=al.shape;c0=int((sw[0]-q[0])/R.shape[1]*ww)+1;c1=int((sw[1]-q[0])/R.shape[1]*ww)-1;g_=np.nonzero(al[int(hh*.35):int(hh*.88)].mean(0)>.985)[0];g_=g_[(g_>=c0)&(g_<=c1)];c0,c1=int(g_[0]),int(g_[-1]);w0=(c1-c0)//14;c0+=w0;c1-=w0;full=al[:,c0:c1].mean(1)>.985;r1=hh-max(2,hh//16)
    while not full[r1-1]:r1-=1
    r0=r1
    while r0>0 and full[r0-1]:r0-=1
    OUT['b'][k]['rc']=[round(v,1) for v in RC];OUT['b'][k]['sc']=[round(v,3) for v in(c0/ww,(r0+1)/hh,c1/ww,r1/hh)];print(k,OUT['b'][k]['sc'],end=' ')
    if 'steps' in b:OUT['b'][k]['st']=rec(b['steps'])
for k,v in G.items():
    a,s=key(k);rgb,s=clean(a,s);z=SCALE[k];bs=MB[k];OUT['g'][k]={}
    if k=='rtable':bs=[[83,389,590,776],[449,569,660,804],[0,0,9,9],[1376,317,1821,754]]
    if k=='cross':bs=[[106,90,773,1066]]
    if k=='van':
        q=(np.minimum(a[...,0],a[...,2])-a[...,1]>18)&s;v0=a.min(-1);[a.__setitem__((q,j),(v0[q]*f).astype(int)) for j,f in((0,.55),(1,.7),(2,.95))];rgb,s=clean(a,s)
    for i,n in enumerate(v):
        if n in'xn':continue
        x0,y0,x1,y1=bs[i];R,S=rgb[y0:y1,x0:x1],s[y0:y1,x0:x1].copy()
        if k not in('tree','ebike','cage','rail2'):
            l,m=nd.label(S,np.ones((3,3)));sz=np.bincount(l.ravel());sz[0]=0;S&=sz[l]>400
        o=small(R,S,max(4,round((x1-x0)*z)),max(4,round((y1-y0)*z)))
        if k in GLOW:
            t,e=GLOW[k]
            if t=='all':L=o[...,:3].mean(-1);o[...,3]=np.where(o[...,3]>0,130+125*e*np.clip((L-60)/120,.15,1),0)
            if t=='hot' and n=='f':X0,Y0,X1,Y1=[int(p*z) for p in(e[0]-x0,e[1]-y0,e[2]-x0,e[3]-y0)];c=o[max(Y0,0):Y1,X0:X1];c[...,3]=np.where(c[...,3]>0,130+125*hot(c,0),0)
        add(f'g.{k}.{n}',o);A=o[...,3]>0;h,w=A.shape;row=[A[min(h-1,int((j+.5)*h/18))] for j in range(18)];col=[A[:,min(w-1,int((j+.5)*w/16))] for j in range(16)]
        OUT['g'][k][n]=dict(s=[x1-x0,y1-y0],r=[[round(float(np.nonzero(q)[0][0]/w),3),round(float((np.nonzero(q)[0][-1]+1)/w),3)] if q.any() else [.5,.5] for q in row],t=[round(float(np.nonzero(q)[0][0]/h),3) if q.any() else 1 for q in col])
a,s=key('d07');rgb,s=clean(a,s);yy,xx=np.mgrid[0:s.shape[0],0:s.shape[1]];OUT['g']['ruin']={}
M=(xx<215)|((xx<640)&(yy>np.clip(490+(xx-450)*.62,490,600)))|((xx>858)&(xx<1180)&(yy>600))|(xx>=1180)
for n,(x0,y0,x1,y1),S in(('f',(77,285,1351,860),s&M),('w',(645,455,858,800),s),('s',(1393,274,1967,860),s)):
    R,S=rgb[y0:y1,x0:x1],S[y0:y1,x0:x1];o=small(R,S,round((x1-x0)*.27),round((y1-y0)*.27))
    if n=='f':c=o[int(130*.27*1.8):int(440*.27),int(160*.27):int(310*.27)];c[...,3]=np.where(c[...,3]>0,130+125*hot(c,0),0)
    add('g.ruin.'+n,o);A=o[...,3]>0;w=A.shape[1];OUT['g']['ruin'][n]=dict(s=[x1-x0,y1-y0],r=[],t=[round(float(np.nonzero(A[:,int((j+.5)*w/16)])[0][:1].sum()/A.shape[0]),3) for j in range(16)])
# 各家的门扇（l_）和门里的景象（i_）：每张单独的图
import glob
for f in sorted(glob.glob('ref/doors/*.webp')):
    k=os.path.basename(f)[:-5];a=np.asarray(Image.open(f).convert('RGB')).astype(int);OUT['g'][k]={}
    if k[0]=='l':
        r,g,b=a[...,0],a[...,1],a[...,2];s=~((np.minimum(r,b)-g>75)&(r>120)&(b>.62*r));l,n=nd.label(s);sz=np.bincount(l.ravel());sz[0]=0;s=nd.binary_fill_holes(l==sz.argmax())
        ry=np.nonzero(s.mean(1)>.5*s.mean(1).max())[0];rx=np.nonzero(s.mean(0)>.5*s.mean(0).max())[0];x0,x1,y0,y1=rx[0]+3,rx[-1]-2,ry[0]+3,ry[-1]-2
        rgb,_=clean(a,s);R=rgb[y0:y1,x0:x1];S=np.ones(R.shape[:2],bool);o=small(R,S,62 if k in('l_d03','l_d06') else 40,116);print(k,round((y1-y0)/(x1-x0),2),end=' ')
        o[...,3]=130+125*hot(o,0) if 'shen' in k else 130
    else:
        R=a[8:-8,8:-8].astype(float);o=small(R,np.ones(R.shape[:2],bool),87,116);L=o[...,:3].mean(-1);E={'d05':.12,'d03':.4,'d09':.35}.get(k[2:],.55);o[...,3]=130+125*E*np.clip((L-15)/110,.1,1)
    add('g.'+k+'.f',o);OUT['g'][k]['f']=dict(s=[R.shape[1],R.shape[0]],r=[],t=[])
# 牌匾、横幅、对联、画、告示：每件单独的图，按宽度缩放
SG='ref/signs/';OUT['s']={}
import glob
for f in sorted(glob.glob(SG+'*.webp')):
    k=os.path.basename(f)[:-5];a=np.asarray(Image.open(f).convert('RGB')).astype(int);r,g,b=a[...,0],a[...,1],a[...,2];mm=np.minimum(r,b)-g;s=~((mm>75)&(r>120)&(b>.62*r));l,n=nd.label(nd.binary_dilation(s,iterations=3));sz=np.bincount(l.ravel());sz[0]=0;bs=[]
    for i,o in enumerate(nd.find_objects(l),1):
        if sz[i]>s.size*.012:bs.append([o[1].start+3,o[0].start+3,o[1].stop-3,o[0].stop-3])
    rgb,s=clean(a,s);many=k[0]=='c' or k=='p_shen'
    if not many:bs=[[min(q[0] for q in bs),min(q[1] for q in bs),max(q[2] for q in bs),max(q[3] for q in bs)]]
    bs.sort(key=lambda q:q[0]+q[2]);wd={'s':330,'b':460,'c':0,'n':168,'h':168,'p':168}[k[0]]
    for i,(x0,y0,x1,y1) in enumerate(bs):
        z=(250/max(x1-x0,y1-y0)) if many else wd/(x1-x0);o=small(rgb[y0:y1,x0:x1],s[y0:y1,x0:x1],round((x1-x0)*z),round((y1-y0)*z));q=k[2:]+(str(i) if many else '');add('s.'+k[0]+'_'+q+'.u',o);OUT['s'][k[0]+'_'+q]={'a':round((x1-x0)/(y1-y0),3)}
    print(k,len(bs),end=' ')
AW,P=2048,5;cells.sort(key=lambda c:-c[1].shape[0]);x=y=P;hh=0;pos={}
for n,o in cells:
    h,w=o.shape[:2]
    if x+w+P>AW:x=P;y+=hh+P*2;hh=0
    pos[n]=(x,y,w,h);x+=w+P*2;hh=max(hh,h)
AH=-(-(y+hh+P)//64)*64;S=np.zeros((AH,AW,4))
for n,o in cells:x,y,w,h=pos[n];S[y:y+h,x:x+w]=o
i=nd.distance_transform_edt(S[...,3]==0,return_distances=False,return_indices=True);S[...,:3]=S[...,:3][i[0],i[1]]
for n,o in cells: # 实心边缘向外延伸，避免缩小时露缝
    x,y,w,h=pos[n];B0=S[y-P:y+h+P,x-P:x+w+P,3];B0[:]=np.pad(S[y:y+h,x:x+w,3],P,mode='edge')
Image.fromarray(np.clip(S,0,255).astype('uint8')).save('art/models.webp',quality=84,method=5,exact=True,alpha_quality=100)
for n,(x,y,w,h) in pos.items():
    a,k,v=n.split('.');q=[x,y,x+w,y+h]
    if a=='b':OUT['b'][k][v+'u']=q
    elif a=='s':OUT['s'][k]['u']=q
    else:OUT['g'][k][v]['u']=q
OUT['z']=[AW,AH];json.dump(OUT,open('art/models.json','w'),separators=(',',':'));v=Image.new('RGB',(AW,AH),(70,80,100));q=Image.fromarray(np.dstack([np.clip(S[...,:3],0,255),np.minimum(S[...,3]*2,255)]).astype('uint8'));v.paste(q,(0,0),q);v.save('/tmp/nsp-models-view.png')
print(len(cells),AW,AH,os.path.getsize('art/models.webp'),os.path.getsize('art/models.json'))
