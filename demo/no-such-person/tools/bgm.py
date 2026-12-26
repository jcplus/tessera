# 用法 bgm.py 输入目录：按曲名认出六首，去掉首尾静音，留两分钟，统一响度，压成 m4a
import sys,glob,os,subprocess,unicodedata
D=sys.argv[1];A=os.path.dirname(os.path.abspath(__file__))+'/../art/';N={'没这个人':'title','挨家磕头':'dusk','路灯底下':'night','数人':'hall','别应':'fear','家里五人':'dawn'};done={}
for f in sorted(glob.glob(D+'/*'),key=os.path.getmtime,reverse=True):
    b=unicodedata.normalize('NFC',os.path.basename(f));k=next((v for n,v in N.items() if n in b),None)
    if not k or k in done or not f.lower().endswith(('.m4a','.mp3','.wav')):continue
    done[k]=b;sil='silenceremove=start_periods=1:start_threshold=-55dB:start_silence=0.2'
    subprocess.run(['nice','-n','15','ffmpeg','-v','error','-y','-threads','2','-i',f,'-vn','-map_metadata','-1','-af',f'{sil},areverse,{sil},areverse,atrim=0:125,afade=t=in:d=0.05,loudnorm=I=-20:TP=-3:LRA=11','-ar','44100','-ac','2','-c:a','aac','-b:a','64k','-movflags','+faststart',f'{A}bgm_{k}.m4a'],check=True)
    print(k,b,os.path.getsize(f'{A}bgm_{k}.m4a'))
print('缺',[v for v in N.values() if v not in done])
