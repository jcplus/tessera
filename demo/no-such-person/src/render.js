
// ───────────────────────── 着色器
const T2=(w,h,int,fmt,ty,data,flt,wrap=gl.CLAMP_TO_EDGE)=>{const t=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D,t);gl.texImage2D(gl.TEXTURE_2D,0,int,w,h,0,fmt,ty,data);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,flt);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,flt);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,wrap);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,wrap);return t};
const mapTex=T2(MW,MHt,gl.RGBA8,gl.RGBA,gl.UNSIGNED_BYTE,mapPx,gl.LINEAR);
const nz=new Uint8Array(256*256*4);for(let y=0;y<256;y++)for(let x=0;x<256;x++){const u=x/256,v=y/256,i=(y*256+x)*4;nz[i]=fbm(u,v,6,300,6)*255;nz[i+1]=fbm(u,v,14,320,5)*255;nz[i+2]=H(x,y,1)*255;nz[i+3]=255}
const nzTex=T2(256,256,gl.RGBA8,gl.RGBA,gl.UNSIGNED_BYTE,nz,gl.LINEAR,gl.REPEAT);gl.generateMipmap(gl.TEXTURE_2D);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);
const prog=(v,f)=>{const p=gl.createProgram();for(const[t,s]of[[gl.VERTEX_SHADER,v],[gl.FRAGMENT_SHADER,f]]){const o=gl.createShader(t);gl.shaderSource(o,'#version 300 es\nprecision highp float;precision highp int;precision highp sampler2DArray;precision highp sampler2DShadow;\n'+s);gl.compileShader(o);if(!gl.getShaderParameter(o,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(o));gl.attachShader(p,o)}
	gl.linkProgram(p);if(!gl.getProgramParameter(p,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(p));const u={p};for(let i=0,n=gl.getProgramParameter(p,gl.ACTIVE_UNIFORMS);i<n;i++){const a=gl.getActiveUniform(p,i);u[a.name.replace('[0]','')]=gl.getUniformLocation(p,a.name)}return u};
const NL=24,SHW=9,NPS=16;
const LIT=`
uniform vec4 uL[${NL}];uniform vec3 uC[${NL}];uniform sampler2D uMap,uNz;uniform sampler2DArray uPS;uniform float uLi[${NL}];uniform sampler2DShadow uS0,uS1,uSR;uniform mat4 uM0,uM1,uMR[2];uniform vec3 uSun,uSunC,uAmb,uSky,uFog,uLampP,uLampD,uLampC,uMe;uniform float uT,uFogD,uCone;
vec4 mapAt(vec2 p){return texture(uMap,(p-vec2(${MX}.,${MZ}.))/vec2(${MWm}.,${MHm}.));}
float shad(sampler2DShadow s,mat4 m,vec3 p,float b,float r){vec4 q=m*vec4(p,1);vec3 c=q.xyz/q.w*.5+.5;if(q.w<=0.||any(lessThan(c.xy,vec2(0)))||any(greaterThan(c.xy,vec2(1)))||c.z>1.)return 1.;float t=0.;for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)t+=texture(s,vec3(c.xy+vec2(i,j)*r,c.z-b));return t/9.;}
// 灯被矮墙、车、楼挡住没有：每盏灯一层，横轴是方位，纵轴是距离，存的是影子到多高
// 屋里的灯按真实形体投影：图左右两半各归一盏灯
float roomSh(int j,vec3 p){vec4 q=uMR[j]*vec4(p,1);if(q.w<=.05)return 1.;vec3 c=q.xyz/q.w*.5+.5;if(any(lessThan(c.xy,vec2(.004)))||any(greaterThan(c.xy,vec2(.996))))return 1.;c.x=(c.x+float(j))*.5;float t=0.;for(int a=-1;a<=1;a++)for(int b=-1;b<=1;b++)t+=texture(uSR,vec3(c.xy+vec2(a,b)*vec2(.0003,.0006),c.z-.00025));return t/9.;}
float occ(int i,vec3 P,vec3 N){float k=uLi[i];if(k<-1.5){vec3 l=uL[i].xyz-P;return roomSh(int(-k-1.5),P+N*.022+normalize(l)*.035);}if(k<0.)return 1.;P+=N*.05;vec2 d=P.xz-uL[i].xz;float a=d.y/(abs(d.x)+abs(d.y)+1e-4);a=d.x<0.?2.-a:a<0.?4.+a:a;float s=texture(uPS,vec3(a*.25,length(d)/uL[i].w,k)).r*5.;return 1.-smoothstep(.0,.13,s-P.y);}
// 人影：从受光点往灯看，视线穿过谁的轮廓就落谁的影子。墙、桌面、别人身上都一样算
uniform sampler2D uCh;uniform vec4 uPa[${NPS}],uPu[${NPS}];float ps[${NL}];
void folk(vec3 P,vec2 me){for(int i=0;i<${NL};i++)ps[i]=1.;for(int k=0;k<${NPS};k++){int i=int(uPa[k].w);if(i<0)break;vec3 L=uL[i].xyz;vec2 c=uPa[k].xy,n=L.xz-c;float D=length(n);if(D<.03||distance(c,me)<.05)continue;n/=D;float q=dot(P.xz-c,n);if(q>-.03)continue;vec3 H=mix(P,L,-q/(D-q));vec2 w=vec2(dot(H.xz-c,vec2(n.y,-n.x))/${(CW*PXM).toFixed(4)}+.5,1.-(H.y-uPa[k].z)/${(CH*PXM).toFixed(4)});if(any(lessThan(w,vec2(-.1)))||any(greaterThan(w,vec2(1.1))))continue;
	float r=.008+.022*min(distance(P,H),4.),s=0.;for(int a=-1;a<=1;a++)for(int b=-1;b<=1;b++){vec2 v=w+vec2(a,b)*r*vec2(1.,.8);if(v.x>0.&&v.x<1.&&v.y>0.&&v.y<1.)s+=step(.5,textureLod(uCh,mix(uPu[k].xy,uPu[k].zw,v),0.).a);}ps[i]*=1.-s/9.*.94;}}
vec3 spot(vec3 P,vec3 N,float wrap,vec3 S){vec3 l=uLampP-P;float d=length(l);l/=d;float k=smoothstep(uCone,mix(uCone,1.,.55),dot(-l,uLampD))/(1.+d*d*.055)*smoothstep(15.,8.,d);if(k<=.002)return vec3(0);return uLampC*k*clamp((dot(N,l)+wrap)/(1.+wrap),0.,1.)*shad(uS1,uM1,S,.002,.0011);}
vec3 fogIt(vec3 c,vec3 P,float ind){float d=length((P.xz-uMe.xz)*vec2(.8,1.));float f=1.-exp(-pow(max(d-5.,0.)*uFogD,1.6));f=max(f,(1.-exp(-uFogD*2.2*max(0.,1.4-P.y)))*.35*smoothstep(3.,14.,d));return mix(c,uFog*(.75+.5*texture(uNz,P.xz/40.+vec2(uT*.004,0)).r),clamp(f,0.,1.)*ind);}
`;
const MZs=MD.z,ATLF=`uniform sampler2D uMod;const vec2 AZ=vec2(${MZs[0]}.,${MZs[1]}.);vec4 atl(vec2 g,vec2 dx,vec2 dy){vec2 f=max(abs(dx)+abs(dy),vec2(1e-4)),i=floor(g+.5),w=i+clamp((g-i)/f,-.5,.5);return textureGrad(uMod,w/AZ,dx/AZ,dy/AZ);}`;
const modTex=(()=>{const t=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D,t);gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL,false);gl.pixelStorei(gl.UNPACK_COLORSPACE_CONVERSION_WEBGL,gl.NONE);gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,MD.z[0],MD.z[1],0,gl.RGBA,gl.UNSIGNED_BYTE,null);gl.texSubImage2D(gl.TEXTURE_2D,0,0,0,gl.RGBA,gl.UNSIGNED_BYTE,IMG.models);{const im=IMG.cells,c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d',{willReadFrequently:true});g.drawImage(im,0,0);const D=g.getImageData(0,0,im.width,im.height),d=D.data;for(let i=3;i<d.length;i+=4)d[i]=130;for(const k in MD.g){const q=MD.g[k].f;if(q&&q.e)for(let y=q.u[1]-3;y<q.u[3]+3;y++)for(let x=q.u[0]-3;x<q.u[2]+3;x++)d[((y-MD.z0[1])*im.width+x)*4+3]=255}gl.texSubImage2D(gl.TEXTURE_2D,0,0,MD.z0[1],im.width,im.height,gl.RGBA,gl.UNSIGNED_BYTE,new Uint8Array(d.buffer))}gl.generateMipmap(gl.TEXTURE_2D);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAX_LEVEL,2);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);return t})();
// 某一点有没有积雪：与地面着色用同一张噪声和同一条式子
const nzAt=(u,v,c)=>{u=u*256-.5;v=v*256-.5;const i=Math.floor(u),j=Math.floor(v),a=u-i,b=v-j,q=(x,y)=>nz[((y&255)*256+(x&255))*4+c]/255;return mix(mix(q(i,j),q(i+1,j),a),mix(q(i,j+1),q(i+1,j+1),a),b)};
const snowAt=(x,z)=>{if(x>56)return 0;const gx=(Math.floor(x*24)+.5)/24,gz=(Math.floor(z*24)+.5)/24,i=clamp((x-MX)*MR|0,0,MW-1),j=clamp((z-MZ)*MR|0,0,MHt-1);return clamp((mapPx[(j*MW+i)*4+1]/255+(nzAt(gx/7,gz/7,0)-.5)*1.5+(nzAt(gx/1.9,gz/1.9,1)-.5)*.8-.52)/.07,0,1)};
// 脚下是什么：雪、泥、田、砖石、柏油、屋里的地砖
const underfoot=(x,z)=>{if(x>56)return'tile';let s=0;for(const[a,b]of[[0,0],[.06,0],[-.06,0],[0,.08],[0,-.08]])s+=snowAt(x+a,z+b);if(s>2.4)return'snow';const g=ground(x,z);return g==='dirt'||g==='field'||g==='asphalt'?g:'stone'};
// 踩一步：x z 落脚点，fx fz 前进方向，s 左右脚；o 记鞋底沾的雪和水
function stamp(o,x,z,fx,fz,s,bare){const k=underfoot(x,z);let l;if(k==='snow'){o.pw=7;o.wt=16;const g=ground(x,z);l=bare?'fbare':g==='dirt'?'fsoil':g==='field'?'fstub':'fsnow'}else if(k==='dirt'){l='fmud';o.pw=0}else if(k==='field'){l='fcrop';o.pw=0}else{if(o.pw>0){l='fpow';o.pw--}else if(o.wt>0){l='fwet';o.wt--}}if(l)prints.push({x:x-fz*s*.085,z:z+fx*s*.085,fx,fz,s,l,t:S.t,life:k==='snow'?240:l==='fmud'||l==='fcrop'?160:l==='fpow'?45:22,thin:(l==='fpow'&&o.pw<3)||(l==='fwet'&&o.wt<8)});if(prints.length>260)prints.shift();return k}
function footprints(Y){for(let i=prints.length-1;i>=0;i--){const p=prints[i],a=(S.t-p.t)/p.life;if(a>1){prints.splice(i,1);continue}if(Math.abs(p.x-cam.x)>18||Math.abs(p.z-cam.z)>18)continue;const w=.17,h=.32,{fx,fz}=p;const c=FOOT[p.l],k=c[3]*(p.thin?.5:1)*Math.min(1,(1-a)*2.2);for(const[u,v]of[[0,0],[0,1],[1,1],[0,0],[1,1],[1,0]])Y.push(p.x+fx*h*(.5-v)+fz*w*(.5-u),p.y||.026,p.z+fz*h*(.5-v)-fx*w*(.5-u),p.s<0?u:1-u,v,c[0],c[1],c[2],k)}}
const pMain=prog(`layout(location=0)in vec3 a;layout(location=1)in vec3 n;layout(location=2)in vec2 t;layout(location=3)in vec4 f;layout(location=4)in float l;layout(location=5)in vec4 c;
uniform mat4 uVP;uniform vec4 uSw,uOs;uniform vec3 uSc;uniform float uT;out vec3 P,N,Wp;out vec2 uv;out vec4 F;flat out float L;out vec4 K;void main(){vec3 a=a;if(uSw.x!=0.){float h=max((a.y-uSw.y)*uSw.z,0.),g=sin(uT*.31+uSw.w)*.5+.6;a.x+=uSw.x*h*(sin(uT*1.7+uSw.w)*.7+sin(uT*3.9+uSw.w*2.+a.x*1.4)*.3)*g;a.z+=uSw.x*h*.5*sin(uT*1.3+uSw.w+a.x)*g;}P=a;N=n;uv=t;F=f;L=l;K=c;Wp=uOs.w>.5?vec3(a.x*uSc.x,a.y*uSc.z,a.z*uSc.y)+uOs.xyz:a;gl_Position=uVP*vec4(Wp,1);}`,
LIT+ATLF+`in vec3 P,N,Wp;in vec2 uv;in vec4 F;flat in float L;in vec4 K;uniform sampler2DArray uTex;uniform vec4 uOs;uniform vec3 uFr;uniform vec2 uFx;uniform float uCir[4];uniform float uGh;uniform vec3 uFoc;uniform vec3 uEye;uniform float uIn;out vec4 o;
void main(){
	if(uOs.w>.5&&(Wp.z<uFr.x||Wp.z>uFr.y||Wp.y>uFr.z||Wp.x<uFx.x||Wp.x>uFx.y))discard;bool mat=L<${MATS}.-.5;
	bool isA=L>899.,win=isA&&F.z<-1.5;float em=0.,bare=0.,glK=1.;vec2 dx=dFdx(uv),dy=dFdy(uv);vec4 t;bool all=win&&F.z<-1.65;
	if(isA){t=atl(uv,dx,dy);if(all)t.a=.3;if(L>${ATL}.+39.5)t.a=max(t.a,.51);if(t.a<.25)discard;em=clamp((t.a-.53)/.45,0.,1.);bare=step(19.5,mod(L-${ATL}.,40.));int ci=int(mod(L-${ATL}.,20.)+.5);glK=uCir[ci];if(win&&t.a<.45)discard;}else{t=texture(uTex,vec3(uv,L));if(!mat&&t.a<.3)discard;}
	vec3 al=pow(t.rgb,vec3(2.2))*K.rgb,n=normalize(N);if(isA)al*=mix(vec3(.86),vec3(.1,.13,.2),em*(1.-glK));vec4 M=uOs.w>.5?vec4(0):mapAt(P.xz+N.xz*.25);float wet=0.,gl=isA?em*glK*K.a*1.15:max(K.a,0.),out_=M.b;
	if(!gl_FrontFacing&&!mat)n=-n;
	if(isA){float l0=dot(t.rgb,vec3(.33)),lx=dot(atl(uv+vec2(1,0),dx,dy).rgb,vec3(.33))-l0,ly=dot(atl(uv+vec2(0,1),dx,dy).rgb,vec3(.33))-l0;vec3 T=abs(n.y)>.95?vec3(1,0,0):normalize(cross(vec3(0,1,0),n)),B=abs(n.y)>.95?vec3(0,0,1):-abs(cross(n,T));n=normalize(n-(T*clamp(lx,-.5,.5)+B*clamp(ly,-.5,.5))*1.1*(1.-em));}
	if(mat){float e=1./256.;float hx=texture(uTex,vec3(uv+vec2(e,0),L)).a-t.a,hy=texture(uTex,vec3(uv+vec2(0,e),L)).a-t.a;
		vec3 T=abs(n.y)>.95?vec3(1,0,0):normalize(cross(vec3(0,1,0),n)),B=cross(n,T);if(abs(n.y)>.95)B=vec3(0,0,1);else B=-abs(B);n=normalize(n-(T*hx+B*hy)*1.5);
		if(F.z>0.){vec2 q=min(F.xy,F.zw-F.xy);float d=min(q.x,q.y),z=texture(uNz,(P.xy+P.zz)/2.3).r;al*=1.+.55*smoothstep(.05,.02,d)*step(.42,z);}
		if(abs(L-${LN.ice}.)<.5)wet=1.;
	}
		if((mat?K.a>=0.:isA&&bare<.5)&&out_>.5){ // 积雪，对齐到像素格
			vec2 g=(floor(P.xz*24.)+.5)/24.;float a=texture(uNz,g/7.).r,b=texture(uNz,g/1.9).g,amt=P.y<.16?M.g:.6;
			float s=N.y>.4?smoothstep(.0,.07,amt+(a-.5)*1.5+(b-.5)*.8-.52):0.;if(L>${ATL}.+39.5)s=s*smoothstep(.8,.95,N.y)*step(.44,b);if(N.y<.3&&N.y>-.1)s=smoothstep(.62,.7,b)*smoothstep(.5,.0,P.y)*.7;
			vec3 sc=vec3(.60,.67,.80)*(.82+.35*b);al=mix(al,sc,s);float e2=.02;vec2 dn=vec2(texture(uNz,(g+vec2(e2,0))/1.9).g-b,texture(uNz,(g+vec2(0,e2))/1.9).g-b);if(N.y>.4)n=normalize(mix(n,normalize(N+vec3(-dn.x,0,-dn.y)*7.),s));wet=(1.-s)*step(.7,N.y)*step(P.y,.2)*smoothstep(.42,.6,texture(uNz,P.xz/17.).r);}
	float ao=N.y>.5?1.-clamp((M.r*3.-P.y)*.42,0.,.62):mix(1.,.5,exp(-max(P.y,0.)*2.6));if(P.y<-.1)ao*=exp(P.y*(abs(L-${LN.ice}.)<.5||abs(L-${LN.snow}.)<.5?.05:.33));
	vec3 li=mix(vec3(.05,.05,.062),uAmb*(.5+.5*max(N.y,0.)+.2*max(N.z,0.))+uSky*max(n.y,0.),out_);
	float sv=1.;if(out_>.5){sv=shad(uS0,uM0,P+N*.06,.0014,.0007);li+=uSunC*max(dot(n,uSun),0.)*sv;sv=mix(1.,mix(.42,1.,sv),smoothstep(.05,.3,dot(N,uSun)));}
	vec3 V=normalize(uEye-P),sp=vec3(0);folk(P+N*.01,vec2(1e4));
	for(int i=0;i<${NL};i++){vec3 l=uL[i].xyz-P;float d=length(l),a=1.-d/uL[i].w;if(a<=0.)continue;l/=max(d,.01);a*=a*occ(i,P,N)*ps[i];li+=uC[i]*a*(.12+max(dot(n,l),0.));sp+=uC[i]*a*pow(max(dot(n,normalize(l+V)),0.),40.)*(wet*2.2+(mat?.1:.02));}
	li*=sv;sp*=sv;li+=spot(P,n,.05,P+N*.05);
	vec3 c=al*li*ao+sp*ao+al*gl*1.6;
	if(uOs.w>.5){vec3 v=Wp-uEye,g=uEye+v*((uFr.y-uEye.z)/v.z);float z=texture(uNz,vec2(g.x+g.y*.6-uEye.x*.35,g.y)/5.).r;c=c*.92+uSky*(.05+.2*smoothstep(.52,.75,z));}
	o=vec4(fogIt(c,P,out_),1);if(uIn>.5&&P.x<58.)o.rgb=vec3(0);if(uGh<1.){float d=length((gl_FragCoord.xy-uFoc.xy)*vec2(1.,.8))/uFoc.z;o.a=mix(uGh*mix(.2,1.9,smoothstep(.55,2.2,d)),1.,smoothstep(.5,1.,uGh));}
}`);
const pDepth=prog(`layout(location=0)in vec3 a;layout(location=2)in vec2 t;layout(location=4)in float l;uniform mat4 uVP;out vec2 uv;flat out float L;void main(){uv=t;L=l;gl_Position=uVP*vec4(a,1);}`,`in vec2 uv;flat in float L;uniform sampler2DArray uTex;uniform sampler2D uMod;void main(){if(L>${ATL}.+39.5){}else if(L>899.){if(texture(uMod,uv/vec2(${MZs[0]}.,${MZs[1]}.)).a<.25)discard;}else if(L>${MATS}.-.5&&texture(uTex,vec3(uv,L)).a<.4)discard;}`);
const pDepS=prog(`layout(location=0)in vec3 a;layout(location=1)in vec2 t;uniform mat4 uVP;out vec2 uv;void main(){uv=t;gl_Position=uVP*vec4(a,1);}`,`in vec2 uv;uniform sampler2D uSpr;void main(){if(texture(uSpr,uv).a<.5)discard;}`);
// 角色：逐像素法线，受月光、路灯、手电、灵前灯火照射
const pSpr=prog(`layout(location=0)in vec3 a;layout(location=1)in vec2 t;layout(location=2)in vec4 b;layout(location=3)in float k;uniform mat4 uVP;out vec2 uv;flat out vec4 B;out vec3 P;flat out float K;void main(){uv=t;B=b;P=a;K=k;gl_Position=uVP*vec4(a,1);}`,
LIT+`in vec2 uv;flat in vec4 B;in vec3 P;flat in float K;uniform sampler2D uSpr,uNor;uniform float uDbg;uniform vec3 uEye;uniform mat4 uVP;out vec4 o;void main(){vec2 z=vec2(textureSize(uSpr,0)),g=uv*z,i=floor(g+.5),w=i+clamp((g-i)/max(fwidth(g),1e-4),-.5,.5);vec4 t=texture(uSpr,w/z),m=texture(uNor,w/z);if(t.a<.5)discard;
	vec3 al=pow(t.rgb,vec3(2.2)),n=m.xyz*2.-1.;n.x*=B.z;n=normalize(n);
	vec3 q=P;q.xy=(floor(P.xy/${PXM})+.5)*${PXM};q.z=B.y+m.a*.42;float ind=mapAt(B.xy).b;
	// 厚度：越靠轮廓、越靠脚越暗；再朝最强的光走几步，被自己身体挡住的地方落影
	float hgt=m.a,ao=mix(.5,1.,smoothstep(.05,.62,hgt))*mix(.62,1.,smoothstep(0.,1.5,P.y-B.w)),self=1.;
	vec3 dom=ind*uSunC*uSun*.8,lc_=ind*uSunC*.7;for(int i=0;i<${NL};i++){vec3 l=uL[i].xyz-vec3(B.x,1.3,B.y);float d=length(l),a=1.-d/uL[i].w;if(a>0.){a*=a;dom+=l/max(d,.05)*a*dot(uC[i],vec3(.33));lc_+=uC[i]*a*.6;}}
	{vec2 s=normalize(dom.xy+vec2(1e-4,0))*vec2(B.z,-1.)*1.7/z,c=(i)/z;float up=max(dom.z,.15)/max(length(dom.xy),.05)*.05,o_=0.;for(int k=1;k<=6;k++){vec4 e=texture(uNor,c+s*float(k));if(texture(uSpr,c+s*float(k)).a>.5)o_=max(o_,e.a-hgt-.04-up*float(k));}self=1.-.62*smoothstep(0.,.16,o_);}
	folk(q,B.xy);vec3 li=mix(vec3(.085,.08,.095),uAmb*1.1+uSky*.75*max(n.y,0.),ind)*(.62+.38*n.y)*ao;
	li+=self*ind*uSunC*1.25*clamp((dot(n,uSun)+.25)/1.25,0.,1.)*shad(uS0,uM0,vec3(B.x,q.y,B.y)+uSun*.9,.002,.0007);
	for(int i=0;i<${NL};i++){vec3 l=uL[i].xyz-q;float d=length(l),a=1.-d/uL[i].w;if(a<=0.)continue;l/=max(d,.05);a*=a*mix(.12,1.,occ(i,vec3(B.x,q.y,B.y),vec3(0,0,.3))*ps[i]);float nl=dot(n,l),rim=pow(1.-max(n.z,0.),1.6)*max(-l.z+.25,0.)*max(dot(n.xy,l.xy)+.35,0.);li+=uC[i]*a*(max(nl,0.)*1.4*self+.05*ao+rim*2.3);}
	vec3 tl=uLampP-q;li+=spot(q,n,.2,vec3(B.x,q.y,B.y)+normalize(tl)*.75)*1.1;
	// 形体光：朝主光的一侧提亮，背光一侧压暗；主光一侧的轮廓再勾一道边
	{vec3 fd=normalize(vec3(dom.x,max(dom.y,.0)*.6+.25*length(dom),abs(dom.z)*.35+.3*length(dom)));float f=dot(n,fd)*.5+.5;li*=mix(.38,1.42,smoothstep(.22,.98,f));
	float e=smoothstep(.34,.1,hgt)*smoothstep(.1,.75,dot(normalize(n.xy+1e-4),normalize(dom.xy+1e-4)));li+=e*lc_*1.5;}
	vec3 c=al*li;
	vec4 zp=uVP*vec4(P+normalize(uEye-P)*(.12+hgt*.3),1);gl_FragDepth=zp.z/zp.w*.5+.5;
	o=vec4(uDbg>1.5?vec3(hgt):uDbg>.5?n*.5+.5:fogIt(c,vec3(B.x,1.,B.y),ind),1);}`);
// 影子：把轮廓按灯的方向放倒在地上，越远越淡
const pCast=prog(`layout(location=0)in vec3 a;layout(location=1)in vec4 t;layout(location=2)in vec2 k;uniform mat4 uVP;out vec4 T;out vec2 K;void main(){T=t;K=k;gl_Position=uVP*vec4(a,1);gl_Position.z-=.0016*gl_Position.w;}`,`in vec4 T;in vec2 K;uniform sampler2D uSpr;out vec4 o;void main(){float a;if(K.y<0.){float d=length(T.xy);a=smoothstep(1.,.25,d);}else{vec2 e=vec2(.0008+.0022*K.y)*vec2(1.,1.4);a=0.;for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++){vec2 u=T.xy+vec2(i,j)*e;if(u.x>min(T.z,T.w)&&u.x<max(T.z,T.w))a+=step(.5,texture(uSpr,u).a);}a*=(1.-.5*K.y*K.y)/9.;}a*=K.x;if(a<.01)discard;o=vec4(0,0,0,a);}`);
// 脚印：边缘化开的浅印，只把脚下的颜色压深一点或提亮一点
const pFoot=prog(`layout(location=0)in vec3 a;layout(location=1)in vec2 t;layout(location=2)in vec4 c;uniform mat4 uVP;out vec2 uv;out vec3 P;flat out vec4 C;void main(){uv=t;P=a;C=c;gl_Position=uVP*vec4(a,1);gl_Position.z-=.0012*gl_Position.w;}`,`in vec2 uv;in vec3 P;flat in vec4 C;uniform sampler2D uNz;out vec4 o;void main(){vec2 p=(uv-.5)*vec2(.52,1.);float a=length((p-vec2(-.01,-.14))/vec2(.155,.27)),b=length((p-vec2(.02,.28))/vec2(.115,.16)),m=length((p-vec2(.015,.1))/vec2(.12,.22)),n=texture(uNz,P.xz*.9).g-.5,q=texture(uNz,P.xz*3.1).r-.5;float d=min(min(a,b),m+.12)+n*.5+q*.35,s=1.-smoothstep(.45,1.15,d);if(s<.01)discard;o=vec4(mix(vec3(1),C.rgb,s*C.a*(.8+n*.8)),1);}`);
const FOOT={fsnow:[.05,.07,.15,1],fsoil:[.07,.06,.06,1],fstub:[.14,.13,.1,.92],fmud:[.6,.55,.5,.6],fcrop:[.62,.6,.5,.55],fwet:[.66,.68,.72,.5],fpow:[1.45,1.55,1.75,.45],fbare:[.16,.19,.28,.92]};
const pPart=prog(`layout(location=0)in vec3 a;layout(location=1)in vec3 t;layout(location=2)in vec4 c;uniform mat4 uVP;out vec3 uv;out vec4 C;void main(){uv=t;C=c;gl_Position=uVP*vec4(a,1);}`,`in vec3 uv;in vec4 C;uniform sampler2DArray uTex;out vec4 o;void main(){float a=texture(uTex,uv).a;o=vec4(C.rgb*a*C.a,0.);}`);
const FSQ=`out vec2 uv;void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(uv*2.-1.,0,1);}`;
const NEAR=8,FAR=110,LINZ=`float lin(float z){return 2.*${NEAR}.*${FAR}./(${FAR+NEAR}.-(z*2.-1.)*${FAR-NEAR}.);}`;
// 雾里的光晕：沿视线对每盏灯解析积分
const pVol=prog(FSQ,LIT+LINZ+`in vec2 uv;uniform sampler2D uZ;uniform vec3 uEye,uR,uU,uF;uniform vec2 uTan;out vec4 o;void main(){float z=lin(texture(uZ,uv).r);vec2 q=(uv*2.-1.)*uTan;vec3 r=uF+uR*q.x+uU*q.y;float rl=length(r);r/=rl;float D=z*rl;vec3 s=vec3(0);
	for(int i=0;i<${NL-1};i++){vec3 e=uL[i].xyz-uEye;float t=dot(e,r),h2=max(dot(e,e)-t*t,0.),h=sqrt(h2+.05),R=uL[i].w*.75;if(h>R)continue;float w=1.-h/R;s+=uC[i]*w*w*(atan((D-t)/h)+atan(t/h))/h;}
	float a=max((uEye.y-3.2)/-r.y,0.),b=min(D,max((uEye.y)/-r.y,0.)),j=fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5);vec3 g=vec3(0);if(b>a){float st=(b-a)/10.;for(int i=0;i<10;i++){vec3 p=uEye+r*(a+st*(float(i)+j));g+=spot(p,vec3(0,1,0),40.,p)*st*(.5+texture(uNz,p.xz/9.+vec2(uT*.01,p.y*.07)).r);}}
	o=vec4(s*.03+g*.022,1);}`);
const pBlur=prog(FSQ,`in vec2 uv;uniform sampler2D uI;uniform vec2 uD;uniform float uK;out vec4 o;void main(){vec3 s=vec3(0);float w=0.;for(int i=-4;i<=4;i++){float g=exp(-float(i*i)/8.);vec3 c=texture(uI,uv+uD*float(i)).rgb;if(uK>0.)c=max(c-uK,0.);s+=min(c,vec3(12))*g;w+=g;}o=vec4(s/w,1);}`);
// 移轴景深：半分辨率圆形散景
const COC=LINZ+`uniform float uFocus;float coc(sampler2D Z,vec2 u){float z=lin(texture(Z,u).r),c=clamp((abs(z-uFocus)-4.)/9.,0.,1.);return max(c,smoothstep(.33,.6,abs(u.y-.46))*.8);}`;
const pDof=prog(FSQ,COC+`in vec2 uv;uniform sampler2D uI,uZ;uniform vec2 uR;out vec4 o;void main(){float c0=coc(uZ,uv),R=c0*uR.y*.0135;vec3 s=texture(uI,uv).rgb;float w=1.;for(int i=1;i<34;i++){float f=float(i),a=f*2.39996,r=sqrt(f/34.);vec2 u=uv+vec2(cos(a),sin(a))*r*R/uR;float c=coc(uZ,u),k=smoothstep(0.,.25,c)*.98+.02;vec3 t=min(texture(uI,u).rgb,vec3(9));k*=1.+dot(t,vec3(.4));s+=t*k;w+=k;}o=vec4(s/w,c0);}`);
const pPost=prog(FSQ,COC+`in vec2 uv;uniform sampler2D uI,uZ,uB,uB2,uSoft,uV;uniform vec2 uR;uniform float uT,uDim,uWarm,uGlitch;out vec4 o;
void main(){vec2 u=uv;if(uGlitch>0.){float l=floor(uv.y*60.);float r=fract(sin(l*91.7+floor(uT*17.)*13.)*4375.);u.x+=step(1.-uGlitch*.35,r)*(r-.8)*.12;}
	vec4 s=texture(uSoft,u);float k=smoothstep(.02,.22,coc(uZ,u));vec3 c=mix(texture(uI,u).rgb,s.rgb,k);c+=texture(uV,u).rgb;c+=texture(uB,u).rgb*.55+texture(uB2,u).rgb*.75;
	vec2 q=(uv-.5)*vec2(1.0,1.08);c*=mix(.22,1.,1.-smoothstep(.25,.78,length(q)));
	c*=1.25;c=c*(2.51*c+.03)/(c*(2.43*c+.59)+.14);c=pow(clamp(c,0.,1.),vec3(1./2.2));
	float l=dot(c,vec3(.3,.59,.11));c=mix(c*vec3(1.05,1.,.93),c*vec3(.88,.99,1.12),smoothstep(.7,.1,l)*(1.-uWarm*.7));c=mix(vec3(l),c,1.1-.5*uGlitch);
	c+=(fract(sin(dot(gl_FragCoord.xy+uT*61.,vec2(12.9898,78.233)))*43758.5453)-.5)*.02;o=vec4(c*uDim,1);}`);
const vao=(buf,st,at)=>{const v=gl.createVertexArray();gl.bindVertexArray(v);gl.bindBuffer(gl.ARRAY_BUFFER,buf);let o=0;at.forEach((n,i)=>{gl.enableVertexAttribArray(i);gl.vertexAttribPointer(i,n,gl.FLOAT,false,st*4,o*4);o+=n});return v};
const mk=()=>gl.createBuffer(),bS=mk(),bD=mk(),bY=mk(),bP=mk(),bZ=mk(),bQ=mk(),bC=mk(),bF=mk(),FM=[3,3,2,4,1,4];
const up=(b,m,h=gl.STREAM_DRAW)=>{gl.bindBuffer(gl.ARRAY_BUFFER,b);gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(m),h)};
// 按物体重排静态网格：0 是不会变的，其余每组可单独变淡或随风动
{const sort=(M,key)=>{const T=VS*3,n=M.a.length/T,own=new Int32Array(n),tag=M===G?'g':'d';for(const q of OBJ)if(q[tag])for(let i=q[tag][0]/T;i<q[tag][1]/T;i++)own[i]=q.i;
	const A=M.a;for(let i=0;i<n;i++){if(own[i])continue;const o=i*T,c=k=>(A[o+k]+A[o+VS+k]+A[o+2*VS+k])/3,x=c(0),y=c(1),z=c(2);if(y<.13)continue;for(const q of OBJ)if(q.b&&!q.sw&&x>q.b[0]-.4&&x<q.b[2]+.4&&z>q.b[1]-.4&&z<q.b[3]+q.fr&&y<q.b[4]+.6){own[i]=q.i;break}}
	const cnt=new Int32Array(OBJ.length+2);for(let i=0;i<n;i++)cnt[own[i]+1]++;for(let i=0;i<OBJ.length+1;i++)cnt[i+1]+=cnt[i];const at=cnt.slice(),out=new Float32Array(A.length);for(let i=0;i<n;i++){const o=at[own[i]]++*T;for(let k=0;k<T;k++)out[o+k]=A[i*T+k]}
	OBJ.forEach(q=>q[key]=[cnt[q.i]*3,(cnt[q.i+1]-cnt[q.i])*3]);M.n0=cnt[1]*3;M.a=out};
sort(G,'G');sort(D,'D');for(const q of OBJ){q.k=1;if(q.sw&&!q.tree){const x=(q.b[0]+q.b[2])/2,z=(q.b[1]+q.b[3])/2;q.on=OBJ.find(p=>!p.sw&&x>p.b[0]&&x<p.b[2]&&z>p.b[1]&&z<p.b[3]+.6)}}}
up(bS,G.a,gl.STATIC_DRAW);up(bD,D.a,gl.STATIC_DRAW);
const nS=G.a.length/VS,nD=D.a.length/VS,vS=vao(bS,VS,FM),vD=vao(bD,VS,FM),vY=vao(bY,VS,FM),vP=vao(bP,10,[3,3,4]),vZ=vao(bZ,10,[3,2,4,1]),vQ=vao(bQ,5,[3,2]),vC=vao(bC,SHW,[3,4,2]),vF=vao(bF,9,[3,2,4]),vN=gl.createVertexArray();
// 断路器控制的灯带与窗：记下顶点范围不划算，直接用灯光强度表现，窗面另存一份暗色覆盖
G.a=D.a=null;
const shadowMap=(n,w=n)=>{const t=T2(w,n,gl.DEPTH_COMPONENT24,gl.DEPTH_COMPONENT,gl.UNSIGNED_INT,null,gl.LINEAR);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_COMPARE_MODE,gl.COMPARE_REF_TO_TEXTURE);const f=gl.createFramebuffer();gl.bindFramebuffer(gl.FRAMEBUFFER,f);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.TEXTURE_2D,t,0);gl.drawBuffers([gl.NONE]);gl.readBuffer(gl.NONE);return{t,f,n}};
// 灯影：从每盏灯往四面扫一圈，记下每个方位、每段距离上影子有多高
let psTex=null,psMs=0;const PA=360,PD=96;function bakeLamps(){const t0=performance.now(),R=20,x0=MX,z0=MZ,w=MWm*R,h=MHm*R,g0=new Float32Array(w*h),rg=(L,g)=>{
	for(const s of L){if(s.hang||s[4]<.3)continue;const i0=clamp(Math.floor((s[0]-x0)*R),0,w),i1=clamp(Math.ceil((s[2]-x0)*R),0,w),j0=clamp(Math.floor((s[1]-z0)*R),0,h),j1=clamp(Math.ceil((s[3]-(s.wall?1:0)-z0)*R),0,h);for(let j=j0;j<j1;j++)for(let i=i0;i<i1;i++)g[j*w+i]=Math.max(g[j*w+i],s[4])}return g};rg(solids,g0);for(const k in RM)RM[k].hg=rg(RM[k].solids,new Float32Array(w*h));let g=g0;
	const n=lights.length,o=new Uint8Array(PA*PD*n),at=(x,z)=>g[clamp((z-z0)*R|0,0,h-1)*w+clamp((x-x0)*R|0,0,w-1)];
	lights.forEach((l,k)=>{l.i=k;g=l.room?RM[l.room].hg:g0;const own=at(l.x,l.z);for(let a=0;a<PA;a++){const u=(a+.5)/PA*4;let dx=u<2?1-u:u-3,dz=u<1?u:u<3?2-u:u-4;const m=Math.hypot(dx,dz);dx/=m;dz/=m;let q=1e9,d=.05,free=own<=0;for(let b=0;b<PD;b++){const e=(b+.5)/PD*l.r;for(;d<e-.06;d+=.05){const y=at(l.x+dx*d,l.z+dz*d);if(!free){if(y<=0)free=true;continue}if(y>0&&d>.25)q=Math.min(q,Math.max(0,l.y-y)/d)}o[(k*PD+b)*PA+a]=q>1e8?0:clamp((l.y-q*e)/5,0,1)*255}}});
	psTex=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D_ARRAY,psTex);gl.pixelStorei(gl.UNPACK_ALIGNMENT,1);gl.texImage3D(gl.TEXTURE_2D_ARRAY,0,gl.R8,PA,PD,n,0,gl.RED,gl.UNSIGNED_BYTE,o);gl.pixelStorei(gl.UNPACK_ALIGNMENT,4);for(const[p,v]of[[gl.TEXTURE_MIN_FILTER,gl.LINEAR],[gl.TEXTURE_MAG_FILTER,gl.LINEAR],[gl.TEXTURE_WRAP_S,gl.REPEAT],[gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE]])gl.texParameteri(gl.TEXTURE_2D_ARRAY,p,v);for(const k in RM)delete RM[k].hg;psMs=performance.now()-t0}
