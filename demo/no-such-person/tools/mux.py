import sys;import os as o_;o_.chdir(sys.argv[1])  # 录制输出所在目录，内含 rec/
import json,os,bisect,subprocess,shutil
j=json.load(open('rec/t.json'));F=j['F'];V=j['T0']+1.0;shutil.rmtree('rec/s',ignore_errors=True);os.mkdir('rec/s')
for i in range(3600):
    k=max(0,bisect.bisect_right(F,V+i/60+.004)-1);os.symlink(f'../f/{k:05d}.jpg',f'rec/s/{i:05d}.jpg')
subprocess.run(['nice','-n','15','ffmpeg','-v','error','-y','-threads','2','-framerate','60','-i','rec/s/%05d.jpg','-ss',f'{V-j["at0"]:.3f}','-i','rec/a.webm','-t','60','-vf','crop=1920:1080:0:0,fade=t=out:st=59.6:d=0.4,scale=out_color_matrix=bt709:out_range=tv,format=yuv420p','-af','volume=5dB,alimiter=limit=0.84:level=0,apad,afade=t=out:st=59.4:d=0.6','-c:v','h264_videotoolbox','-b:v','18M','-maxrate','28M','-bufsize','36M','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709','-c:a','aac','-b:a','192k','-ar','48000','-movflags','+faststart','rec/out.mp4'],check=True)
