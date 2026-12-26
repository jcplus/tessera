import sys,json;sys.path.insert(0,'art')
import numpy as np
from PIL import Image,ImageDraw,ImageFont
from scipy import ndimage as nd
import glob,os
D='ref/models/'
def key(k):
    a=np.asarray(Image.open(D+k+'.png').convert('RGB')).astype(int);r,g,b=a[...,0],a[...,1],a[...,2];m=np.minimum(r,b)-g
    s=~((m>75)&(r>120));s[1080:,1830:]=0;return a,s
if __name__=='__main__':
    out={}
    for f in sorted(glob.glob(D+'*.png')):
        k=os.path.basename(f)[:-4];a,s=key(k);lab,n=nd.label(nd.binary_dilation(s,iterations=3));sz=np.bincount(lab.ravel());B=[]
        for i,o in enumerate(nd.find_objects(lab),1):
            if sz[i]>6000:B.append([o[1].start+3,o[0].start+3,o[1].stop-3,o[0].stop-3])
        B.sort();out[k]=B;print(k,B)
    json.dump(out,open('art/mbox.json','w'))
