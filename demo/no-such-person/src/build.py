import subprocess,base64,re,os,sys
g=os.path.dirname(os.path.abspath(__file__));A=g+'/../art/';OUT=g+'/../no-such-person.html'
R=lambda f:open(g+'/'+f,encoding='utf8').read()
def MU():
    import glob
    return '{'+','.join('%s:"%s"'%(os.path.basename(f)[4:-4],b(os.path.basename(f),'audio/mp4')) for f in sorted(glob.glob(A+'bgm_*.m4a')))+'}'
def MJ():
    import json
    t=open(A+'models.json').read()
    if os.environ.get('TMPSIGN'):
        d=json.loads(t);need=set(re.findall(r"'([sbcnhp]_[a-z]+\d?)'",js_))|{c+str(i) for c in('c_red','c_old','c_white','c_hall','p_shen') for i in range(3)}
        for k in need:d['s'].setdefault(k,d['s']['s_gov'])
        t=json.dumps(d)
    d=json.loads(t);c=json.load(open(A+'cells.json'));d['g'].update(c['g']);d['z0']=d['z'];d['z']=[d['z'][0],c['h']];return json.dumps(d,separators=(',',':'))
js_=''.join(R(f+'.js') for f in'base tex sprite models kit parts walls facades cells world rooms people render sound story'.split());sys.path.insert(0,g);import pin;b=lambda f,m:'data:%s;base64,'%m+base64.b64encode(open(A+f,'rb').read()).decode();js=js_.replace('__PINYIN__',pin.table(js_)).replace('__MUSIC__',MU()).replace('__ROOMS__',open(g+'/roomdef.js').read()).replace('__CAST__',open(A+'people.json').read()).replace('__MODELS__',MJ()).replace('__HULLS__',open(A+'hull.json').read())
open(g+'/.all.js','w').write(js);r=subprocess.run(['node','--check',g+'/.all.js'],capture_output=True,text=True)
os.remove(g+'/.all.js')
if r.returncode:sys.exit(r.stderr[:1500])
head=R('head.html');ch=''.join(sorted({c for c in head+js if ord(c)>126}|{chr(i) for i in range(32,127)}))
from fontTools.ttLib import TTFont
F=g+'/../font/CEFFontsCJK-Regular.ttf';have=TTFont(F,lazy=True).getBestCmap();miss=''.join(c for c in ch if ord(c) not in have)
if miss:print('字体缺字',miss)
if not os.path.exists(A+'kid.woff2') or not os.path.exists(A+'chars2.txt') or open(A+'chars2.txt').read()!=ch:
    open(A+'chars2.txt','w').write(ch)
    subprocess.run([sys.executable,'-m','fontTools.subset',F,'--text-file='+A+'chars2.txt','--flavor=woff2','--output-file='+A+'kid.woff2','--layout-features=','--name-IDs=0,13,14','--no-hinting','--desubroutinize'],check=True)
b=lambda f,m:'data:%s;base64,'%m+base64.b64encode(open(A+f,'rb').read()).decode()
import glob
head=head.replace('{{{posters}}}','{'+','.join('%s:"%s"'%(os.path.basename(f)[2:-5],b(os.path.basename(f),'image/webp')) for f in sorted(glob.glob(A+'w_*.webp')))+'}')
head=re.sub(r'\{\{(\w+)\}\}',lambda m:b('kid.woff2','font/woff2') if m[1]=='font' else b(m[1]+'.webp','image/webp'),head)
t=head+js+'\n</script>\n';open(OUT,'w').write(t);print(len(t.encode()),len(ch),os.path.getsize(A+'kid.woff2'))