// 进屋时把这一间的家具高度写进高度图，地上才有接触阴影
function roomMap(k){const o=RM[k],w=(o.w+2)*MR|0,h=(o.d+2)*MR|0,hg=new Float32Array(w*h),px=new Uint8Array(w*h*4);for(const s of o.solids)for(let j=0;j<h;j++)for(let i=0;i<w;i++){const x=RX-1+(i+.5)/MR,z=-1+(j+.5)/MR;if(x>s[0]&&x<s[2]&&z>s[1]&&z<s[3])hg[j*w+i]=Math.max(hg[j*w+i],Math.min(s[4],3))}for(let j=0;j<h;j++)for(let i=0;i<w;i++){let s=0,n=0;for(let b=-2;b<=2;b++)for(let a=-2;a<=2;a++){const x=i+a,y=j+b;if(x>=0&&y>=0&&x<w&&y<h){s+=hg[y*w+x];n++}}px.set([s/n/3*255*.8,0,0,255],(j*w+i)*4)}gl.bindTexture(gl.TEXTURE_2D,mapTex);gl.texSubImage2D(gl.TEXTURE_2D,0,(RX-1-MX)*MR,(-1-MZ)*MR,w,h,gl.RGBA,gl.UNSIGNED_BYTE,px)}
for(const k in RM){const o=RM[k],a=mk(),b=mk();up(a,o.g,gl.STATIC_DRAW);up(b,o.dd,gl.STATIC_DRAW);o.n=o.g.length/VS;o.nd=o.dd.length/VS;o.vS=vao(a,VS,FM);o.vD=vao(b,VS,FM);o.g=o.dd=null}
cellBuild();{const a=mk();up(a,new Float32Array(CV),gl.STATIC_DRAW);CELLS.vao=vao(a,VS,FM);CELLS.n=CV.length/VS;CV.length=0;for(const c of CELLS){const q=OBJ.find(q=>c.x>=q.b[0]&&c.x<=q.b[2]&&c.zf>=q.b[1]-.1&&c.zf<=q.b[3]+.1&&(!q.house||q.house===c.house)&&q.b[2]-q.b[0]>(c.house==='booth'?1.9:2.5));if(q)(q.cells||(q.cells=[])).push(c)}}
const sm0=shadowMap(2048),sm1=shadowMap(1024),smR=shadowMap(2048,4096);
let W=0,Hh=0,RT=null;const CF=HDR?gl.RGBA16F:gl.RGBA8,CT=HDR?gl.HALF_FLOAT:gl.UNSIGNED_BYTE;
const target=(w,h)=>{const t=T2(w,h,CF,gl.RGBA,CT,null,gl.LINEAR),f=gl.createFramebuffer();gl.bindFramebuffer(gl.FRAMEBUFFER,f);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,t,0);return{t,f,w,h}};
function resize(){
	const dpr=Math.min(devicePixelRatio||1,2),w=Math.max(2,innerWidth*dpr|0),h=Math.max(2,innerHeight*dpr|0);if(w===W&&h===Hh)return;W=w;Hh=h;
	const k=Math.min(1,1760/Math.max(w,h*1.4)),rw=Math.max(16,w*k|0),rh=Math.max(16,h*k|0);$('gl').width=rw;$('gl').height=rh;
	if(RT){for(const r of RT.all){gl.deleteTexture(r.t);gl.deleteFramebuffer(r.f)}gl.deleteRenderbuffer(RT.rc);gl.deleteRenderbuffer(RT.rz);gl.deleteFramebuffer(RT.ms);gl.deleteTexture(RT.z)}
	const full=target(rw,rh),z=T2(rw,rh,gl.DEPTH_COMPONENT24,gl.DEPTH_COMPONENT,gl.UNSIGNED_INT,null,gl.NEAREST);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.TEXTURE_2D,z,0);
	const ms=gl.createFramebuffer(),rc=gl.createRenderbuffer(),rz=gl.createRenderbuffer();gl.bindFramebuffer(gl.FRAMEBUFFER,ms);
	gl.bindRenderbuffer(gl.RENDERBUFFER,rc);gl.renderbufferStorageMultisample(gl.RENDERBUFFER,4,CF,rw,rh);gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.RENDERBUFFER,rc);
	gl.bindRenderbuffer(gl.RENDERBUFFER,rz);gl.renderbufferStorageMultisample(gl.RENDERBUFFER,4,gl.DEPTH_COMPONENT24,rw,rh);gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.RENDERBUFFER,rz);
	const a=[[2],[4],[4],[16],[16],[2],[2]].map(([d])=>target(rw/d|0||1,rh/d|0||1));RT={full,z,ms,rc,rz,rw,rh,a,all:[full,...a]};
}
const bindT=(u,i,t,ty=gl.TEXTURE_2D)=>{gl.activeTexture(gl.TEXTURE0+i);gl.bindTexture(ty,t);gl.uniform1i(u,i)};

