const $=id=>document.getElementById(id), clamp=(v,a,b)=>v<a?a:v>b?b:v, mix=(a,b,t)=>a+(b-a)*t, TAU=Math.PI*2;
const step=(a,b,x)=>{x=clamp((x-a)/(b-a),0,1);return x*x*(3-2*x)};
let seed=7; const rnd=()=>{seed=(seed*1664525+1013904223)>>>0;return seed/4294967296};
const H=(x,y,s)=>{let h=Math.imul(x,374761393)^Math.imul(y,668265263)^Math.imul(s,974711);h=Math.imul(h^(h>>>13),1274126177);return((h^(h>>>16))>>>0)/4294967296};
const vn=(x,y,p,s)=>{const i=Math.floor(x),j=Math.floor(y);let u=x-i,v=y-j;u=u*u*(3-2*u);v=v*v*(3-2*v);const w=a=>((a%p)+p)%p;
	return mix(mix(H(w(i),w(j),s),H(w(i+1),w(j),s),u),mix(H(w(i),w(j+1),s),H(w(i+1),w(j+1),s),u),v)};
const fbm=(u,v,p,s,o=5)=>{let a=.5,t=0,n=0;for(let i=0;i<o;i++){t+=a*vn(u*p,v*p,p,s+i);n+=a;a*=.55;p*=2}return t/n};
const mul=(a,b)=>{const o=new Float32Array(16);for(let c=0;c<4;c++)for(let r=0;r<4;r++){let s=0;for(let k=0;k<4;k++)s+=a[k*4+r]*b[c*4+k];o[c*4+r]=s}return o};
const persp=(f,a,n,z)=>{const t=1/Math.tan(f/2);return new Float32Array([t/a,0,0,0,0,t,0,0,0,0,(z+n)/(n-z),-1,0,0,2*z*n/(n-z),0])};
const ortho=(w,h,n,f)=>new Float32Array([1/w,0,0,0,0,1/h,0,0,0,0,-2/(f-n),0,0,0,-(f+n)/(f-n),1]);
const look=(e,t,u)=>{const N=v=>{const l=Math.hypot(...v)||1;return v.map(q=>q/l)},X=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]],D=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
	const z=N(e.map((v,i)=>v-t[i])),x=N(X(u,z)),y=X(z,x);return new Float32Array([x[0],y[0],z[0],0,x[1],y[1],z[1],0,x[2],y[2],z[2],0,-D(x,e),-D(y,e),-D(z,e),1])};

const gl=$('gl').getContext('webgl2',{antialias:false,alpha:false,powerPreference:'high-performance'});
if(!gl){$('err').style.display='grid';$('err').textContent='这个浏览器不支持 WebGL2，无法运行。';throw Error('no webgl2')}
const HDR=!!gl.getExtension('EXT_color_buffer_float'), ANI=gl.getExtension('EXT_texture_filter_anisotropic');

