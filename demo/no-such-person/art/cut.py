import numpy as np,json
from PIL import Image,ImageDraw,ImageFilter
P='ref/people/'
def key(f):
    a=np.asarray(Image.open(P+f+('.webp' if f[:2]=='k_' else '.png')).convert('RGB')).astype(int);r,g,b=a[...,0],a[...,1],a[...,2]
    m=np.minimum(r,b)-g
    return a,~((m>58)&(r>90))
from scipy import ndimage as nd
def comps(mask,minA=1500):
    lab,n=nd.label(mask,np.ones((3,3)));sz=np.bincount(lab.ravel());out=[]
    for i,o in enumerate(nd.find_objects(lab),1):
        if sz[i]>minA:out.append((o[1].start,o[0].start,o[1].stop,o[0].stop,i))
    return out,lab
if __name__=='__main__':
    al={}
    for f in('p1-family','p2','p3','p4','p5','p6','p7','p8','p9','poses','walk-me','walk-torch','walk-child','sits','more-a','more-b','k_d04b','k_d10b','k_q14b','k_q26b'):
        a,m=key(f);c,l=comps(m);c=[q for q in c if q[3]-q[1]>120]
        c.sort(key=lambda q:(0 if f[:4]=='more' else (q[3]+40)//350 if f!='poses' else q[3]//600,q[0]))
        al[f]=[tuple(map(int,q[:4])) for q in c];print(f,len(c),sorted(set(q[3]-q[1] for q in c)))
    json.dump(al,open('art/box.json','w'))
