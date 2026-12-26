# 游戏文本里每个汉字的读音，按音节归组：声母-韵母声调:字字字
import re
from pypinyin import pinyin,Style
def table(js):
    t=''.join(re.findall(r'[\u4e00-\u9fff，。？！…、]+',js));C={}
    for seg in re.findall(r'[\u4e00-\u9fff]+',t):
        a=pinyin(seg,style=Style.INITIALS,strict=True);b=pinyin(seg,style=Style.FINALS_TONE3,strict=True,neutral_tone_with_five=True)
        for c,i,f in zip(seg,a,b):C.setdefault(c,{}).setdefault((i[0],f[0]),0);C[c][(i[0],f[0])]+=1
    G={}
    for c,d in C.items():
        i,f=max(d,key=d.get);f=f.replace('ü','v').replace('ê','E')
        m=re.match(r'([a-zE]+)(\d)$',f)
        if not m:print('读音?',c,i,f);continue
        q,n=m[1],m[2]
        if q=='i' and i in('z','c','s'):q='ii'
        if q=='i' and i in('zh','ch','sh','r'):q='iii'
        if q=='E':q='ei'
        if q=='io':q='iou'
        G.setdefault(f'{i}-{q}{n}','');G[f'{i}-{q}{n}']+=c
    return "'"+' '.join(k+':'+v for k,v in sorted(G.items()))+"'"
