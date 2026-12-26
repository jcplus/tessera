import sys,os,json;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from hull import *
from mbox import key
MB=json.load(open('art/mbox.json'));OUT=json.load(open('art/hull.json')) if os.path.exists('art/hull.json') else {}
# [米：宽 高 深]、选用的三块、参数
BK=[(.62,.0),(1,.0),(1,.42),(.9,.52),(.0,.62),(.0,.5),(.6,.46)]
C=dict(
van=dict(d=(1.8,2.0,4.3),tris=1500,n=92,up=1),
ebike=dict(d=(.82,1.15,1.65),T=None,tris=1500,n=88,up=1,bias=(1.5,1.,1.),lim=[(0,1,0,1,.16),(.0,.24,.2,.45,.5),(.24,.72,.24,.42,.36),(.2,.5,0,.24,.24),(.5,1,0,.36,.09),(.28,.62,.5,1,.17),(.6,1,.62,1,.11),(.6,.8,.4,.62,.2)]),
bench=dict(d=(1.8,1.05,.78),T=None,tris=900,n=84,parts=[(.075,.925,[(.0,.5),(.0,.63),(.72,.66),(1,.05),(.86,.0),(.62,.46)])]),
bin=dict(d=(.72,1.12,.72),tris=420,n=48),
freezer=dict(d=(1.4,1.1,.9),tris=420,n=56),
stove=dict(d=(1.35,1.3,.95),tris=800,n=60,ell=[(0,.47,0,.68,.08,.72),(.2,.47,.68,1,.1,.62)]),
wreath=dict(d=(1.25,1.75,.42),T=None,tris=520,n=60,bias=(.7,1.,1.7)),
barr=dict(d=(1.9,2.0,.42),T=None,bias=(1.,1.,1.5),tris=460,n=80),
cross=dict(d=(2.55,3.75,.62),T=None,tris=800,n=110),
queue=dict(d=(.95,1.35,.45),tris=260,n=48),
wagon=dict(d=(2.7,3.4,9.2),tris=1300,n=120,T='rot'),
boat=dict(d=(1.15,.85,3.2),tris=500,n=70,up=1),
chess=dict(d=(1.2,.92,1.1),tris=360,n=52,bl=(0,2,4)),
chessq=dict(src='chess',d=(.42,.46,.42),tris=90,n=22,bl=(1,3,5)),
rdtable=dict(d=(1.7,.92,1.5),tris=500,n=64),
phone=dict(d=(.95,1.05,.8),tris=360,n=48),
fridge=dict(d=(1.05,2.05,.95),tris=320,n=56,ell=[(0,.12,0,1)]),
)
if __name__=='__main__':
    OUT={k:v for k,v in OUT.items() if k in C or k[:2] in('f_','tr')}
    for k in(sys.argv[1:] or C):
        o=dict(C[k]);d=o.pop('d');K=o.pop('src',k);bl=o.pop('bl',(0,1,2));a,s=key(K);b=[MB[K][i] for i in bl];cut=lambda q:s[q[1]:q[3],q[0]:q[2]];T=o.pop('T',0);F,S=cut(b[0]),cut(b[1])
        if k=='wagon':t=cut(b[2] if b[2][1]>b[1][1] else b[1]);S=cut(b[1] if b[1][1]<b[2][1] else b[2]);T=np.rot90(t,1)
        elif T==0:T=cut(b[2])
        r=build(F,S,T,d,**o);OUT[k]=pack(*r,d=d,up=o.get('up',0));print(k,len(r[0]),len(r[1]),len(OUT[k]['v'])+len(OUT[k]['i']))
    json.dump(OUT,open('art/hull.json','w'))
