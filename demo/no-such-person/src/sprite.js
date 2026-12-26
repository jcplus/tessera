
// ───────────────────────── 人物：像素取自设计图，法线由轮廓、暗线与明暗推出
const CW=84,CH=90,PXM=.0208,COLS=48;
let sprA,sprN,AW,AH,NC;
function buildAtlas(){
	const im=IMG.people,c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d',{willReadFrequently:true});g.drawImage(im,0,0);const D=g.getImageData(0,0,im.width,im.height).data;
	NC=im.width/CW*(im.height/CH)|0;AW=im.width;AH=im.height;const A=new Uint8Array(AW*AH*4),N=new Uint8Array(AW*AH*4),n=CW*CH,a=new Uint8Array(n),L=new Float32Array(n),d1=new Float32Array(n),d2=new Float32Array(n),h=new Float32Array(n),t=new Float32Array(n);
	const dist=(d,src)=>{for(let i=0;i<n;i++)d[i]=src(i)?0:99;for(let y=1;y<CH;y++)for(let x=1;x<CW-1;x++){const i=y*CW+x;d[i]=Math.min(d[i],d[i-1]+1,d[i-CW]+1,d[i-CW-1]+1.41,d[i-CW+1]+1.41)}for(let y=CH-2;y>=0;y--)for(let x=CW-2;x>0;x--){const i=y*CW+x;d[i]=Math.min(d[i],d[i+1]+1,d[i+CW]+1,d[i+CW+1]+1.41,d[i+CW-1]+1.41)}};
	const dome=(d,r)=>{const q=1-Math.min(d/r,1);return r*Math.sqrt(1-q*q)};
	for(let k=0;k<NC;k++){const X=k%COLS*CW,Y=(k/COLS|0)*CH;let any=0,top=CH;
		for(let y=0;y<CH;y++)for(let x=0;x<CW;x++){const i=y*CW+x,j=((Y+y)*AW+X+x)*4;a[i]=D[j+3]>127?1:0;if(a[i]){any=1;if(y<top)top=y}L[i]=a[i]?D[j]*.3+D[j+1]*.59+D[j+2]*.11:0}
		if(!any)continue;
		dist(d1,i=>!a[i]);dist(d2,i=>!a[i]||L[i]<34);
		for(let i=0;i<n;i++)h[i]=a[i]?dome(d1[i],14)*.95+dome(d2[i],5)*.5+L[i]*.011:0;
		for(let r=0;r<2;r++){t.set(h);for(let y=1;y<CH-1;y++)for(let x=1;x<CW-1;x++){const i=y*CW+x;if(!a[i])continue;let s=0,w=0;for(let q=-1;q<2;q++)for(let p=-1;p<2;p++){const j=i+q*CW+p;if(a[j]){const v=(2-Math.abs(p))*(2-Math.abs(q));s+=t[j]*v;w+=v}}h[i]=s/w}}
		for(let y=0;y<CH;y++)for(let x=0;x<CW;x++){const i=y*CW+x;let s=i,o=a[i];
			if(!o)for(const q of[1,-1,CW,-CW,CW+1,CW-1,-CW+1,-CW-1])if(a[i+q]){s=i+q;break}
			if(!o&&!a[s])continue;const j=((Y+(s/CW|0))*AW+X+s%CW)*4,xl=a[s-1]?h[s-1]:0,xr=a[s+1]?h[s+1]:0,yu=a[s-CW]?h[s-CW]:0,yd=a[s+CW]?h[s+CW]:0;let nx=(xl-xr)*.55,ny=(yd-yu)*.55;const l=Math.hypot(nx,ny,1);nx/=l;ny/=l;
			{const e=((Y+y)*AW+X+x)*4;for(let q=0;q<3;q++)A[e+q]=D[j+q];A[e+3]=o*255;N[e]=(nx*.5+.5)*255;N[e+1]=(ny*.5+.5)*255;N[e+2]=(.5/l+.5)*255;N[e+3]=Math.min(255,h[s]*13)}}}
	const T=d=>{const t=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D,t);gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,AW,AH,0,gl.RGBA,gl.UNSIGNED_BYTE,d);for(const[k,v]of[[gl.TEXTURE_MIN_FILTER,gl.LINEAR],[gl.TEXTURE_MAG_FILTER,gl.LINEAR],[gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE],[gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE]])gl.texParameteri(gl.TEXTURE_2D,k,v);return t};
	sprA=T(A);sprN=T(N);window.__atlas=[A,N,AW,AH];
}
const CAST=__CAST__;
// 朝向 dir：0 正 1 背 2 侧 5 斜前 6 斜后（图都朝左，flip 朝右）；mv 1 走 2 跑；act 单个姿势；hab 习惯动作放到第几帧
const DI=[0,4,2,0,0,1,3];
const cellOf=n=>{const o=CAST[n===me?meId():n.look||n.id],i=DI[n.dir];if(n.act){const c=n.dir===1||n.dir===6?o.b&&o.b[n.act]:undefined,q=c>=0?c:o.a&&o.a[n.act];if(q>=0)return q}if(n.mv&&o.w){const w=n.mv>1&&o.r||o.w;return w[i][n.f%6]}if(n.hab>=0&&o.h)return o.h[n.hab%6];return o.d[i]};
const cellUV=n=>{const c=cellOf(n),X=c%COLS*CW,Y=(c/COLS|0)*CH;return[X/AW,Y/AH,(X+CW)/AW,(Y+CH)/AH]};