// ───────────────────────── 画面
const CZ=2.5,PITCH=38*Math.PI/180,DIST=33,FOV=17.6*Math.PI/180,cam={x:42,z:1,k:1},parts=[],prints=[...ICEP];let VP,DBG=0;
const toScreen=(x,y,z)=>{const w=VP[3]*x+VP[7]*y+VP[11]*z+VP[15];return[(VP[0]*x+VP[4]*y+VP[8]*z+VP[12])/w*.5+.5,.5-(VP[1]*x+VP[5]*y+VP[9]*z+VP[13])/w*.5]};
// 时段：黄昏、夜、天亮
const ENV={dusk:{sun:[1.12,1.02,1.2],amb:[.085,.1,.16],sky:[.04,.055,.1],fog:[.105,.125,.175],d:.068},night:{sun:[.48,.64,1.02],amb:[.036,.05,.092],sky:[.02,.03,.058],fog:[.034,.045,.075],d:.08},dawn:{sun:[1.6,1.25,1.1],amb:[.2,.23,.31],sky:[.12,.15,.21],fog:[.3,.33,.4],d:.05}};
const env=JSON.parse(JSON.stringify(ENV.dusk));
const flick=(l,i,t)=>{let k=1;if(l.fl===1)k=l.fire?.8+.25*Math.sin(t*11+i)+.15*Math.sin(t*23.7):Math.sin(t*23+i)+Math.sin(t*7.3+i*2)>1.05?.2:1;else if(l.fl)k=1-l.fl*.35+.12*Math.sin(t*9+i)+.1*Math.sin(t*17.3+i);if(l.blink)k*=(t%1.4)<.7?1:.05;if(l.alt)k*=((t*1.3|0)%2===l.alt-1)?1:.04;return k};
function draw(dt){
	if(!psTex)bakeLamps();resize();const asp=RT.rw/RT.rh,ind=me.x>58,rm=S.room?RM[S.room]:null,hall=ind&&!rm,k=1-Math.exp(-dt*4.5),ck=cam.follow||me,tx=rm&&!cam.follow?clamp(ck.x,RX+rm.w/2-.7,RX+rm.w/2+.7):rm?ck.x:ind?clamp(ck.x,66,88):clamp(ck.x,-42,42),tz=(rm&&!cam.follow?clamp(ck.z,rm.d*.62,rm.d*.62+.5):rm?ck.z:ind?clamp(ck.z,3.4,6.4):ck.z)-CZ;if(cam.snap){cam.x=tx;cam.z=tz;cam.snap=0;cam.cut=1}cam.x+=(tx-cam.x)*k;cam.z+=(tz-cam.z)*k;cam.k+=((cam.zoom||(rm?.8:ind?.86:1))-cam.k)*(1-Math.exp(-dt*1.6));
	for(const q of['sun','amb','sky','fog'])for(let i=0;i<3;i++)env[q][i]+=(ENV[S.env][q][i]-env[q][i])*Math.min(1,dt*.5+(S.envNow?1:0));env.d+=(ENV[S.env].d-env.d)*Math.min(1,dt*.5+(S.envNow?1:0));S.envNow=0;
	const f0=asp<1.25?2*Math.atan(Math.tan(FOV/2)*1.25/asp):FOV,f=f0*cam.k,cp=Math.cos(PITCH),spp=Math.sin(PITCH),eye=[cam.x,spp*DIST+.6,cam.z+cp*DIST];VP=mul(persp(f,asp,NEAR,FAR),look(eye,[cam.x,.6,cam.z],[0,1,0]));
	const t=S.t,Y=new Mesh(),X=new Mesh();dynamic(X,Y);const ft=[];footprints(ft);if(ft.length)up(bF,ft);
	const Lv=doorLeaves(),nL=Lv.a.length/VS,nX=X.a.length/VS,nY=Y.a.length/VS;up(bY,X.a.concat(Lv.a,Y.a));for(const q of OBJ)if(q.lv)q.lv[0]+=nX;
	// 角色面片：正对镜头；投影面片：正对光源
	const sun=[.68,.56,.1],sl=Math.hypot(...sun),sd=sun.map(v=>v/sl);
	let lp,ld,lc,cone,fovS;if(hall){lp=[altar.x,altar.y+.75,altar.z-1.1];ld=[-.12,-.42,1];lc=[1.7,1.02,.52].map(v=>v*(1+.1*Math.sin(t*9)+.07*Math.sin(t*17.3))*S.altar);cone=.12;fovS=2.5}else{lp=[me.x+(me.dir===0?-.24:me.dir===1?.24:(me.flip?1:-1)*(me.dir===2?.62:.5)),.92,me.z+(me.dir===2?.06:me.lz*.34+.06)];ld=[me.lx,-.2,me.lz];lc=S.torch?[2.5,2.35,1.95]:[0,0,0];cone=.82;fovS=1.35}const dl=Math.hypot(...ld);ld=ld.map(v=>v/dl);
	const all=[me,...npcs].filter(n=>!n.hide&&(n.x>58)===ind&&Math.abs(n.x-cam.x)<17&&Math.abs(n.z-cam.z)<17),spr=[],q0=[],q1=[],sH=CH*PXM/cp,sW=CW*PXM/2;
	for(const n of all){let[u0,v0,u1,v1]=cellUV(n);if(n.flip)[u0,u1]=[u1,u0];const e=2.2*PXM/cp,y=-e+(n.y||0),px=PXM/cp;
		// 吸气时上半身落一格：分上下两块画
		for(const[a,b,o]of n.br?[[0,52,px],[53,CH,0]]:[[0,CH,0]]){const ya=y+sH-a*px-o,yb=y+sH-b*px-(o&&0),va=v0+a/AH,vb=v0+b/AH,v=[[n.x-sW,ya,n.z,u0,va],[n.x-sW,yb-o,n.z,u0,vb],[n.x+sW,yb-o,n.z,u1,vb],[n.x+sW,ya,n.z,u1,va]];for(const i of[0,1,2,0,2,3])spr.push(...v[i],n.x,n.z,n.flip?-1:1,n.y||0,0)}
		if(!n.noShadow)for(const[Q,dx,dz]of[[q0,sd[0],sd[2]],[q1,lp[0]-n.x,lp[2]-n.z]]){if(Q===q1&&n===me&&!hall)continue;const l=Math.hypot(dx,dz)||1,a=dz/l*sW,b=-dx/l*sW,w=[[-1,sH,u0,v0],[-1,0,u0,v1],[1,0,u1,v1],[1,sH,u1,v0]];for(const i of[0,1,2,0,2,3]){const[s,h,U,Vv]=w[i];Q.push(n.x+a*s,y+h*cp,n.z+b*s,U,Vv)}}}
	up(bZ,spr);up(bQ,q0.concat(q1));
	const pv=[];for(const p of parts){const s=p.s,a=p.a*Math.min(1,p.t*3)*Math.min(1,(p.life-p.t)*1.5),V=(x,y,U,Vv)=>pv.push(p.x+x,p.y+y*cp,p.z-y*spp,U,Vv,LN[p.l],...p.c,a);for(const v of[[-1,-1,0,1],[1,-1,1,1],[1,1,1,0],[-1,-1,0,1],[1,1,1,0],[-1,1,0,0]])V(v[0]*s,v[1]*s,v[2],v[3])}up(bP,pv);
	const sn=v=>Math.round(v*24)/24,cx=sn(cam.x),cz=sn(cam.z-1),M0=mul(ortho(20,20,1,70),look([cx+sd[0]*35,sd[1]*35,cz+sd[2]*35],[cx,0,cz],[0,0,-1])),M1=mul(persp(fovS,1,.3,16),look(lp,lp.map((v,i)=>v+ld[i]),[0,1,0]));
	gl.enable(gl.DEPTH_TEST);gl.disable(gl.BLEND);gl.depthMask(true);
	[[sm0,M0,0,q0.length/5],[sm1,M1,q0.length/5,q1.length/5]].forEach(([s,m,st,n],i)=>{gl.bindFramebuffer(gl.FRAMEBUFFER,s.f);gl.viewport(0,0,s.n,s.n);gl.clear(gl.DEPTH_BUFFER_BIT);if(i===0&&ind)return;gl.useProgram(pDepth.p);gl.uniformMatrix4fv(pDepth.uVP,false,m);bindT(pDepth.uTex,0,tex,gl.TEXTURE_2D_ARRAY);bindT(pDepth.uMod,6,modTex);gl.bindVertexArray(rm?rm.vS:vS);gl.drawArrays(gl.TRIANGLES,0,rm?(rm.cir&&!S.cir[rm.cir]?rm.n1:rm.n):nS);gl.bindVertexArray(rm?rm.vD:vD);gl.drawArrays(gl.TRIANGLES,0,rm?rm.nd:nD);gl.bindVertexArray(vY);gl.drawArrays(gl.TRIANGLES,0,nX+nL);gl.useProgram(pDepS.p);gl.uniformMatrix4fv(pDepS.uVP,false,m);bindT(pDepS.uSpr,0,sprA);gl.bindVertexArray(vQ);gl.drawArrays(gl.TRIANGLES,st,n)});
	gl.bindFramebuffer(gl.FRAMEBUFFER,RT.ms);gl.viewport(0,0,RT.rw,RT.rh);const fc=ind?[0,0,0]:env.fog;gl.clearColor(fc[0],fc[1],fc[2],1);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
	const uLi=new Float32Array(NL).fill(-1),uL=new Float32Array(NL*4).fill(.001),uC=new Float32Array(NL*3),Ls=lights.map((l,i)=>({l,i,d:Math.hypot(l.x-cam.x,(l.z-cam.z)*1.1)-l.r})).filter(v=>v.d<9&&!v.l.off&&(v.l.x>58)===ind&&(v.l.room||'')===S.room&&(!v.l.cir||S.cir[v.l.cir])).sort((a,b)=>a.d-b.d).slice(0,NL-1);
	const MR2=new Float32Array(32),rl=[];if(rm)Ls.forEach(({l},n)=>{if(rl.length<2&&l.y>2)rl.push([l,n])});
	if(rl.length){gl.bindFramebuffer(gl.FRAMEBUFFER,smR.f);gl.viewport(0,0,4096,2048);gl.clear(gl.DEPTH_BUFFER_BIT);gl.useProgram(pDepth.p);bindT(pDepth.uTex,0,tex,gl.TEXTURE_2D_ARRAY);bindT(pDepth.uMod,6,modTex);gl.enable(gl.POLYGON_OFFSET_FILL);gl.polygonOffset(1.5,2);rl.forEach(([l],j)=>{const m=mul(persp(164*Math.PI/180,1,.25,16),look([l.x,l.y,l.z],[l.x,0,l.z],[0,0,-1]));MR2.set(m,j*16);gl.viewport(j*2048,0,2048,2048);gl.uniformMatrix4fv(pDepth.uVP,false,m);gl.bindVertexArray(rm.vS);gl.drawArrays(gl.TRIANGLES,0,rm.n1)});gl.disable(gl.POLYGON_OFFSET_FILL);gl.bindFramebuffer(gl.FRAMEBUFFER,RT.ms);gl.viewport(0,0,RT.rw,RT.rh)}
	Ls.forEach(({l,i},n)=>{const e=flick(l,i,t)*(l.k===undefined?1:l.k)*(S.env==='dawn'&&l.street?.15:1)*1.05;uL.set([l.x,l.y,l.z,l.r],n*4);uLi[n]=l.i===undefined?-1:l.i;uC.set(l.c.map(v=>v*e),n*3)});rl.forEach(([,n],j)=>uLi[n]=-2-j);const uG=uC.slice();Ls.forEach(({l},n)=>{if(l.nog)uG.fill(0,n*3,n*3+3)});
	if(!hall&&S.torch){uL.set([lp[0]+me.lx*.25,1.1,lp[2]+me.lz*.25+.3,2.6],(NL-1)*4);uC.set([.62,.56,.44],(NL-1)*3)}else{uL.set([me.x-1.7,3.1,me.z+1.1,4.6],(NL-1)*4);uC.set(rm?(rm.cold?[.2,.24,.27]:[.26,.21,.16]):ind?[.34,.25,.17]:[.17,.2,.28],(NL-1)*3)}
	// 谁挡了哪盏灯：每人取照得最重的三盏，合起来最多 十六 组
	const PA_=new Float32Array(NPS*4).fill(-1),PU_=new Float32Array(NPS*4);{const A=[];for(const n of all){if(n.noShadow)continue;const L=[];Ls.forEach(({l,i},j)=>{const hd=Math.hypot(n.x-l.x,n.z-l.z),d=Math.hypot(hd,l.y),a=1-d/l.r;if(a>0&&hd>.03)L.push([(l.c[0]*.3+l.c[1]*.59+l.c[2]*.11)*flick(l,i,t)*(l.k===undefined?1:l.k)*a*a*(n===me?3:1),n,j])});L.sort((a,b)=>b[0]-a[0]);A.push(...L.slice(0,3))}A.sort((a,b)=>b[0]-a[0]).slice(0,NPS).forEach(([w,n,j],k)=>{if(w<.01)return;let[u0,v0,u1,v1]=cellUV(n);if(n.flip)[u0,u1]=[u1,u0];PA_.set([n.x,n.z,n.y||0,j],k*4);PU_.set([u0,v0,u1,v1],k*4)})}
	const common=p=>{gl.useProgram(p.p);if(p.uVP)gl.uniformMatrix4fv(p.uVP,false,VP);gl.uniform4fv(p.uL,uL);gl.uniform3fv(p.uC,uC);if(p.uPS){bindT(p.uPS,8,psTex,gl.TEXTURE_2D_ARRAY);gl.uniform1fv(p.uLi,uLi)}if(p.uSR){bindT(p.uSR,9,smR.t);gl.uniformMatrix4fv(p.uMR,false,MR2)}if(p.uCh){bindT(p.uCh,10,sprA);gl.uniform4fv(p.uPa,PA_);gl.uniform4fv(p.uPu,PU_)}if(p.uMap)bindT(p.uMap,1,mapTex);if(p.uNz)bindT(p.uNz,2,nzTex);if(p.uS0){bindT(p.uS0,3,sm0.t);gl.uniformMatrix4fv(p.uM0,false,M0)}if(p.uS1){bindT(p.uS1,4,sm1.t);gl.uniformMatrix4fv(p.uM1,false,M1);gl.uniform3fv(p.uLampP,lp);gl.uniform3fv(p.uLampD,ld);gl.uniform3fv(p.uLampC,lc);gl.uniform1f(p.uCone,cone)}
		for(const[u,v]of[['uSun',rm?[0,-.2,-.98]:sd],['uSunC',rm?[0,0,0]:env.sun],['uAmb',env.amb],['uSky',env.sky],['uFog',env.fog],['uMe',[cam.x,0,cam.z+CZ]],['uEye',eye]])if(p[u])gl.uniform3fv(p[u],v);if(p.uFogD)gl.uniform1f(p.uFogD,env.d);if(p.uT)gl.uniform1f(p.uT,t%1000)};
	common(pMain);bindT(pMain.uTex,0,tex,gl.TEXTURE_2D_ARRAY);bindT(pMain.uMod,6,modTex);gl.uniform1fv(pMain.uCir,[1,...['shop','flat','cold'].map(k=>S.cir[k]?1:0)]);gl.uniform4f(pMain.uOs,0,0,0,0);gl.uniform1f(pMain.uGh,1);gl.uniform4f(pMain.uSw,0,0,0,0);gl.uniform1f(pMain.uIn,ind?1:0);
	// 挡在主角（和正在说话的人）前面的整栋楼慢慢变淡
	const see=ind?[]:[[me.x,.5,me.z],[me.x,1.5,me.z],[me.x,2.5,me.z],[me.x-.8,1.2,me.z],[me.x+.8,1.2,me.z]],hitB=(p,b)=>{let a=0,c=.985;const m=[b[0],.1,b[1]],M=[b[2],b[4],b[3]];for(let i=0;i<3;i++){const d=eye[i]-p[i],u=(m[i]-p[i])/d,v=(M[i]-p[i])/d;if(Math.abs(d)<1e-5){if(p[i]<m[i]||p[i]>M[i])return false;continue}a=Math.max(a,Math.min(u,v));c=Math.min(c,Math.max(u,v))}return a<c&&(a>.0005||b.under)};
	const gho=[],near=[];for(const q of OBJ){const b=q.b,vis=(b[0]>58)===ind&&b[0]<cam.x+17&&b[2]>cam.x-17&&b[1]<cam.z+17&&b[3]>cam.z-24;if(!q.sw||q.tree){const w=!ind&&q.occ&&vis&&see.some(p=>hitB(p,b))?0:1;q.k=cam.cut?w:q.k+(w-q.k)*(1-Math.exp(-dt*(w?4:7)));if(q.k>.995)q.k=1}if(vis)near.push(q)}cam.cut=0;
	const one=(q,key)=>{const r=q[key];if(!r||!r[1])return;if(q.sw)gl.uniform4f(pMain.uSw,q.sw[0],q.sw[1],q.sw[2],q.b[0]*1.7+q.b[1]);else gl.uniform4f(pMain.uSw,0,0,0,0);gl.drawArrays(gl.TRIANGLES,r[0],r[1])},kOf=q=>q.on?Math.min(q.k,q.on.k):q.k;
	const solidQ=rm?[]:near.filter(q=>kOf(q)===1||!gho.push(q));
	gl.bindVertexArray(rm?rm.vS:vS);gl.drawArrays(gl.TRIANGLES,0,rm?(rm.cir&&!S.cir[rm.cir]?rm.n1:rm.n):G.n0);for(const q of solidQ)one(q,'G');gl.uniform4f(pMain.uSw,0,0,0,0);gl.bindVertexArray(vY);gl.drawArrays(gl.TRIANGLES,0,nX);for(const q of solidQ)one(q,'lv');gl.enable(gl.POLYGON_OFFSET_FILL);gl.polygonOffset(-1,-2);gl.bindVertexArray(rm?rm.vD:vD);gl.drawArrays(gl.TRIANGLES,0,rm?rm.nd:D.n0);for(const q of solidQ)one(q,'D');gl.uniform4f(pMain.uSw,0,0,0,0);gl.bindVertexArray(vY);gl.drawArrays(gl.TRIANGLES,nX+nL,nY);gl.disable(gl.POLYGON_OFFSET_FILL);
	// 窗里和门里：把真的房间摆到楼里，用屋里自己的灯
	if(!ind)for(const q of solidQ){const rk=q.house,R=RM[rk],h=HO[rk];if(!R)continue;const d=HOPT[rk]?.d||(h.big?6:7),sx=Math.min(1,(h.w-.5)/R.w),sz=Math.min(1,(rk==="food"?3.1:2.4)/R.d),ox=clamp(h.gx-R.ex*sx,h.x+.25-RX*sx,h.x+h.w-.25-(RX+R.w)*sx),oz=h.z-.22-R.d*sz-(rk==='food'?.7:0),a=new Float32Array(NL*4).fill(.001),c=new Float32Array(NL*3),I=new Float32Array(NL).fill(-1);
		let n=0;lights.forEach((l,i)=>{if(l.room!==rk||l.off||l.cir&&!S.cir[l.cir]||n>=NL-1)return;const e=flick(l,i,t)*(l.k===undefined?1:l.k)*1.05;a.set([l.x,l.y,l.z,l.r],n*4);c.set(l.c.map(v=>v*e),n*3);I[n++]=l.i});a.set([RX+R.w/2,3.1,R.d*.7,5.5],n*4);c.set(R.cold?[.2,.24,.27]:[.26,.21,.16],n*3);
		gl.uniform4fv(pMain.uL,a);gl.uniform3fv(pMain.uC,c);gl.uniform1fv(pMain.uLi,I);gl.uniform4fv(pMain.uPa,new Float32Array(NPS*4).fill(-1));gl.uniform3f(pMain.uLampC,0,0,0);gl.uniform4f(pMain.uOs,ox,.03,oz,1);gl.uniform3f(pMain.uSc,sx,sz,1);gl.uniform3f(pMain.uFr,h.z-d+.06,h.z-.12,h.cy);gl.uniform2f(pMain.uFx,-1e4,1e4);gl.uniform1f(pMain.uIn,1);
		gl.bindVertexArray(R.vS);gl.drawArrays(gl.TRIANGLES,0,R.cir&&!S.cir[R.cir]?R.n1:R.n);if(R.nd){gl.enable(gl.POLYGON_OFFSET_FILL);gl.bindVertexArray(R.vD);gl.drawArrays(gl.TRIANGLES,0,R.nd);gl.disable(gl.POLYGON_OFFSET_FILL)}q.in=1}
	// 楼上的窗和不能进的住宅：每扇窗后面自己的一间
	if(!ind){gl.uniform4fv(pMain.uPa,new Float32Array(NPS*4).fill(-1));gl.uniform3f(pMain.uLampC,0,0,0);gl.uniform1f(pMain.uIn,0);gl.uniform1fv(pMain.uLi,new Float32Array(NL).fill(-1));gl.bindVertexArray(CELLS.vao);for(const q of solidQ)if(q.cells)for(const m of q.cells){const on=m.on&&(!m.cir||S.cir[m.cir]),a=new Float32Array(NL*4).fill(.001),c=new Float32Array(NL*3),A=CA[m.n];let n=0;
		if(on)for(const l of m.L){const k=l[5]?.82+.18*Math.sin(t*9+m.x*7)*Math.sin(t*3.7+m.x):1;a.set(l.slice(0,4),n*4);c.set(l[4].map(v=>v*k),n++*3)}else{a.set([.2,Math.min(m.h-.2,1.7),CDEP-.1,4.6],0);c.set(MOON,0)}
		gl.uniform4fv(pMain.uL,a);gl.uniform3fv(pMain.uC,c);gl.uniform1fv(pMain.uCir,[1,on?1:0,1,1]);gl.uniform4f(pMain.uOs,m.x,m.y,m.z,1);gl.uniform3f(pMain.uSc,m.k,m.q,m.k);gl.uniform3f(pMain.uFr,m.z-.1,m.zf,m.y+m.h*m.k+.01);gl.uniform2f(pMain.uFx,m.x+m.x0*m.k-.005,m.x+m.x1*m.k+.005);gl.drawArrays(gl.TRIANGLES,m.s,m.c);gl.drawArrays(gl.TRIANGLES,A.s,A.n);if(m.lm)gl.drawArrays(gl.TRIANGLES,m.lm.s,m.lm.n)}}
	if(!ind){gl.uniform4f(pMain.uOs,0,0,0,0);common(pMain);gl.uniform1fv(pMain.uCir,[1,...['shop','flat','cold'].map(k=>S.cir[k]?1:0)]);gl.uniform1f(pMain.uIn,0)}
	if(ft.length){gl.useProgram(pFoot.p);gl.uniformMatrix4fv(pFoot.uVP,false,VP);bindT(pFoot.uNz,2,nzTex);gl.enable(gl.BLEND);gl.blendFunc(gl.DST_COLOR,gl.ZERO);gl.depthMask(false);gl.bindVertexArray(vF);gl.drawArrays(gl.TRIANGLES,0,ft.length/9);gl.disable(gl.BLEND);gl.depthMask(true)}
	// 每个人脚下一小块接触影
	const cs=[],T6=[0,1,2,0,2,3];
	for(const n of all){if(n.noShadow)continue;const y=.035+(n.y||0),kd=n.id==='d05'?.7:1,rx=(n.pose?.8:.62)*kd,rz=.34*kd;for(const i of T6){const[a,b]=[[-1,-1],[-1,1],[1,1],[1,-1]][i];cs.push(n.x+a*rx,y,n.z+.02+b*rz,a,b,0,0,.85,-1)}
	}
	if(cs.length){up(bC,cs);gl.useProgram(pCast.p);gl.uniformMatrix4fv(pCast.uVP,false,VP);bindT(pCast.uSpr,0,sprA);gl.enable(gl.BLEND);gl.blendFunc(gl.ZERO,gl.ONE_MINUS_SRC_ALPHA);gl.depthMask(false);gl.bindVertexArray(vC);gl.drawArrays(gl.TRIANGLES,0,cs.length/SHW);gl.disable(gl.BLEND);gl.depthMask(true)}
	common(pSpr);bindT(pSpr.uSpr,0,sprA);bindT(pSpr.uNor,5,sprN);gl.uniform1f(pSpr.uDbg,DBG);gl.bindVertexArray(vZ);gl.drawArrays(gl.TRIANGLES,0,spr.length/10);
	gl.enable(gl.BLEND);gl.blendFunc(gl.ONE,gl.ONE);gl.depthMask(false);gl.useProgram(pPart.p);gl.uniformMatrix4fv(pPart.uVP,false,VP);bindT(pPart.uTex,0,tex,gl.TEXTURE_2D_ARRAY);gl.bindVertexArray(vP);gl.drawArrays(gl.TRIANGLES,0,pv.length/10);gl.disable(gl.BLEND);gl.depthMask(true);
	// 景深按被挡住的人算，所以先存深度，再画变淡的楼：先只写深度，再按透明度上色，免得里外几层叠在一起
	if(gho.length){gl.bindFramebuffer(gl.READ_FRAMEBUFFER,RT.ms);gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER,RT.full.f);gl.blitFramebuffer(0,0,RT.rw,RT.rh,0,0,RT.rw,RT.rh,gl.DEPTH_BUFFER_BIT,gl.NEAREST);gl.bindFramebuffer(gl.FRAMEBUFFER,RT.ms);
		gl.useProgram(pMain.p);bindT(pMain.uTex,0,tex,gl.TEXTURE_2D_ARRAY);bindT(pMain.uMod,6,modTex);gl.depthFunc(gl.LEQUAL);{const h=toScreen(me.x,1.4,me.z);gl.uniform3f(pMain.uFoc,h[0]*RT.rw,(1-h[1])*RT.rh,RT.rh*.17/cam.k)}for(const c of[0,1]){gl.colorMask(!!c,!!c,!!c,!!c);if(c){gl.enable(gl.BLEND);gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ZERO,gl.ONE)}for(const[v,key]of[[vS,'G'],[vY,'lv'],[vD,'D']]){gl.bindVertexArray(v);if(key==='D'){gl.enable(gl.POLYGON_OFFSET_FILL);gl.polygonOffset(-1,-2)}for(const q of gho){gl.uniform1f(pMain.uGh,.16+.84*kOf(q));one(q,key)}gl.disable(gl.POLYGON_OFFSET_FILL)}}
		gl.uniform1f(pMain.uGh,1);gl.uniform4f(pMain.uSw,0,0,0,0);gl.disable(gl.BLEND);gl.depthFunc(gl.LESS)}
	gl.disable(gl.DEPTH_TEST);
	gl.bindFramebuffer(gl.READ_FRAMEBUFFER,RT.ms);gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER,RT.full.f);gl.blitFramebuffer(0,0,RT.rw,RT.rh,0,0,RT.rw,RT.rh,gl.COLOR_BUFFER_BIT|(gho.length?0:gl.DEPTH_BUFFER_BIT),gl.NEAREST);
	gl.bindVertexArray(vN);const A=RT.a,to=d=>{gl.bindFramebuffer(gl.FRAMEBUFFER,d.f);gl.viewport(0,0,d.w,d.h)},tri=()=>gl.drawArrays(gl.TRIANGLES,0,3),pass=(s,d,x,y,k)=>{to(d);gl.useProgram(pBlur.p);bindT(pBlur.uI,0,s.t);gl.uniform2f(pBlur.uD,x/d.w,y/d.h);gl.uniform1f(pBlur.uK,k);tri()};
	common(pVol);gl.uniform3fv(pVol.uC,uG);bindT(pVol.uZ,0,RT.z);gl.uniform3f(pVol.uR,1,0,0);gl.uniform3f(pVol.uU,0,cp,-spp);gl.uniform3f(pVol.uF,0,-spp,-cp);gl.uniform2f(pVol.uTan,Math.tan(f/2)*asp,Math.tan(f/2));to(A[5]);tri();pass(A[5],A[6],1,0,0);pass(A[6],A[5],0,1,0);
	gl.useProgram(pDof.p);bindT(pDof.uI,0,RT.full.t);bindT(pDof.uZ,1,RT.z);gl.uniform2f(pDof.uR,RT.rw,RT.rh);gl.uniform1f(pDof.uFocus,DIST-1);to(A[0]);tri();
	pass(RT.full,A[1],1,0,.8);pass(A[1],A[2],0,1,0);pass(A[2],A[3],1.2,0,0);pass(A[3],A[4],0,1.2,0);
	gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.viewport(0,0,RT.rw,RT.rh);gl.useProgram(pPost.p);bindT(pPost.uI,0,RT.full.t);bindT(pPost.uZ,1,RT.z);bindT(pPost.uB,2,A[2].t);bindT(pPost.uB2,3,A[4].t);bindT(pPost.uSoft,4,A[0].t);bindT(pPost.uV,5,A[5].t);gl.uniform1f(pPost.uFocus,DIST-1);gl.uniform1f(pPost.uT,t%10);gl.uniform1f(pPost.uDim,S.dim);gl.uniform1f(pPost.uWarm,ind?1:0);gl.uniform1f(pPost.uGlitch,S.glitch);tri();
}
