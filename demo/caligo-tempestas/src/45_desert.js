// The highway in the desert: a battery being set up beside it, and the end of it.
// What happens is written in 44b_desert_story.js, on one clock; here is the ground it
// happens on, what the rounds do to it, and the list of shots that the film is cut from.
REGISTRY.desert = async function(T, {renderer, sfx, begin, part}) {
  const {makeRng} = REGISTRY.helpers, rng = makeRng(1991);
  const V = (x, y, z) => new T.Vector3(x, y, z), ease = u => u * u * (3 - 2 * u), hold = (u, a = 0, b = 1) => Math.min(b, Math.max(a, u));
  const scene = new T.Scene(), mix = (a, b, u) => a + (b - a) * u, camera = new T.PerspectiveCamera(.516, 4 / 3, 900, 1800);
  const shape = () => renderer.domElement.width / renderer.domElement.height;

  // ---- the ground ---------------------------------------------------------
  await begin('ground');
  const {size: N, west: WEST, north: NORTH, data} = REGISTRY.desertData.ground;
  const packed = new Uint8Array(await new Response(new Blob([Uint8Array.from(atob(data), c => c.charCodeAt(0))]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer());
  const high = new Float32Array(N * N);
  for (let j = 0, i = 0; j < N; j++) for (let k = 0, last = 0; k < N; k++, i++) { last = last + (packed[i] | packed[N * N + i] << 8) << 16 >> 16; high[i] = last / 1000; }
  // Past the ground the engine laid out the plain rolls on, and far off hills stand up.
  const dot = (i, j) => { const a = Math.sin(i * 127.1 + j * 311.7) * 43758.5453; return a - Math.floor(a); };
  const lump = (x, z) => { const i = Math.floor(x), j = Math.floor(z), a = ease(x - i), b = ease(z - j); return (dot(i, j) * (1 - a) + dot(i + 1, j) * a) * (1 - b) + (dot(i, j + 1) * (1 - a) + dot(i + 1, j + 1) * a) * b; };
  // The banks: heaped by a shovel in front and trodden behind, no two places of them as high.
  for (const [a, b, z] of REGISTRY.desertBanks) for (let j = Math.floor(z - 4 - NORTH); j < z + 6 - NORTH; j++) for (let i = Math.floor(a - 4 - WEST); i < b + 4 - WEST; i++) {
    const x = i + WEST, along = Math.max(0, Math.abs(x - (a + b) / 2) - (b - a) / 2 + .6), over = j + NORTH - z - .75 - .5 * (lump(x * .4 + a, 3) - .5);
    high[j * N + i] += (.80 + .45 * lump(x * .7 + b, z)) * Math.exp(-((along / 1.3) ** 2)) * Math.exp(-((over / (over > 0 ? 1.7 : .95)) ** 2));
  }
  // The same in an arc, before the flak and by the first gun: [x, z, how far off, from, to].
  for (const [cx, cz, r, from, to] of [[150, -90, 7, -.9, 1.5], [9.6, -15.2, 5.2, -1.9, -.4]]) for (let j = Math.floor(cz - 12 - NORTH); j < cz + 12 - NORTH; j++) for (let i = Math.floor(cx - 12 - WEST); i < cx + 12 - WEST; i++) {
    const x = i + WEST - cx, z = j + NORTH - cz, d = Math.hypot(x, z), a = Math.atan2(x, z), along = Math.max(0, from - a, a - to) * r;
    high[j * N + i] += (.62 + .4 * lump(i * .6, j * .6)) * Math.exp(-((along / 1.3) ** 2)) * Math.exp(-(((d - r) / 1.25) ** 2));
  }
  function plain_(x, z) {
    const off = hold((Math.abs(z - 2.5) - 18) / 120), far = Math.hypot(x - 70, z);
    let y = -.24 + off * (3.4 * lump(x / 130, z / 95) + 1.1 * lump(x / 37 + 9, z / 31) - 2);
    const rise = ease(hold(z > 0 ? (far - 3400) / 2600 : (far - 500) / 2400)) * (z > 0 ? .3 : 1) * hold((Math.abs(z) - 250) / 900);
    if (rise > 0) { let h = 0, a = 1; for (const w of [1150, 520, 240, 110]) { h += a * (1 - Math.abs(2 * lump(x / w + w, z / w) - 1)) ** 1.6; a *= .47; } y += rise * 250 * Math.max(0, h - .55); }
    return y;
  }
  function terrain(x, z) {
    const out = Math.max(WEST - x, x - WEST - N + 1, NORTH - z, z - NORTH - N + 1);
    if (out > 100) return plain_(x, z);
    const y = inner(x, z); return out <= 0 ? y : y + (plain_(x, z) - y) * ease(out / 100);
  }
  // The bowl of a crater, seen from its middle: `q` its distance in widths. Where two meet each has what is nearer to it.
  const bowl_ = q => q < 1 ? -.43 * (1 - q * q) ** .85 + .15 * q ** 5 : .15 * (1 - hold((q - 1) / .62)) ** 1.7;
  // Few rounds come straight down. `w` of a pit tells the way it was dug: tens for how aslant (0 to 9),
  // the rest the heading. The bowl is long that way, narrow where the round came in and wide where it
  // burst: a ramp down behind, the deepest place and the high steep lip ahead.
  const tilted = (dx, dz, s) => Math.floor(hold(s) * 9.9) * 10 + (Math.atan2(dz, dx) + 6.28319) % 6.28319;
  function skew(dx, dz, m) {
    const n = Math.floor(m.w / 10), s = n / 10, t = m.w - n * 10, c = Math.cos(t), d = Math.sin(t), a = (dx * c + dz * d) / (m.z * (1 + .45 * s)), b = (dz * c - dx * d) / (m.z * (1 - .12 * s + .18 * s * hold(a, -1.5, 1.5)));
    skew.s = s; skew.a = a; skew.b = b; return Math.hypot(a, b);
  }
  const SKEW = `vec2 skew(vec2 d,vec4 m){float n=floor(m.w*.1+.0005),s=n*.1,t=m.w-n*10.,c=cos(t),e=sin(t),a=dot(d,vec2(c,e))/(m.z*(1.+.45*s)),b=(d.y*c-d.x*e)/(m.z*(1.-.12*s+.18*s*clamp(a,-1.5,1.5)));return vec2(length(vec2(a,b)),s*dot(normalize(d+.0001),vec2(c,e)));}`;
  // Its rim is ragged, each in its own way; the clods in it lie where they lie, whichever bowl they belong to.
  function pit(x, z) {
    let sum = 0, all_ = 0, least = 9; for (const m of pits) {
      if (!m.z) continue; const dx = x - m.x, dz = z - m.y, far = skew(dx, dz, m), {s, a: ahead, b: side} = skew; if (far > 1.62) continue;
      const a = Math.atan2(dx, dz), k = m.x * 1.7 + m.y, rag = .11 * Math.sin(a * 2 + k * 3) + .10 * Math.sin(a * 3 + k) + .07 * Math.sin(a * 7 + 2 * k) + .035 * Math.sin(a * 13 + 5 * k), q = far / (1 + rag * hold(1.62 - far)), w = Math.exp(-14 * far); const turn = hold(ahead, -1, 1); sum += w * m.z * (bowl_(q) * (1 + (q < 1 ? .62 : .95) * s * turn) - .13 * s * Math.exp(-((side / .24) ** 2)) * ease(hold((-.55 - ahead) / .3)) * (1 - ease(hold((-1.15 - ahead) / .45)))); all_ += w; least = Math.min(least, far);
    }
    return all_ ? sum / all_ + .16 * (lump(x * 2.3, z * 2.3) + .5 * lump(x * 5.1, z * 5.1) - .75) * hold((1.62 - least) * 1.5) : 0;
  }
  const ground = (x, z) => terrain(x, z) + pit(x, z);
  function inner(x, z) {
    const u = hold(x - WEST, 0, N - 1.001), w = hold(z - NORTH, 0, N - 1.001), i = Math.floor(u), j = Math.floor(w), a = u - i, b = w - j, k = j * N + i;
    return (high[k] * (1 - a) + high[k + 1] * a) * (1 - b) + (high[k + N] * (1 - a) + high[k + N + 1] * a) * b;
  }
  // Where the ground lies, for what is worked out on the card.
  const heights = new T.DataTexture(Uint16Array.from(high, y => T.DataUtils.toHalfFloat(y)), N, N, T.RedFormat, T.HalfFloatType), box = V(WEST, NORTH, N); heights.minFilter = heights.magFilter = T.LinearFilter; heights.needsUpdate = true;
  const marks = Array.from({length: 24}, () => new T.Vector4(0, 0, 0, 0)); let marked = 0;
  function scorch(p, r) { marks[marked++ % 24].set(p.x, p.z, r, 1); }
  // Craters: the ground is cut away there and a bowl set in: [x, z, how wide].
  const pits = Array.from({length: 20}, () => new T.Vector4(0, 0, 0, 0)), bowls = []; let pitted = 0;
  const onRoad = z => z > 2.6 && z < 14.2 || z > -9.2 && z < -.6;
  await begin('kit');
  const kit = await REGISTRY.desertKit(T);
  // Sand blown across the carriageway lies in tongues a hand deep. What drives through presses two
  // tracks into it, heaps it up beside them and leaves the print of its tread: `fronts` is how far
  // west each lorry has come, `loads` how much each gun on its wheels adds.
  const fronts = {value: [900, 900, 900, 900, 900]};
  const BED = `uniform float fronts[5];
      float tongue(vec2 q){float s=smoothstep(.47,.66,gf(astray(q)*vec2(.12,.17)+40.)+.16*smoothstep(1.9,0.,min(abs(q.y+9.2),abs(q.y+.6))));return .085*s*(.86+.14*sin(q.x*9.+q.y*2.+4.*gn(q*.8)));}
      float bed(vec2 q){float h=tongue(q),n=0.,side=q.y+5.+.05*sin(q.x*.21);for(int i=0;i<5;i++)n+=smoothstep(0.,.35,q.x-fronts[i]);
        float w=abs(abs(side)-1.27),on=min(1.,n),deep=smoothstep(.235,.175,w),lug=abs(fract((q.x+(side>0.?1.:-1.)*sign(abs(side)-1.27)*w*.9)*5.6)-.5);
        float pressed=min(h,.010+.012/(1.+n))+.011*smoothstep(.10,.20,lug)*smoothstep(.004,.02,h);
        h+=on*h*.62*exp(-pow((w-.29)/.075,2.))*(.7+.6*gn(q*vec2(5.,9.)));return mix(h,pressed,deep*on);}`;
  const lie = (bowl, blown) => { const sand = new T.MeshStandardMaterial({roughness: 1, metalness: 0}); sand.onBeforeCompile = s => {
    kit.sunned(s); s.uniforms.marks = {value: marks}; s.uniforms.pits = {value: pits}; s.uniforms.fronts = fronts;
    const NOISE = `float gh(vec2 p){p=fract(p*vec2(.1031,.1030)+.07);p+=dot(p,p.yx+33.33);return fract((p.x+p.y)*p.x);}
      float gn(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);return mix(mix(gh(i),gh(i+vec2(1,0)),f.x),mix(gh(i+vec2(0,1)),gh(i+vec2(1,1)),f.x),f.y);}
      float gf(vec2 p){return .5*gn(p)+.27*gn(p*2.1+7.)+.15*gn(p*4.3+3.)+.08*gn(p*9.1);}
      // Pushed about before it is looked up, so that no patch has a straight edge or lies along an axis.
      vec2 astray(vec2 q){return q+7.*(vec2(gn(q*.05),gn(q*.05+17.))-.5)+1.8*(vec2(gn(q*.23+5.),gn(q*.23+31.))-.5);}`;
    s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vAt;' + (bowl ? 'attribute float own;varying float vOwn;' : '') + (blown ? NOISE + BED : '')).replace('#include <begin_vertex>', '#include <begin_vertex>\nvAt=(modelMatrix*vec4(position,1.)).xyz;' + (bowl ? 'vOwn=own;' : '') + (blown ? 'transformed.y+=bed(vAt.xz)-.004;vAt.y=.05;' : ''));
    s.fragmentShader = s.fragmentShader.replace('#include <common>', `#include <common>
      varying vec3 vAt;uniform vec4 marks[24],pits[20];float rise=0.;${SKEW}${bowl ? 'varying float vOwn;' : ''}
      ${NOISE}${blown ? BED : ''}
      // Where the gun was towed off the road, and round it: [x, z] of two tracks, how deep they are.
      float track(vec2 q){float k=clamp((-9.-q.y)/76.,0.,1.),x=mix(176.,151.5,k*k*(3.-2.*k)),on=smoothstep(-15.,-19.,q.y)*smoothstep(-91.,-86.,q.y);return on*max(smoothstep(.17,.11,abs(abs(q.x-x)-1.0)),.75*smoothstep(.2,.13,abs(abs(q.x-x-.35)-1.27)));}
      float heaped(vec2 q){float k=clamp((-9.-q.y)/76.,0.,1.),x=mix(176.,151.5,k*k*(3.-2.*k)),on=smoothstep(-15.,-19.,q.y)*smoothstep(-91.,-86.,q.y);return on*exp(-pow((abs(abs(q.x-x-.2)-1.14)-.33)/.09,2.));}
      float band(float z,float a,float b,float s){return smoothstep(a-s,a+s,z)*(1.-smoothstep(b-s,b+s,z));}`)
      .replace('#include <map_fragment>', `
      vec2 q=vAt.xz;float dug=0.,lip=0.,soot=0.,ash=0.;float foot=length(fwidth(q));${bowl ? 'float mine=9.;for(int i=0;i<20;i++)if(abs(float(i)-vOwn)<.5)mine=skew(q-pits[i].xy,pits[i]).x;' : ''}
      for(int i=0;i<20;i++){vec4 m=pits[i];if(m.z<=0.)continue;vec2 sk=skew(q-m.xy,m);float r=sk.x;${bowl ? 'if(r<mine-.004&&abs(float(i)-vOwn)>.5&&r<1.62)discard;' : 'if(r<1.62)discard;'}float rag=.16*(gn(q*2.3+m.x)-.5)+.10*(gn(q*7.+m.y)-.5);dug=max(dug,1.-smoothstep(.92,1.06,r+rag));lip=max(lip,1.-smoothstep(1.1,3.4,r*(1.-.42*sk.y)+2.*rag+.8*gn(normalize(q-m.xy+.001)*5.+m.x)));
        // Burnt black in the middle; from there the soot is thrown out in tongues, far to one side and
        // hardly at all to another, broken up by the clods it went over, and in spots beyond them.
        if(r<7.){vec2 d=normalize(q-m.xy+.001);float a=gn(d*2.1+m.xy*.7),b=gn(d*7.+m.yx),e=gn(d*19.+m.xy),reach=(1.3+3.2*a*a+1.5*b*b*b+.5*e)*(1.+.75*sk.y);
          float tongue_=(1.-smoothstep(.2,1.,r/reach))*mix(1.,smoothstep(.22,.62,.5*b+.35*e+.25*gn(q*4.+m.x)),smoothstep(.7,1.3,r));
          float pan=1.-smoothstep(.50,.98,r+.30*(gn(q*1.9+m.y)-.5)+.14*(gn(q*6.)-.5)),spots=.8*smoothstep(.54,.86,.62*gn(d*9.+vec2(r*1.1,-r*.8)+m.x)+.38*gn(q*8.+m.y))*(1.-smoothstep(1.6,4.8,r*(1.-.4*sk.y)+1.5*a));
          soot=max(soot,max(pan,max(tongue_*.86,spots*.75)));ash=max(ash,pan*smoothstep(.62,.8,gn(q*3.7+m.y))*.5);}}
      ${bowl ? 'q+=vAt.y*vec2(.9,.7);' : ''}float far=smoothstep(120.,900.,length(q-vec2(75.,-60.)));
      vec2 w=astray(q);float drift=gf(w*.115),patch_=gf(w*.031+11.),fine=gf(mat2(.8,.6,-.6,.8)*q*1.4),grit=gn(q*7.);
      vec3 pale=vec3(.62,.545,.42),dun=vec3(.36,.305,.225),dark=vec3(.17,.145,.11);
      vec3 c=mix(pale,dun,smoothstep(.42,.72,drift*.62+patch_*.5+.12*(fine-.5)));
      c=mix(c,dark,.36*smoothstep(.50,.80,gf(w*.27+31.)*.7+fine*.3));
      c*=.9+.2*fine;c*=.93+.14*grit;
      // Churned earth before the road and round the pits, darker where it is fresh.
      float torn=band(q.y,17.5,40.,2.)*smoothstep(.4,.62,gf(w*.21+5.));
      c=mix(c,mix(dark,pale,smoothstep(.2,.8,fine)),torn*.5);
      float heap=smoothstep(.25,.95,vAt.y);c=mix(c,mix(dark,dun,fine)*.9,heap*.72*(1.-far));
      // Where one lorry or another once went off to the pits, each its own way.
      for(int i=0;i<4;i++){float k=float(i),t_=(-14.-q.y)/100.,X=8.+k*31.+34.*sin(k*2.7+t_*(2.2+.5*k))*t_+3.*sin(q.y*.09+k);c*=1.-.17*smoothstep(.24,.12,abs(abs(q.x-X)-.95))*step(0.,t_)*step(t_,1.1)*smoothstep(.25,.6,gn(q*.35+k*9.));}
      // Two carriageways and the strip between them.
      float way=${blown ? '0.' : 'max(band(q.y,2.6,14.2,.15),band(q.y,-9.2,-.6,.15))'};
      ${blown ? `float deep_=bed(q);if(deep_<.0055+.012*gn(q*23.))discard;rise=deep_;c=mix(vec3(.57,.49,.36),vec3(.47,.39,.275),smoothstep(.35,.7,fine))*(.9+.2*grit);c*=.74+.26*smoothstep(.012,.05,deep_);` : `float cut_=track(q);rise=-.05*cut_*(1.-.3*step(.5,fract(q.y*5.6)))+.035*heaped(q)*(.6+.8*gn(q*7.));c*=1.-.16*cut_;`}
      vec3 tar=vec3(.155,.152,.148)*(.80+.28*gf(w*.35)+.16*fine)*(.94+.12*grit)+.03*smoothstep(.5,.8,gf(w*.1+3.));
      // Mended in squares, no two alike; here and there a crack across it.
      {vec2 g=vec2(floor(q.x/19.),q.y>0.?floor((q.y-2.6)/3.8):9.+floor((q.y+9.2)/4.2));float h=gh(g+3.),a=gh(g+11.),b=gh(g+27.);vec2 at_=vec2((g.x+.25+.5*a)*19.,q.y>0.?2.6+3.8*(g.y+.3+.4*b):-9.2+4.2*(g.y-9.+.3+.4*b)),d=abs(q-at_)-vec2(.8+2.6*a,.5+.9*b);float in_=max(d.x,d.y);
        if(h>.62){tar*=1.-.22*smoothstep(.03,-.03,in_);tar*=1.-.35*smoothstep(.07,.02,abs(in_))*(1.-smoothstep(.05,.3,foot));}
        float crack=abs(q.x-(g.x+.5)*19.-1.1*(gn(vec2(q.y*.8,g.x*7.))-.5)-.25*(gn(vec2(q.y*4.,g.x))-.5));tar*=1.-.45*smoothstep(.035,.008,crack)*(1.-smoothstep(.02,.12,foot))*step(.35,gh(vec2(g.x,5.)));}
      // Sand lies on it in films, thicker towards the edges, thin where wheels pass.
      {float edge=q.y>0.?min(q.y-2.6,14.2-q.y):min(q.y+9.2,-.6-q.y),lane=q.y>0.?abs(abs(q.y-8.4)-2.7):abs(q.y+4.9),film=smoothstep(.44,.72,gf(w*.17+19.)+.24*smoothstep(1.8,.1,edge)-.07*smoothstep(.45,.1,abs(lane-.95)));tar=mix(tar,pale*.86,film*(.42+.2*fine));}
      float paint=max(band(q.y,3.1,3.25,.03),max(band(q.y,13.6,13.75,.03),max(band(q.y,-8.75,-8.6,.03),band(q.y,-1.2,-1.05,.03))));
      paint=max(paint,step(fract(q.x/12.),.33)*max(band(q.y,8.35,8.5,.03),band(q.y,-4.95,-4.8,.03)));
      tar=mix(tar,vec3(.5),paint*.6);c=mix(c,tar,way*(1.-dug));
      // Dug out: damp and dark below, thrown out in rays round about.
      c=mix(c,mix(vec3(.20,.155,.105),vec3(.44,.36,.255),smoothstep(.3,.7,fine))*(.8+.4*grit),max(dug,lip*.75*smoothstep(.25,.6,gn(q*3.1)*.6+lip*.5)));
      c=mix(c,mix(vec3(.016,.014,.013),vec3(.10,.095,.09),ash),soot*(.90+.08*gn(q*11.)));
      for(int i=0;i<24;i++){vec4 m=marks[i];if(m.w<.5)continue;vec2 d=q-m.xy;float r=length(d)/m.z*(1.+.5*(gn(d*1.7+m.x)-.5));c=mix(c,vec3(.05,.047,.043),.82*(1.-smoothstep(.35,1.,r)));}
      c=mix(c,vec3(.04,.035,.028),band(q.y+1.2*sin(q.x*.09)+.7*sin(q.x*.31),-94.5,-87.5,.7)*smoothstep(.02,.3,gn(q*vec2(.16,.5)+2.))*smoothstep(96.,120.,q.x)*.85);
      c=mix(c,vec3(.10,.088,.07),band(q.y+1.5*sin(q.x*.05+1.),-72.,-70.,.5)*smoothstep(.4,.6,gn(q*vec2(.05,.5)+8.))*smoothstep(96.,120.,q.x)*.7);
      vec3 open_=mix(vec3(.56,.49,.38),vec3(.33,.285,.21),smoothstep(.32,.68,gf(w*.016)));
      open_=mix(open_,vec3(.15,.135,.10),.7*smoothstep(.72,.8,gn(q*.16))*smoothstep(.45,.65,gn(q*.013+4.)));
      c=mix(c,open_,far*.8);
      float hill=smoothstep(12.,60.,vAt.y);c=mix(c,mix(vec3(.30,.25,.19),vec3(.19,.16,.13),gf(q*.012+vAt.y*.02)),hill);
      // Close by: pebbles, and ripples across the wind.
      float close=1.-smoothstep(9.,34.,length(cameraPosition-vAt));close*=1.-smoothstep(.008,.04,foot);if(close>0.){float g=gn(q*34.),k=gn(q*13.+4.);c*=1.+close*(.30*(g-.5)+.22*(k-.5));c=mix(c,vec3(.24,.21,.17),close*(1.-way)*smoothstep(.78,.92,gn(q*9.+31.))*.5);c*=1.+close*(1.-way)*.06*sin(q.x*17.+3.*gn(q*1.7)+q.y*5.);
        rise+=close*mix(.006*sin(q.x*17.+3.*gn(q*1.7)+q.y*5.)*(1.-way)+.012*gn(q*13.+4.)*(1.-way)+.004*gn(q*34.),.0016*gn(q*55.),way);}
      diffuseColor.rgb*=c;`)
      // What is burnt gives nothing back.
      .replace('#include <opaque_fragment>', 'outgoingLight*=1.-.72*soot*(1.-.6*ash);\n#include <opaque_fragment>')
      // The relief of all that, from how fast it rises from one dot to the next.
      .replace('#include <normal_fragment_maps>', `{vec3 X=dFdx(-vViewPosition),Y=dFdy(-vViewPosition),A=cross(Y,normal),B=cross(normal,X);float D=dot(X,A)*faceDirection;
        vec2 e=vec2(dFdx(rise),dFdy(rise));vec3 g=sign(D)*(e.x*A+e.y*B);float most=.8*abs(D),l=length(g);if(l>most)g*=most/l;normal=normalize(abs(D)*normal-g);}`);
  }; sand.customProgramCacheKey = () => 'sand' + +!!bowl + +!!blown; return sand; };
  const sand = lie(false), dirt = lie(true);
  {
    const g = new T.PlaneGeometry(196, 9.4, 1300, 94).rotateX(-Math.PI / 2).translate(82, 0, -4.9), p = g.attributes.position; for (let i = 0; i < p.count; i++) p.setY(i, ground(p.getX(i), p.getZ(i)));
    const m = new T.Mesh(g, lie(false, true)); m.receiveShadow = true; m.name = 'blown sand'; scene.add(m);
  }
  function crater(x, z, r, way = null, slant = 0) {
    const rays = r > 2 ? 72 : 48, rings = r > 2 ? 26 : 18, p = [], f = [], i_ = pitted++ % pits.length; pits[i_].set(x, z, r, way ? tilted(way.x, way.z, slant) : tilted(rng() - .5, rng() - .5, .2)); const mine_ = pits[i_], n_ = Math.floor(mine_.w / 10) / 10, t_ = mine_.w % 10; if (bowls[i_]) { scene.remove(bowls[i_]); bowls[i_].geometry.dispose(); }
    for (let i = 0; i <= rings; i++) for (let j = 0; j < rays; j++) {
      const a = j / rays * 6.28319, u = i / rings * 1.7, along = Math.sin(a) * u, over = Math.cos(a) * u * r * (1 - .12 * n_ + .18 * n_ * hold(along, -1.5, 1.5)), on = along * r * (1 + .45 * n_), X = x + on * Math.cos(t_) - over * Math.sin(t_), Z = z + on * Math.sin(t_) + over * Math.cos(t_); p.push(X, ground(X, Z) + (i === rings ? .015 : 0), Z);
      if (i) { const c = (i - 1) * rays, o = (j + 1) % rays, e = i * rays; f.push(c + j, e + j, c + o, c + o, e + j, e + o); }
    }
    // One dug into the edge of another: the other gives way to it.
    bowls.forEach((b, n) => { if (!b || n === i_ || Math.hypot(pits[n].x - x, pits[n].y - z) > 2.6 * (pits[n].z + r)) return; const q = b.geometry.attributes.position; for (let i = 0; i < q.count; i++) q.setY(i, ground(q.getX(i), q.getZ(i))); q.needsUpdate = true; b.geometry.computeVertexNormals(); });
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(p, 3)); g.setAttribute('own', new T.BufferAttribute(new Float32Array(p.length / 3).fill(i_), 1)); g.setIndex(f); g.computeVertexNormals();
    const m = bowls[i_] = new T.Mesh(g, dirt); m.receiveShadow = m.castShadow = true; m.name = 'crater'; scene.add(m);
    // What was strewn there is gone with the ground it lay on.
    for (const o of strewn) { let any = false; for (let i = 0; i < o.count; i++) { o.getMatrixAt(i, turn_); const [a, b, c, d] = [turn_.elements[12], turn_.elements[14], turn_.elements[0], turn_.elements[8]]; if (skew(a + 1.4 * +(o.name === 'rails') - x, b - z, mine_) > 1.12 || !c && !d) continue; lost_.push([o, i, turn_.clone()]); turn_.makeScale(0, 0, 0); turn_.setPosition(a, -9, b); o.setMatrixAt(i, turn_); any = true; } if (any) o.instanceMatrix.needsUpdate = true; }
  }
  const strewn = [], lost_ = [], turn_ = new T.Matrix4(), strew = (...a) => { const g = kit.strew(...a); g.traverse(o => { if (o.isInstancedMesh) { strewn.push(o); if (a[0] === 'rail') o.name = 'rails'; } }); return g; };
  const plain = new T.PlaneGeometry(N - 1, N - 1, N - 1, N - 1).rotateX(-Math.PI / 2);
  plain.translate(WEST + (N - 1) / 2, 0, NORTH + (N - 1) / 2);
  { const p = plain.attributes.position; for (let i = 0; i < p.count; i++) p.setY(i, high[i]); plain.computeVertexNormals(); }
  const near = new T.Mesh(plain, sand); near.receiveShadow = true; near.name = 'desert'; scene.add(near);
  // The plain about it: a net whose meshes widen outwards, with a hole where the other lies.
  const beyond = (() => {
    const lines = (lo, hi) => { const a = [], n = 40; for (let i = 0; i <= n; i++) a.push(lo + 4 + (hi - lo - 8) * i / n); let w = 6, l = lo + 4, h = hi - 4; while (h < 36000) { l -= w; h += w; a.unshift(l); a.push(h); w = h < 7000 ? Math.min(260, w * 1.085) : w * 1.3; } return a; };
    const xs = lines(WEST, WEST + N - 1), zs = lines(NORTH, NORTH + N - 1), p = new Float32Array(xs.length * zs.length * 3), f = [], g = new T.BufferGeometry(), L = xs.length;
    const within = (x, z) => x > WEST + 3 && x < WEST + N - 4 && z > NORTH + 3 && z < NORTH + N - 4;
    zs.forEach((z, j) => xs.forEach((x, i) => p.set([x, ground(x, z) - (within(x, z) ? .25 : 0), z], (j * L + i) * 3)));
    for (let j = 0; j + 1 < zs.length; j++) for (let i = 0; i + 1 < L; i++) { if (within(xs[i], zs[j]) && within(xs[i + 1], zs[j + 1])) continue; const a = j * L + i; f.push(a, a + L, a + 1, a + 1, a + L, a + L + 1); }
    g.setAttribute('position', new T.BufferAttribute(p, 3)); g.setIndex(f); g.computeVertexNormals();
    return new T.Mesh(g, sand);
  })();
  beyond.name = 'plain'; beyond.receiveShadow = true; scene.add(beyond);
  const dome = new T.Mesh(new T.SphereGeometry(6000, 32, 16), new T.ShaderMaterial({side: T.BackSide, depthWrite: false, fog: false,
    vertexShader: 'varying vec3 w;void main(){w=position;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}',
    uniforms: {sun: {value: new T.Vector3(-.62, .40, -.66).normalize()}},
    fragmentShader: `varying vec3 w;uniform vec3 sun;void main(){vec3 d=normalize(w);float h=d.y,s=max(0.,dot(d,sun));
      vec3 c=mix(vec3(.86,.735,.57),vec3(.36,.47,.60),smoothstep(-.02,.5,h));c+=vec3(.55,.36,.17)*pow(s,7.)*.55+vec3(1.,.8,.5)*pow(s,60.)*.6+vec3(9.,7.,4.6)*smoothstep(.99955,.9998,s);gl_FragColor=vec4(c,1.);}`}));
  dome.name = 'sky'; dome.renderOrder = -1; scene.add(dome);

  const sky = new T.HemisphereLight(0xdfe6f0, 0xd6bd90, 1.35), sun = new T.DirectionalLight(0xfff1d8, 2.5), wideSun = new T.DirectionalLight(0xffffff, 0);
  for (const s of [sun, wideSun]) { s.castShadow = true; s.shadow.mapSize.set(2048, 2048); s.shadow.bias = -.0004; s.shadow.normalBias = .03; scene.add(s, s.target); }
  wideSun.shadow.autoUpdate = false; scene.add(sky);
  const flash = new T.PointLight(0xffc27a, 0, 60, 1.5); scene.add(flash);

  // ---- what stands on it --------------------------------------------------
  const ROAD = -5, at = (o, x, z, turn, y = ground(x, z)) => { o.position.set(x, y, z); o.rotation.y = turn; scene.add(o); return o; };
  // Canvas come loose from its bows: from `front` forwards it hangs lower and lower.
  function slack(lorry, front, fall, seed) {
    const r = makeRng(seed), k = [r() * 9, r() * 9];
    lorry.userData.rig.tilt.traverse(o => {
      if (!o.isMesh) return;
      const g = o.geometry = (o.userData.whole ??= o.geometry).clone(), p = g.attributes.position;
      for (let i = 0; i < p.count; i++) {
        const x = p.getX(i), y = p.getY(i), z = p.getZ(i), u = hold((z - front) / (.6 - front)), top = hold((y - 1.96) / 1.3);
        const sag = fall * ease(hold(u * 1.6)) * (.8 + .2 * Math.sin(z * 5 + k[0]) * Math.cos(x * 3 + k[1]));
        p.setXYZ(i, x * (1 - .06 * sag * top), y - top * sag * 1.18 + .05 * top * sag * Math.sin(z * 9 + x * 4 + k[1]), z - .25 * sag * top);
      }
      g.computeVertexNormals();
    });
  }
  const lorries = [0, 27, 56, 83, 113].map(x => at(kit.make('lorry'), x, ROAD, -Math.PI / 2));
  slack(lorries[0], -2.1, 1, 3); slack(lorries[2], -1.7, .74, 8); slack(lorries[1], -.9, .35, 4);
  const guns = [7.9, 63.9].map(x => { const g = at(kit.make('howitzer'), x, ROAD, Math.PI / 2); g.userData.rig.gun.rotation.x = -.26; return g; });
  // The wheels hang on two arms with a hinge ahead of the axle, under the shield: swung up by SWUNG they
  // stand clear above the legs. What was stub axle on the carriage goes with the arms.
  const HINGE = V(0, .90, .30), AXLE = V(0, .66, -.12), SWUNG = 1.04;
  for (const g of guns) {
    const {rig} = g.userData, arms = rig.arms = new T.Group(); arms.position.copy(HINGE); rig.top.add(arms); rig.top.updateWorldMatrix(true, true); let coat = null;
    const inv = rig.top.matrixWorld.clone().invert(), at_ = V(0, 0, 0);
    for (const o of rig.top.children.filter(o => o.isMesh)) {
      const to = inv.clone().multiply(o.matrixWorld), G = o.geometry.index ? o.geometry.toNonIndexed() : o.geometry, P = G.attributes.position, uv = G.attributes.uv, keep = [], moved = []; let most = 0;
      for (let i = 0; i < P.count; i += 3) {
        let stub = true, tall = []; for (let j = 0; j < 3; j++) { at_.fromBufferAttribute(P, i + j).applyMatrix4(to); if (Math.abs(at_.x) < .55 || at_.y > .84 || at_.z > 0 || at_.z < -.2) stub = false; tall.push(at_.clone()); }
        (stub ? moved : keep).push(i, i + 1, i + 2);
        const area = tall[1].clone().sub(tall[0]).cross(tall[2].clone().sub(tall[0])).length(); if (uv && area > most && Math.abs(tall[0].x) > .3 && tall[0].z > .3) { most = area; coat = {m: o.material, uv: [0, 1, 2].map(j => [uv.getX(i + j), uv.getY(i + j)]), extra: G, i}; }
      }
      const cut = list => { const q = new T.BufferGeometry(); for (const [n, a] of Object.entries(G.attributes)) { const v = new a.array.constructor(list.length * a.itemSize); list.forEach((i, j) => { for (let c = 0; c < a.itemSize; c++) v[j * a.itemSize + c] = a.array[i * a.itemSize + c]; }); q.setAttribute(n, new T.BufferAttribute(v, a.itemSize, a.normalized)); } return q; };
      if (!moved.length) continue; o.geometry = cut(keep); const s = new T.Mesh(cut(moved), o.material); s.castShadow = s.receiveShadow = true; s.applyMatrix4(to); s.position.sub(HINGE); arms.add(s);
    }
    // Each arm: a box of plate, deep at the hinge and slim at the axle, the hinge pin through its head.
    for (const side of [-1, 1]) {
      const p = [], u = [], n = [], ring = [[.075, .035], [.075, .035], [.06, .03], [.045, .028]], d = AXLE.clone().sub(HINGE), len = d.length(), way = d.clone().normalize(), up = V(0, way.z, -way.y), X = side * .62, [A, B, C] = coat.uv;
      const pt = (i, c) => { const [h, w] = ring[i], f = [-.06, .10, .6 * len, len + .05][i], [sx, sy] = [[-1, -1], [1, -1], [1, 1], [-1, 1]][c % 4]; return V(X + sx * w, 0, 0).addScaledVector(way, f).addScaledVector(up, sy * h); };
      const face = (...q) => { const m = q[1].clone().sub(q[0]).cross(q[2].clone().sub(q[0])).normalize(); for (const v of [q[0], q[1], q[2], q[0], q[2], q[3]]) { p.push(v.x, v.y, v.z); n.push(m.x, m.y, m.z); const a = .1 + .7 * hold(v.dot(way) / len) , b = .1 + .1 * hold((v.dot(up) + .08) / .16); u.push(A[0] + (B[0] - A[0]) * a + (C[0] - A[0]) * b, A[1] + (B[1] - A[1]) * a + (C[1] - A[1]) * b); } };
      for (let i = 0; i < 3; i++) for (let c = 0; c < 4; c++) face(pt(i, c), pt(i, c + 1), pt(i + 1, c + 1), pt(i + 1, c));
      face(pt(0, 3), pt(0, 2), pt(0, 1), pt(0, 0)); face(pt(3, 0), pt(3, 1), pt(3, 2), pt(3, 3));
      const pin = r => Array.from({length: 13}, (_, i) => [r * Math.sin(i / 12 * 6.2832), r * Math.cos(i / 12 * 6.2832)]);
      const o_ = pin(.05); for (let i = 0; i < 12; i++) { const [a, b] = [o_[i], o_[i + 1]], q = (x, [y, z]) => V(x, y, z), l = side * .30, r = X + side * .05, [x0, x1] = l < r ? [l, r] : [r, l]; face(q(x0, b), q(x1, b), q(x1, a), q(x0, a)); }
      const q = new T.BufferGeometry(), N = p.length / 3; q.setAttribute('position', new T.Float32BufferAttribute(p, 3)); q.setAttribute('normal', new T.Float32BufferAttribute(n, 3)); q.setAttribute('uv', new T.Float32BufferAttribute(u, 2));
      for (const [name, a] of Object.entries(coat.extra.attributes)) if (!q.attributes[name]) { const v = new a.array.constructor(N * a.itemSize); for (let i = 0; i < N; i++) for (let c = 0; c < a.itemSize; c++) v[i * a.itemSize + c] = a.array[coat.i * a.itemSize + c]; q.setAttribute(name, new T.BufferAttribute(v, a.itemSize, a.normalized)); }
      const m = new T.Mesh(q, coat.m); m.castShadow = m.receiveShadow = true; arms.add(m);
    }
  }
  const flak = at(kit.make('flak'), 150, -90, -Math.PI / 2 + .16, ground(150, -90) - .345);
  // Let down on its four plates: the wheels swung up on their links, clear of the sand.
  { const {rig} = flak.userData, a = .52; for (const [e, side] of [['l', 1], ['r', -1]]) { rig['up' + e].rotation.z = rig['low' + e].rotation.z = side * a; rig['hub' + e].position.set(-side * .70 * (1 - Math.cos(a)), .70 * Math.sin(a), 0); } } flak.userData.rig.gun.rotation.x = -.6;
  const [first, , third] = lorries;

  const rails = [], along = (z, from, to, lean = 0) => { for (let x = from; x < to; x += 2.79) rails.push([x, ground(x + 1.4, z) - .08, z, 0, .7, lean]); };
  along(1, WEST + 6, 250); along(-9.9, WEST + 6, 12); along(-9.9, 19.4, 68); along(-9.9, 76, 250); along(15.6, 47, 250);
  scene.add(strew('rail', 'run', rails));
  scene.add(at(kit.make('rail'), 43.02, 15.6, 0));
  scene.children.at(-1).userData.rig.run.visible = false;
  const loose = kit.bent(new T.CatmullRomCurve3([V(0, 0, 0), V(1.3, -.35, .1), V(2.7, -.6, .35), V(4, -.66, .9)])); at(loose, 12.6, 17.3, -.1, ground(13, 17.3) + .1); loose.rotation.x = .5;
  const lost = kit.bent(new T.CatmullRomCurve3([V(0, 0, 0), V(1.4, .1, .12), V(2.6, .06, .5), V(3.9, -.12, 1.2)])); at(lost, 17.2, 17.8, .06, ground(18, 17.8) - .3); lost.rotation.x = -.9;
  at(kit.make('tripod'), 152, -19, .6); at(kit.make('tripod'), 135.5, -17, 2.1);

  // Thorn along the banks, thickest far off; stones wherever the ground was broken.
  const thorn = [[], [], [], [], []], bush = (x, z, s) => thorn[Math.floor(rng() ** 1.6 * 5)].push([x, ground(x, z) - .06 * s, z, rng() * 6.3, s, .1 * (rng() - .5)]);
  for (let i = 0; i < 420; i++) bush(-60 + 180 * rng(), -43.5 + 2.6 * (rng() - .5) + 1.5 * Math.sin(i), 1 + 1.1 * rng());
  for (let i = 0; i < 420; i++) { const x = 90 + 130 * rng(), hole = Math.sin(x * .21) + Math.sin(x * .083 + 2); if (hole > -.9) bush(x, -193 + 9 * (rng() - .5) - .06 * (x - 150), 2.1 + 2.1 * rng()); }
  for (let i = 0; i < 120; i++) bush(-60 + 300 * rng(), -24 - 150 * rng(), .6 + .8 * rng());
  [['bush', 'k0'], ['bush', 'k1'], ['bush', 'k2'], ['shrub', 'k0'], ['shrub', 'k1']].forEach(([n, p], i) => scene.add(strew(n, p, thorn[i].length ? (i > 2 ? thorn[i].map(([x, y, z, a, s, l]) => [x, y, z, a, s, l]) : thorn[i]) : [[0, -9, 0]])));
  const stones = [[], [], [], []];
  for (let i = 0; i < 520; i++) {
    const [x, z] = i < 260 ? [-30 + 130 * rng(), 17 + 22 * rng()] : i < 380 ? [105 + 90 * rng(), -14 - 26 * rng()] : [120 + 60 * rng(), -80 - 30 * rng()];
    stones[i % 4].push([x, ground(x, z) - .04, z, rng() * 6.3, (i < 260 ? 1 : .6) * (.8 + 3.4 * rng() ** 4), rng()]);
  }
  stones.forEach((s, i) => scene.add(strew('rock', 'k' + i, s)));

  // ---- the camp ------------------------------------------------------------
  const tent = kit.make('tent'); at(tent, 41, -21, .25); at(kit.make('tent'), 128, -101.5, -.5);
  { const cans = [[130.8, -96.4], [131.5, -96.7]]; scene.add(strew('drum', 'body', cans.map(([x, z], i) => [x, ground(x, z), z, i * 1.3]))); }

  // ---- who is there --------------------------------------------------------
  const men = REGISTRY.desertMen(T, kit), story = REGISTRY.desertStory(men), {FIRST, FIRES, ALARM} = story;
  // The magazine is a part by itself, so that it can be taken out.
  let parted = null;
  function unload(gun) {
    let mesh; gun.traverse(o => { if (o.isMesh) mesh ??= o; });
    if (!parted) {
      const g = mesh.geometry.index ? mesh.geometry.toNonIndexed() : mesh.geometry, P = g.attributes.position, pick = [[], []], root = new Map(), key = i => `${Math.round(P.getX(i) * 1e4)},${Math.round(P.getY(i) * 1e4)},${Math.round(P.getZ(i) * 1e4)}`, find_ = k => { while (root.get(k) !== k) { root.set(k, root.get(root.get(k))); k = root.get(k); } return k; };
      for (let i = 0; i < P.count; i++) { const k = key(i); if (!root.has(k)) root.set(k, k); if (i % 3) root.set(find_(k), find_(key(i - 1))); }
      const lowest = new Map(); for (let i = 0; i < P.count; i++) { const r = find_(key(i)); lowest.set(r, Math.min(lowest.get(r) ?? 9, P.getY(i))); } const mine = [...lowest].sort((a, b) => a[1] - b[1])[0][0];
      for (let i = 0; i < P.count; i++) pick[+(find_(key(i)) === mine)].push(i);
      parted = pick.map(list => { const q = new T.BufferGeometry(); for (const [n, a] of Object.entries(g.attributes)) { const v = new a.array.constructor(list.length * a.itemSize); list.forEach((i, j) => { for (let c = 0; c < a.itemSize; c++) v[j * a.itemSize + c] = a.array[i * a.itemSize + c]; }); q.setAttribute(n, new T.BufferAttribute(v, a.itemSize, a.normalized)); } return q; });
    }
    mesh.geometry = parted[0]; const clip = new T.Mesh(parted[1], mesh.material); clip.castShadow = true; mesh.add(clip); gun.userData.clip = clip; return gun;
  }
  const lathe = (rows, m) => { const o = new T.Mesh(new T.LatheGeometry(rows.map(([x, y]) => new T.Vector2(x, y)), 14), m); o.castShadow = true; o.visible = false; return o; };
  const paper = new T.MeshStandardMaterial({color: 0xcfc6b0, roughness: 1, ...kit.patina}), ember = new T.MeshBasicMaterial({color: 0xff7a2a}), felt = new T.MeshStandardMaterial({color: 0x5b5a3c, roughness: 1, ...kit.patina});
  const smoked = () => { const o = lathe([[0, -.034], [.0042, -.034], [.0042, .034], [0, .034]], paper), e = lathe([[0, .034], [.0043, .034], [.003, .041], [0, .042]], ember); e.visible = true; o.add(e);
    // The light of it: a glow at the tip that swells with every draw, and the match before that.
    const glow = new T.Mesh(new T.PlaneGeometry(2, 2), new T.ShaderMaterial({transparent: true, depthWrite: false, blending: T.AdditiveBlending, uniforms: {power: {value: 0}, size: {value: .02}, flame: {value: 0}, clock: {value: 0}},
      vertexShader: 'varying vec2 p;uniform float size;void main(){p=position.xy;vec4 q=modelViewMatrix*vec4(0.,0.,0.,1.);q.xyz*=1.-.012/max(.1,-q.z);q.xy+=position.xy*size;gl_Position=projectionMatrix*q;}',
      fragmentShader: 'varying vec2 p;uniform float power,flame,clock;void main(){float r=length(p);float a=exp(-r*r*34.)*2.6+exp(-r*r*6.)*.5;vec2 q=p-vec2(.10*p.y*sin(clock*17.),.12);q.x/=max(.05,.30*(1.-smoothstep(-.3,.75,q.y)));q.y*=1.5;float f=flame*(1.-smoothstep(.55,1.05,length(q)));vec3 c=vec3(1.,.30,.06)*a*power+vec3(1.,.72,.28)*f*2.2+vec3(1.,.5,.15)*flame*.35*exp(-r*r*5.);c*=1.-smoothstep(.8,1.,r);gl_FragColor=vec4(c,1.);}'}));
    glow.position.y = .041; glow.renderOrder = 6; glow.layers.set(2); o.add(glow); o.userData = {glow: glow.material.uniforms, ember: e}; return o; };
  const flask = () => { const o = lathe([[0, -.09], [.055, -.088], [.066, -.07], [.068, .03], [.05, .062], [.02, .074], [.02, .086], [.024, .087], [.024, .108], [0, .109]], felt); o.scale.z = .62; return o; };
  const troop = story.cast.map(m => {
    const body = men.man(m.kind, m.tint, m.k), root = new T.Group(); root.add(body.mesh); root.name = m.id; scene.add(root);
    let gun = null, strap = null; if (m.rifle) { gun = unload(kit.make('rifle')); strap = body.strap(); body.bones[body.B.chest].add(strap); root.add(gun); }
    const at_once = act => m.steps.some(s => s.act === act), smoke = at_once('smoke') && smoked(), cup = at_once('drink') && flask(); for (const o of [smoke, cup]) if (o) root.add(o);
    return {m, body, root, gun, strap, smoke, cup};
  });
  // A shell and its case, turned on a lathe.
  const turned = (rows, colour, metal, rough) => { const m = new T.MeshStandardMaterial({vertexColors: true, roughness: rough * 1.5, metalness: metal, ...kit.patina}); m.onBeforeCompile = kit.sunned; const g = new T.LatheGeometry(rows.map(([x, y]) => new T.Vector2(x, y)), 26).rotateX(Math.PI / 2), p = g.attributes.position, c = []; for (let i = 0; i < p.count; i++) c.push(...colour(p.getZ(i))); g.setAttribute('color', new T.Float32BufferAttribute(c, 3)); return () => { const o = new T.Mesh(g, m); o.castShadow = o.receiveShadow = true; scene.add(o); return o; }; };
  const shell = turned([[0, -.27], [.055, -.27], [.0608, -.24], [.0608, -.2], [.062, -.198], [.062, -.17], [.0608, -.168], [.0608, .02], [.056, .1], [.045, .18], [.031, .235], [.022, .245], [.018, .285], [.007, .295], [0, .295]], z => z > .235 ? [.42, .36, .2] : z < -.168 && z > -.2 ? [.38, .2, .09] : z > .06 && z < .08 ? [.55, .5, .32] : [.13, .145, .09], .1, .6);
  const casing = turned([[0, -.22], [.068, -.22], [.068, -.208], [.062, -.204], [.0635, -.19], [.061, .22], [.0585, .22], [.058, -.18], [0, -.18]], z => z > .2 ? [.2, .16, .1] : [.58, .45, .2], .25, .4);
  const W = Math.PI / 2;
  const cargo = [
		...story.crates.map(c => ({c, o: kit.make('crate'), long: W})),
		...story.bags.map(c => ({c, o: kit.make('bag'), long: 0})),
		...story.shells.map(c => ({c, o: (c.brass ? casing : shell)(), round: true})),
  ];
  const cargoBounds = new Map();
  for (const {o, long, round} of cargo) {
		scene.add(o);
		if (!round && !cargoBounds.has(long))
			cargoBounds.set(long, new T.Box3().setFromObject(o));
  }
  const spent = story.thrown.map(() => casing()), cord = new T.Mesh(new T.CylinderGeometry(.004, .004, 1, 5).translate(0, .5, 0).rotateX(W), new T.MeshStandardMaterial({color: 0x4a4233, roughness: 1, ...kit.patina})); scene.add(cord);
  const wheel = ['front', 'middle', 'rear'], hand = V(0, 0, 0), other = V(0, 0, 0), spun = new T.Quaternion(), fist_ = new T.Quaternion(), spin_ = new T.Euler(), flakLow = ground(150, -90) - .345, UP = V(0, 1, 0), AXIS = V(0, 0, 0);
  // A place on a gun, in a man's own metres, and the way his palm looks there.
  function hold_on(rig, whole, root, [part, x, y, z, nx, ny, nz, grip, wide = 0], turns) {
    const o = rig[part], pin = o.userData.pin; o.localToWorld(hand.set(x - pin[0], y - pin[1], z - pin[2])); root.worldToLocal(hand);
    (turns.includes(part) ? o.parent : o).getWorldQuaternion(spun); other.set(nx, ny, nz).applyQuaternion(spun).applyQuaternion(root.quaternion.clone().invert()); return [hand.x, hand.y, hand.z, other.x, other.y, other.z, grip, wide];
  }
  // Down the bore of the first gun: `s` metres behind its breech.
  function bore(s, to) { const g = guns[0].userData.rig.gun; g.localToWorld(to.set(0, 0, -1.2 - s)); return AXIS.set(0, 0, 1).transformDirection(g.matrixWorld); }
  // What stands on wheels is thrown about by what goes off beside it: `lift` metres a second upwards,
  // so far aside, turned and leaned, and it rocks itself to rest on its springs.
  const knock = (o, w, k) => (o.userData.knocks ??= []).push({t: w, lift: 0, x: 0, z: 0, yaw: 0, roll: 0, pitch: 0, rest: 0, shiver: .02, ...k});
  function jolted(o, w) {
    const a = {x: 0, y: 0, z: 0, yaw: 0, pitch: 0, roll: 0};
    for (const k of o.userData.knocks || []) {
      const u = w - k.t; if (u < 0) continue; const T_ = 2 * k.lift / 9.8, v = k.lift * .3, d = u - T_, gone = u < T_ ? .74 * u / T_ : T_ ? .74 + .26 * (1 - Math.exp(-5 * d)) : 1 - Math.exp(-9 * u), sway = d > 0 ? Math.exp(-2.6 * d) * Math.sin(15 * d) : 0, up = u < T_ ? Math.sin(Math.PI * u / T_ * .8) : Math.sin(.8 * Math.PI) * Math.exp(-6 * d);
      a.y += u < T_ ? k.lift * u - 4.9 * u * u : d < v / 4.9 ? v * d - 4.9 * d * d : 0; a.y -= .5 * k.shiver * Math.abs(sway); a.x += k.x * gone; a.z += k.z * gone; a.yaw += k.yaw * gone; a.roll += k.roll * up + k.rest * gone + k.shiver * sway; a.pitch += k.pitch * up + .6 * k.shiver * (d > 0 ? Math.exp(-3 * d) * Math.sin(19 * d + 1) : 0);
    }
    return a;
  }
  // Four wheels on the ground, wherever that is now: how high, and how it leans.
  function stood(o, x, z, long, half) { const a = ground(x - long, z - half), b = ground(x - long, z + half), c = ground(x + long, z - half), d = ground(x + long, z + half); return {y: (a + b + c + d) / 4, along: Math.atan2(c + d - a - b, 4 * long), across: Math.atan2(b + d - a - c, 4 * half)}; }
  // Everybody and everything to where the story has them at `w`.
  const smooth = u => ease(hold(u)), way_ = V(0, 0, 0), from_ = new T.Object3D();
  function place(w) {
    story.lorries.forEach((_, i) => {
      const o = lorries[i], {x, speed, nod, gate} = story.lorry(i, w), {rig} = o.userData, bounce = speed > .3 ? .012 * Math.sin(w * 23 + i) : 0;
      fronts.value[i] = x - 2.77;
      { const j = jolted(o, w), X = x + j.x, Z = ROAD + j.z, on = o.userData.knocks?.length ? stood(o, X, Z, 2.4, .95) : null; o.position.set(X, (on ? on.y : ground(x, ROAD)) + j.y, Z); o.rotation.set((on ? hold(on.along, -.3, .3) : 0) + j.pitch, -W + j.yaw, (on ? hold(on.across, -.3, .3) : 0) + j.roll + (o.userData.lean || 0), 'YXZ'); }
      // The body rides on its springs, the wheels stay on the ground; each axle takes the bumps in its turn.
      const idle = !speed && i && w < story.lorries[i].stop + 60 ? .0016 * Math.sin(w * 71) : 0; rig.sprung.rotation.set(nod * 1.5, 0, .35 * bounce * Math.sin(w * 3 + i) + idle); rig.sprung.position.y = bounce + idle; const swing_ = gate > .98 && w - story.lorries[i].stop < 4 ? .07 * Math.exp(-(w - story.lorries[i].stop - 1) * 2.4) * Math.sin((w - story.lorries[i].stop - 1) * 15) : 0;
      rig.gate.rotation.x = -gate * 2.95 + swing_; for (const [k, z] of [['front', 2.77], ['middle', -.775], ['rear', -2.16]]) rig[k].position.y = .595 + (speed > .3 ? .008 * Math.sin((x - z) * 2.9 + z) * Math.sin(w * 5 + z) : 0); for (const k of wheel) rig[k].rotation.x = -(x - 500) / .595; rig.warm.value = speed > 0 || w < story.lorries[i].stop + 60 ? .62 : .4;
    });
    guns.forEach((o, i) => {
      const {x, tow, jack, lift, spread, swing, lay, aim, back, jump} = story.howitzer(i, w), {rig} = o.userData, s = 1 - spread;
      // Its legs lie together under the barrel on the way and are spread to thirds round the plate.
      o.position.set(x, ground(x, ROAD) + (i ? .02 : 0) + .02 * jump - .19 * (1 - jack), ROAD); { const j = jolted(o, w); o.position.x += j.x; o.position.y += j.y; o.position.z += j.z; o.rotation.set(j.pitch, W + j.yaw, j.roll + (o.userData.lean || 0), 'YXZ'); } rig.top.rotation.y = swing + aim; rig.gun.rotation.set(0, 0, 0);
      rig.gun.rotation.order = 'YXZ'; rig.gun.rotation.y = swing + aim; rig.gun.position.set(.1 * Math.sin(swing + aim), 1.02, .1 * Math.cos(swing + aim));
      if (!o.userData.hit) { rig.gun.rotation.x = lay + .01 * jump; rig.tube.position.z = -back; rig.low.rotation.x = lay * 90; rig.high.rotation.x = aim * 90; } else rig.gun.rotation.x = o.userData.laid;
      for (const [k, away] of [['back', 0], ['left', -1.04], ['right', 1.04]]) { rig[k].rotation.set(0, 0, 0); rig[k].rotation.order = 'YXZ'; rig[k].rotation.y = away * s * (i ? 1 : 0); rig[k].rotation.x = k === 'back' ? .1 * tow : -.05 * Math.sin(Math.PI * spread) * (i ? 1 : 0); rig[k].position.y = .34 + .36 * (1 - jack); }
      rig.base.position.y = .34 + .36 * (1 - jack);
      // Its wheels run while it is towed and hang clear of the ground once it stands on its plate; the wedge drops to open the breech.
      { const a = lift * SWUNG, c = Math.cos(a), k = Math.sin(a); rig.road.position.set(0, HINGE.y + (AXLE.y - HINGE.y) * c - (AXLE.z - HINGE.z) * k, HINGE.z + (AXLE.y - HINGE.y) * k + (AXLE.z - HINGE.z) * c); rig.arms.rotation.x = a; }
      rig.road.rotation.x = (x - 63.9) / .48 * (i ? 1 : 0); rig.wedge.position.y = -.21 * story.open(i, w); o.updateMatrixWorld(true);
    });
    { const {turn, lay, back, left, rock} = story.flak(w), {rig} = flak.userData, j = jolted(flak, w), a = story.FLAK.yaw + turn;
      // The whole mount is thrown back on its plates and rocks about the axle with every round.
      flak.position.set(150 + j.x - .10 * rock * Math.sin(a), flakLow + j.y + .02 * Math.abs(rock), -90 + j.z - .10 * rock * Math.cos(a)); flak.quaternion.setFromEuler(spin_.set(j.pitch, story.FLAK.yaw + j.yaw, j.roll + (flak.userData.lean || 0), 'YXZ')).premultiply(spun.setFromAxisAngle(AXIS.set(Math.cos(a), 0, -Math.sin(a)), -.03 * rock)); rig.top.rotation.y = turn; rig.gun.rotation.order = 'YXZ'; rig.gun.rotation.y = turn; rig.gun.userData.at ??= rig.gun.position.clone(); rig.gun.position.copy(rig.gun.userData.at).applyAxisAngle(UP, turn);
      if (!flak.userData.hit) { rig.gun.rotation.x = lay; rig.tube.position.z = -back; rig.left.rotation.x = lay * 70; rig.right.rotation.x = turn * 50; } else rig.gun.rotation.x = flak.userData.laid; rig.clip.visible = left > 0; rig.clip.position.x = -.09 * (4 - left); flak.updateMatrixWorld(true); }
    cord.visible = false;
    for (const who of troop) {
      const {m, body, root, gun, strap} = who, p = story.man(m, w); who.p = p; root.visible = p.seen; if (gun) gun.visible = p.seen; if (!p.seen) continue;
      root.position.set(p.x, mix(ground(p.x, p.z), flak.position.y, p.mounted) + p.y, p.z); root.rotation.set(0, p.yaw, 0);
      if (m.alight) { // turned over about his own length, and so carried to that side
        const q = m.alight; body.char.value = .98 * ease(hold((w - q.t) / (m.dead + 1.2 - q.t))); if (p.act === 'writhe') { const a = men.acts.rolled(p.u, m.k, p.step.end - p.step.t), h = .17; root.rotateZ(a); const side = -a * .15 + h * Math.sin(a); root.position.x += Math.cos(p.yaw) * side; root.position.z -= Math.sin(p.yaw) * side; root.position.y += h * (1 - Math.cos(a)) + .03 * Math.abs(Math.sin(a)); }
      } else body.char.value = 0;
 root.updateMatrixWorld(true);
      let grab = null, firm = p.firm; const at_flak = p.on?.flak, rig = at_flak ? flak.userData.rig : p.on ? guns[p.on.gun].userData.rig : null;
      if (p.grab && p.held) grab = Object.fromEntries(Object.entries(p.grab).map(([k, g]) => [k, hold_on(p.held.flak ? flak.userData.rig : guns[p.held.gun].userData.rig, null, root, g, p.held.flak ? ['left', 'right'] : ['low', 'high'])]));
      who.shell = null;
      if (p.act === 'thrust' && at_flak) { const u = ease(hold((w - p.push) / .5)); firm = hold((p.u + .1) / .3); if (p.clip || u < 1) { rig.clip.visible = w > p.push - .9 || p.clip; rig.clip.position.x = .42 * (1 - u); rig.clip.updateMatrixWorld(true); grab = {L: hold_on(rig, null, root, ['clip', .72, 2.1, -.70, -1, 0, 0, .3], []), R: hold_on(rig, null, root, ['clip', .72, 2.1, -.42, -1, 0, 0, .3], [])}; } }
      else if (p.act === 'thrust') { // the round lies on his left palm, the right behind it
        const u = ease(hold((w - p.push) / .55)), out = 1 - ease(hold((w - p.push - .75) / .4)), q = V(0, 0, 0), way = bore(mix(.62, -.16, u), q).clone(); firm = Math.min(out, hold((p.u + .25) / .3)); who.shell = {q: q.clone(), way};
        const lay_ = (s, dy, n) => { root.worldToLocal(hand.copy(q).addScaledVector(way, s)); hand.y += dy; n.applyQuaternion(root.quaternion.clone().invert()); return [hand.x, hand.y, hand.z, n.x, n.y, n.z, .35]; };
        if (out > .02) grab = {L: lay_(u > .6 ? -.2 : -.02, -.075, V(0, 1, 0)), R: lay_(-.29, 0, way.clone())};
      }
const armed = p.armed > .5, had = m.rack ? (w - (m.taken ?? 1e9)) / .42 : 1;
      if (had >= 1) body.set(p.pose, gun ? (p.armed > .999 ? 1 : p.armed) : null, grab, firm);
      else { // his rifle still leans where he left it, or is on its way from there into his hands
        const q = m.rack, x = q.lorry ? lorries[q.lorry].position.x + q.x : q.x; way_.set(0, Math.cos(q.lean), Math.sin(q.lean)); from_.position.set(x, q.lorry ? q.y : ground(x, q.z), q.z).addScaledVector(way_, .5); from_.quaternion.setFromRotationMatrix(turn_.makeBasis(hand.set(1, 0, 0), other.crossVectors(way_, hand), way_));
        if (had > -.9) {
          body.set(p.pose, 1); const u = ease(hold(had)); from_.position.copy(root.worldToLocal(from_.position)); from_.quaternion.premultiply(spun.copy(root.quaternion).invert());
          from_.position.lerp(body.gun.position, u); from_.quaternion.slerp(body.gun.quaternion, u); const spot_ = (o, n) => { hand.copy(o).applyQuaternion(from_.quaternion).add(from_.position); other.copy(n).applyQuaternion(from_.quaternion); return [hand.x, hand.y, hand.z, other.x, other.y, other.z, .85]; };
          body.set(p.pose, null, {R: spot_(body.GRIP, V(1, 0, 0)), L: spot_(body.GUARD, V(0, 1, 0))}, hold((had + .9) / .9)); body.gun.position.copy(from_.position); body.gun.quaternion.copy(from_.quaternion);
        } else { body.set(p.pose, null, grab, firm); body.gun.position.copy(root.worldToLocal(from_.position)); body.gun.quaternion.copy(spun.copy(root.quaternion).invert()).multiply(from_.quaternion); }
      } body.warm.value = p.down > 0 ? 1.1 : 1.15;
      const u_ = p.u;
      if (had >= 1 && gun && (p.act === 'mag' || p.act === 'reload') && armed) {
        // Out of its well, up before his eyes, and back: the left hand goes with it.
        const f = p.act === 'mag' ? u_ : u_ * 1.75, clip = gun.userData.clip, far = smooth((f - .45) / .35) * (1 - smooth((f - 3) / .3)), eye_ = smooth((f - .85) / .5) * (1 - smooth((f - 2.45) / .5)), firm_ = smooth(f / .4) * (1 - smooth((f - 3.45) / .4));
        // First the rifle comes away from his chest, muzzle up to the left, so that there is room for the hand.
        const off = smooth(f / .42) * (1 - smooth((f - 3.35) / .5)), {at, B} = body, chest = at[B.chest];
        way_.set(.55, .3, .78).normalize(); hand.set(0, 1, 0).cross(way_).normalize(); other.crossVectors(way_, hand); spun.setFromRotationMatrix(turn_.makeBasis(hand, other, way_));
        from_.position.copy(body.gun.position).lerp(hand.copy(chest).add(V(-.01, .05, .33)), off); from_.quaternion.copy(body.gun.quaternion).slerp(spun, off); const inv = spun.copy(from_.quaternion).invert().clone();
        way_.copy(chest).add(V(.07, .13, .37)).sub(from_.position).applyQuaternion(inv).add(V(0, .08, .07)); // before his face, as the rifle sees it
        clip.position.set(0, -.17 * far, -.015 * far).lerp(way_, eye_); clip.rotation.set(.35 * eye_, .5 * eye_ * Math.sin(f * 2.2), 0); clip.updateMatrix();
        const l = V(.012, -.115, -.085).applyMatrix4(clip.matrix).applyQuaternion(from_.quaternion).add(from_.position), ln = V(-1, .15, 0).applyQuaternion(clip.quaternion).applyQuaternion(from_.quaternion);
        l.lerp(body.GUARD.clone().applyQuaternion(from_.quaternion).add(from_.position), 1 - firm_); ln.lerp(V(0, 1, 0).applyQuaternion(from_.quaternion), 1 - firm_);
        const r = body.GRIP.clone().applyQuaternion(from_.quaternion).add(from_.position), rn = V(1, 0, 0).applyQuaternion(from_.quaternion);
        body.set(p.pose, null, {L: [l.x, l.y, l.z, ln.x, ln.y, ln.z, .4 + .5 * far], R: [r.x, r.y, r.z, rn.x, rn.y, rn.z, .85]}, 1); body.gun.position.copy(from_.position); body.gun.quaternion.copy(from_.quaternion);
        // Once it is out it lies in the fist: along its side the palm, about its front edge the fingers.
        if (far > 0) {
          way_.copy(at[B.fingL]).sub(at[B.handL]).normalize(); body.palm(0, hand).negate(); hand.addScaledVector(way_, -hand.dot(way_)).normalize(); other.crossVectors(way_, hand);
          const q = fist_.setFromRotationMatrix(turn_.makeBasis(hand, other, way_)).clone(), spot = V(0, -.082, -.052).applyQuaternion(q).negate().add(at[B.handL]).addScaledVector(way_, .088).addScaledVector(hand, -.036);
          clip.position.lerp(spot.sub(from_.position).applyQuaternion(inv), far); clip.quaternion.slerp(q.premultiply(inv), far);
        }
      } else if (gun) { gun.userData.clip.position.set(0, 0, 0); gun.userData.clip.rotation.set(0, 0, 0); }
      const held_ = (o, up, out, turn) => { const {at, B} = body; hand.copy(at[B.fingR]).sub(at[B.handR]).normalize(); other.copy(at[B.handR]).addScaledVector(hand, out); body.palm(1, way_); o.position.copy(other).addScaledVector(way_, up); o.quaternion.setFromUnitVectors(UP, turn); };
      if (who.smoke) { who.smoke.visible = p.act === 'smoke' && u_ > .5; if (who.smoke.visible) {
          held_(who.smoke, .02, .15, V(.25, .25, 1).normalize()); const g = who.smoke.userData.glow, f = u_ > 2.5 ? (u_ - 2.5) % men.PUFF : 0, burns = hold((u_ - 1.7) / .3), draw_ = u_ > 2.5 ? smooth((f - .05) / .25) * (1 - smooth((f - .7) / .3)) : smooth((u_ - 1.6) / .3) * (1 - smooth((u_ - 2.2) / .3));
          g.flame.value = smooth((u_ - 1.05) / .12) * (1 - smooth((u_ - 2.0) / .15)); g.clock.value = w; g.power.value = burns * (.45 + .1 * Math.sin(w * 7) + 1.5 * draw_); g.size.value = .022 + .012 * draw_ + .014 * g.flame.value; who.smoke.userData.ember.visible = burns > 0;
        } }
      if (who.cup) { who.cup.visible = p.act === 'drink' && u_ > .35 && u_ < 3.8; if (who.cup.visible) { const k = smooth((u_ - 1) / .4) * (1 - smooth((u_ - 2.8) / .3)); held_(who.cup, .06, .09, V(0, 1 - 1.15 * k, -.9 * k + .05).normalize()); } }
      if (gun && m.alight && w > m.alight.t + .1) { gun.visible = strap.visible = false; } else if (gun) { gun.position.copy(body.gun.position); gun.quaternion.copy(body.gun.quaternion); strap.visible = !armed && had >= 1; }
      if (p.act === 'cord' && w - 0 < 9e9) { root.updateMatrixWorld(true); guns[0].userData.rig.tube.localToWorld(cord.position.set(-.2, .1, -.95)); hand.copy(body.at[body.B.handR]); root.localToWorld(hand); cord.visible = p.u > .5 && p.u < 3.2; cord.lookAt(hand); cord.scale.set(1, 1, cord.position.distanceTo(hand)); }
    }
    for (const {c, o, long, round} of cargo) {
		const deep = long ? .23 : .2, s = story.load(c, w);
		const next = c.moves[c.moves.indexOf(s) + 1];
		const seat = s.lowerFrom != null ? s : next?.lowerFrom != null && next.of === s.by ? next : null;
		if (s.gone) {
			o.visible = false;
			continue;
		}
      if (s.by) {
        const k = troop.find(x => x.m === s.by), {load, front, at: joint, B} = k.body; if (!k.root.visible) { o.visible = false; continue; } o.visible = true;
        if (round) { if (k.shell) { o.position.copy(k.shell.q); o.lookAt(hand.copy(k.shell.q).add(k.shell.way)); } else { hand.copy(joint[B.handL]).add(joint[B.handR]).multiplyScalar(.5); hand.y += .03; hand.z = Math.max(hand.z + .05, front + .07); k.root.localToWorld(o.position.copy(hand)); o.rotation.set(0, k.root.rotation.y + W, 0); } }
        else { k.root.localToWorld(o.position.set(0, load.y, Math.max(load.z, front + deep + .03))); o.rotation.set(0, k.root.rotation.y + long, 0); }
        // Off the ground or a bed it is where it was till the hands are on it.
        const was = c.moves[c.moves.indexOf(s) - 1], u = ease(hold((w - s.t) / .45)); if (was && !was.by && u < 1 && was.y > -9) { o.position.lerp(hand.set(was.slide ? was.slide.x : was.x, ground(was.x, was.z) + was.y, was.z), 1 - u); }
      } else if (s.from) { // blown away with what it stood on
        const u = hold((w - s.t) / s.long), x = mix(s.from.x, s.x, u), z = mix(s.from.z, s.z, u); o.visible = true; o.position.set(x, ground(x, z) + mix(s.from.y, 0, u) + 4 * s.arc * u * (1 - u), z); o.rotation.set(Math.PI * 2 * u * +(s.arc > .8), mix(s.from.yaw, s.yaw, u) + long, 0);
      } else { o.visible = s.y > -9; const u = s.falls ? hold((w - s.t) / .42) : 1, x = s.slide ? mix(s.x, s.slide.x, ease(hold((w - s.t) / s.slide.long))) : s.x; o.position.set(x, ground(x, s.z) + s.y + .95 * (1 - u * u), s.z); round ? o.rotation.set(0, s.yaw, 0) : o.rotation.set(0, s.yaw + long, 0); }

		if (!round && seat?.of && w >= seat.lowerFrom && w < seat.t + .20) {
			const k = troop.find(x => x.m === seat.of);
			const floor = ground(seat.x, seat.z) + seat.y;
			if (s.by) {
				const u = smooth((w - seat.lowerFrom) / (seat.t - seat.lowerFrom));
				o.position.lerp(hand.set(seat.x, floor, seat.z), u);
				o.position.y = Math.max(floor, o.position.y);
				o.rotation.y += Math.atan2(Math.sin(seat.yaw + long - o.rotation.y), Math.cos(seat.yaw + long - o.rotation.y)) * u;
			}
			// Keep the palms on the sides through contact, then open the grip before standing.
			const bounds = cargoBounds.get(long), kY = mix(bounds.min.y, bounds.max.y, .63);
			const grip = side => {
				const along = long ? (side > 0 ? bounds.max.z : bounds.min.z) : (side > 0 ? bounds.max.x : bounds.min.x);
				const local = long ? V(0, kY, along) : V(along, kY, 0);
				o.localToWorld(local);
				k.root.worldToLocal(local);
				const turn = o.rotation.y - long - k.root.rotation.y;
				return [local.x, local.y, local.z, -side * Math.cos(turn), .32, side * Math.sin(turn), .55];
			};
			const weight = smooth((w - seat.lowerFrom) / .22) * (1 - smooth((w - seat.t) / .20));
			if (k.root.visible)
				k.body.set(k.p.pose, null, {L: grip(1), R: grip(-1)}, weight);
		}
    }
    // The fired case, thrown out over the back and left where it rolls to.
    spent.forEach((o, i) => { const u = w - story.thrown[i]; o.visible = u >= 0; if (!o.visible) return; const v = bore(.25, hand).clone(), fall_ = .42, k = Math.min(u, fall_), roll = 1 - Math.exp(-Math.max(0, u - fall_) * 2.4);
      o.position.copy(hand).addScaledVector(v, -3.2 * k - .9 * roll); o.position.x += .2 * i * roll; o.position.z += (i ? .5 : -.35) * roll; const low = ground(o.position.x, o.position.z) + .065; o.position.y = u < fall_ ? Math.max(low, hand.y + (low - hand.y) * (k / fall_) ** 2) : low + .1 * Math.abs(Math.sin((u - fall_) * 9)) * Math.exp(-(u - fall_) * 5); o.rotation.set((u < fall_ ? u : fall_) * -5 * (1 - roll), Math.atan2(v.x, v.z) + (i ? 1.1 : -.8) * roll, 0, 'YXZ'); });
  }

  // ---- the aircraft -------------------------------------------------------
  const craft = [0, 1].map(i => {
    const o = kit.make('apache'), {rig} = o.userData; scene.add(o); rig.warm.value = .7; rig.turn = [.4, .1]; rig.eye = [0, 0];
    const whirl = new T.Mesh(new T.CircleGeometry(7.32, 64).rotateX(-Math.PI / 2), new T.ShaderMaterial({transparent: true, depthWrite: false, side: T.DoubleSide, uniforms: {turn: {value: 0}},
      vertexShader: 'varying vec2 p;void main(){p=position.xz;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}',
      // Each blade smeared over what it covers while the picture is taken.
      fragmentShader: `varying vec2 p;void main(){float r=length(p)/7.32,a=atan(p.y,p.x);float s=pow(.5+.5*cos(a*4.+3.14159),6.);
        gl_FragColor=vec4(vec3(.07,.07,.062),(.07+.30*s)*smoothstep(.10,.24,r)*(1.-smoothstep(.985,1.,r)));}`}));
    whirl.renderOrder = 6; rig.rotor.add(whirl);
    return {o, rig, fired: -9, velocity: V(0, 0, 0)};
  });
  const [apache] = craft.map(c => c.o);
  const e_ = new T.Euler(), to_ = V(0, 0, 0), GUNS = V(0, 1.2, 4.44), toward = (yaw, a, b, dt, fast) => yaw + hold((a - yaw) * (1 - Math.exp(-dt * b)), -fast * dt, fast * dt);
  // Whatever can move on it does: the sights in the nose go to what the gunner looks at, the pilot's
  // to where he turns his head, the gun after the sight, the barrel back and forth, the plane under
  // the fin with the speed.
  function fly(w, dt = 0) {
    craft.forEach((c, i) => {
      const {o, rig, velocity} = c, p = story.helicopter(i, w), q = story.helicopter(i, w - .05); o.visible = p.seen; velocity.set(p.x - q.x, p.y - q.y, p.z - q.z).multiplyScalar(20);
      const beat = Math.exp(-Math.max(0, w - c.fired) * 26) * +(w >= c.fired); o.position.set(p.x, p.y, p.z); o.rotation.set(p.pitch + .0022 * beat * Math.sin(w * 90) + .004 * beat, p.yaw + .0016 * beat * Math.sin(w * 71), p.roll + (c.kick || 0), 'YXZ'); o.updateMatrixWorld(true); c.kick = (c.kick || 0) * Math.exp(-dt * 5);
      rig.rotor.rotation.y = w * 30.3 + i;
      // The disc is tilted the way he wants to go, a little before the machine follows.
      { const a = story.helicopter(i, w + .35); c.lean ??= rig.rotor.parent.quaternion.clone(); rig.rotor.parent.quaternion.setFromEuler(e_.set(hold((a.pitch - p.pitch) * 1.1 + p.pitch * .22, -.09, .09), 0, hold((a.roll - p.roll) * 1.1, -.09, .09))).multiply(c.lean); } rig.tail.rotation.x = w * 147;
      const fast = Math.hypot(velocity.x, velocity.z); rig.stab.rotation.x = toward(rig.stab.rotation.x, -(1 - ease(hold(fast / 42))) * .44 + .06, 1.4, dt || 9, 9);
      const mark = aimed(i, w); let yaw = .28 * Math.sin(w * .21 + i), pitch = .1, gy = 0, gp = .06;
      if (mark) { o.worldToLocal(to_.copy(mark)).sub(GUNS); yaw = Math.atan2(to_.x, to_.z); pitch = -Math.atan2(to_.y, Math.hypot(to_.x, to_.z)); gy = hold(yaw, -1.5, 1.5); gp = hold(pitch, -.19, 1.05); }
      rig.eye[0] = toward(rig.eye[0], yaw, 7, dt || 9, 2.1); rig.eye[1] = toward(rig.eye[1], pitch, 7, dt || 9, 2.1); rig.tads.rotation.set(rig.eye[1], rig.eye[0], 0, 'YXZ');
      rig.pnvs.rotation.set(.10 + .06 * Math.sin(w * .7 + i), men.glance(w, i + 2, 1.7, .5) * .7, 0, 'YXZ');
      rig.turn[0] = toward(rig.turn[0], gy, 11, dt || 9, 1.6); rig.turn[1] = toward(rig.turn[1], gp, 11, dt || 9, 1.6); rig.gun.rotation.order = 'YXZ'; rig.gun.rotation.y = rig.turn[0] + .003 * beat * Math.sin(w * 113); rig.gun.rotation.x = rig.turn[1];
      const since = w - c.fired; rig.barrel.position.z = since >= 0 ? -.062 * (since < .018 ? since / .018 : Math.max(0, 1 - (since - .018) / .058)) : 0; rig.gun.updateMatrixWorld(true);
    });
  }
  let aimed = () => null;

  // ---- fire, dust and pieces ---------------------------------------------
  await begin('fire');
  const {burst} = REGISTRY.fireData, fire = REGISTRY.combustion(T, scene, undefined, {packs: {burst, dust: REGISTRY.desertData.dust}, veil: [20, 190, 0]});
  const debris = REGISTRY.debris(T, scene, ground, fire.field, undefined, {veil: 0, wind: -.8, soft: true, tones: [[[.018, .017, .018], [.135, .13, .128]], [[.085, .064, .044], [.33, .255, .175]], [[.40, .31, .21], [.80, .66, .47]], [[.40, .395, .39], [.84, .83, .80]], [[.14, .085, .05], [.40, .28, .19]]]});
  const mist = REGISTRY.debris(T, scene, ground, fire.field, undefined, {veil: 0, wind: -.35, cold: [[.50, .49, .47], [.90, .89, .86]]});
  const dust = REGISTRY.debris(T, scene, ground, fire.field, undefined, {veil: 0, wind: -1.1, cold: [[.40, .31, .21], [.80, .66, .47]], soft: true, tones: [[[.018, .017, .018], [.135, .13, .128]], [[.085, .064, .044], [.33, .255, .175]], [[.40, .31, .21], [.80, .66, .47]], [[.40, .395, .39], [.84, .83, .80]], [[.14, .085, .05], [.40, .28, .19]]]});
  await fire.ready;
  const shot_ = REGISTRY.desertRounds(T, scene, ground, {sunned: kit.sunned, patina: kit.patina, onRoad, debris, dust}), wind = REGISTRY.desertWind(T, scene, heights, box);
  const SAND = {dim: [.2, .175, .14], bright: [.43, .385, .31], thin: [.48, .43, .35]}, EARTH = {dim: [.075, .066, .055], bright: [.25, .22, .18], thin: [.36, .32, .26]}, ASH = {dim: [.19, .185, .18], bright: [.47, .46, .44], thin: [.5, .48, .45]}, CLAY = {dim: [.15, .095, .06], bright: [.39, .28, .19], thin: [.46, .37, .28]}, OIL = {dim: [.035, .034, .034], bright: [.16, .155, .15], thin: [.33, .31, .28]};
  const shards = [0, 1, 2, 3].map(i => REGISTRY.fractureShard(T, REGISTRY.modelTools ?? window.createModeling(T), i)), flying = [];
  // The white of a hit: a torn ball of burning gas that swells, and if there is
  // fuel in it climbs away and leaves a stalk.
  const ball = new T.PlaneGeometry(2, 2), balls = [];
  function flare(p, size, life, climb = 0, oily = 0) {
    const m = new T.Mesh(ball, new T.ShaderMaterial({transparent: true, depthWrite: false, uniforms: {age: {value: 0}, seed: {value: rng() * 40}, size: {value: size}, climb: {value: climb}, oily: {value: oily}},
      vertexShader: 'varying vec2 p;uniform float size,climb,age;void main(){p=position.xy;vec4 q=modelViewMatrix*vec4(0.,0.,0.,1.);q.xy+=position.xy*size*vec2(1.,1.+step(.01,climb));gl_Position=projectionMatrix*q;}',
      fragmentShader: `varying vec2 p;uniform float age,seed,climb,oily;
        float h(vec2 q){q=fract(q*vec2(.1031,.1030)+.07);q+=dot(q,q.yx+33.33);return fract((q.x+q.y)*q.x);}
        float n(vec2 q){vec2 i=floor(q),f=fract(q);f=f*f*(3.-2.*f);return mix(mix(h(i),h(i+vec2(1,0)),f.x),mix(h(i+vec2(0,1)),h(i+vec2(1,1)),f.x),f.y);}
        void main(){
          float tall=climb>.01?2.:1.;vec2 q=p*vec2(1.,tall);
          float w=n(q*3.+seed-vec2(0.,age*5.))*.5+n(q*6.5+seed*2.-vec2(0.,age*8.))*.32+n(q*14.+seed)*.18;
          float grown=(.35+.6*pow(min(1.,age*3.5),.45));
          float head=length((q-vec2(.12*sin(age*4.+seed),climb*1.15*min(1.,age)))/vec2(1.,1.+.25*climb))/grown;
          float body=1.-head;
          if(climb>.01){float up=climb*1.15*min(1.,age),stalk=(1.-abs(q.x-.1*sin(q.y*3.+seed))/(.3-.12*age))*step(-.75,q.y)*smoothstep(up+.1,up-.3,q.y);body=max(body,stalk*(1.-.55*age));}
          float k=smoothstep(.0,.16,body-(w-.42)*1.25-.1-age*age*.95);
          if(k<.01)discard;
          float heat=mix(3.2,1.15,min(1.,age*1.05))*(.72+.5*w);
          // Burning fuel is white only at its heart, and early: yellow, orange, and dull red where it curls under.
          float deep=clamp((body-(w-.42)*1.6)*1.7-age*.55,0.,1.),curl=smoothstep(.62,.36,w);
          vec3 fuel=mix(vec3(.42,.055,.012),mix(vec3(1.25,.30,.035),vec3(1.9,1.15,.42),smoothstep(.42,.95,deep)),smoothstep(.02,.45,deep))*(.45+.75*curl)*(1.15-.4*age);
          gl_FragColor=vec4(mix(vec3(1.,.9,.72)*heat,fuel,oily),k);}`}));
    m.position.copy(p); m.renderOrder = 6; m.layers.set(2); m.name = 'flare'; scene.add(m); const b = {m, life}; balls.push(b); return b;
  }
  // Smoke and dirt that hang about after it, rolled up in soft heads.
  function billow(p, size, count, rise, thick, tone = 0) {
    for (let i = 0; i < count; i++) {
      const a = rng() * 6.283, u = rng(), w = size * (.35 + .5 * u), up = rng() ** 2;
      debris.puff(p.x + Math.cos(a) * w, p.y + size * .5 * rng(), p.z + Math.sin(a) * w, Math.cos(a) * size * .5, rise * (.12 + .88 * up), Math.sin(a) * size * .4, size * (.42 + .4 * rng()), size * (.42 + .35 * rng()), (3.2 + 4.6 * rng()) * (1 - .62 * up * hold(rise / 5)), 0, thick * (.45 + .55 * rng()) * (1 - .4 * up), {tone});
    }
  }
  function splinter(p, count, speed) {
    for (let i = 0; i < count; i++) {
      const m = shards[i % 4].clone(), a = rng() * 6.283, up = .3 + 1.1 * rng(), s = speed * (.4 + .8 * rng());
      m.scale.setScalar(.06 + .2 * rng() ** 3); m.position.copy(p); m.castShadow = true; scene.add(m);
      flying.push({m, v: V(Math.cos(a) * Math.cos(up) * s, Math.sin(up) * s, Math.sin(a) * Math.cos(up) * s), w: V(rng() * 9, rng() * 9, rng() * 9)});
    }
  }

  // ---- the record ---------------------------------------------------------
  // Seconds, and where the cross lay: metres along the road and above it.
  const CUT = 15.83;
  const table = s => s.trim().split(/\s+/).map(p => p.split(':').map(Number));
  const read = (keys, t) => {
    let i = 0; while (i < keys.length - 1 && keys[i + 1][0] <= t) i++;
    const a = keys[i], b = keys[Math.min(i + 1, keys.length - 1)];
    return a === b ? a[1] : a[1] + (b[1] - a[1]) * ease(hold((t - a[0]) / (b[0] - a[0])));
  };
  const roadX = table('0:0 1:0 2:.2 4:.5 4.17:8 4.33:18.1 4.5:17 4.67:12.2 4.83:11.1 5:10.5 5.33:9.8 5.5:8.3 5.67:7.2 6:7.5 7:7.8 8.5:8.1 9.17:9 9.5:9.4 10:9.7 10.67:7.9 10.83:16.5 11:29.3 11.17:38 11.33:47 11.5:62.7 11.67:53.7 12:55 12.5:54.2 13:54.3 15:54.3 15.33:55 15.5:69.3 15.67:69.3 15.83:69.3');
  const roadY = table('0:.15 3.9:.15 4.2:.85 5:1.5 6.5:1.6 8.5:0 10:.3 10.5:.9 12:1.4 15.83:1.4');
  const bermX = table('15.83:7 16:7 18:8.6 18.67:-2.9 18.83:-10.4 19:-8.6 19.17:.4 19.33:1.8 20:3 20.33:4 20.5:2.5 20.67:-4.7 21:-4 21.33:-1.8 21.67:-4.3 22:-3.6 22.67:-1.1 22.83:.4 23.17:2.9 23.5:-3.2 23.67:-11.5 24:-9.7 24.33:-6.1 24.67:-2.5 25:.4 25.83:.4 26:-9 26.17:-12 26.5:-11 27.17:-5.4 27.5:-3.2 28:.4 30.33:-1.4 31:-2.5 34:0 37:2.9 37.5:-3.6 38.5:-1 39:-1');
  const bermY = table('15.83:-2.8 18:-2.8 19.33:-.4 20:.3 21:1.5 21.4:-1.5 22:3.6 22.33:0 23:.6 24:.8 25:1.8 26.2:-.7 27:.8 39:.8');
  const roll = table('15.83:1 16.8:1 18:9 20.5:9 21.5:4 22:2 23:0 36:0 38:2 39:2'), ranges = table('16:282 18.3:1935 20.3:9794 21.3:5994 22.6:9664 23.6:9546 24.5:6247 25.5:496 26.4:278 27.6:296 28.5:328 29.5:321 30.5:350 31.5:334 32.4:335 33.5:352 34.5:7089 35.5:9805 36.5:9557 37.5:9992');
  // When a round lands, where in the picture (of 320 by 240), how big, and as what.
  const HITS = `.83 205 128 1.5 hit|1.0 155 150 1.6 hit|1.33 180 130 2.6 blow|1.5 168 136 1.6 hit|1.67 190 140 1.8 hit|1.83 172 128 1.6 hit|2.0 158 122 3.4 fuel|2.83 166 150 1.8 blow|3.83 140 140 1.5 hit|
    6.5 205 100 2.4 blow|6.67 195 118 1.8 hit|7.0 160 145 1.8 hit|7.5 170 160 2 hit|7.67 165 185 1.8 earth|8.5 140 200 1.8 earth|8.83 155 225 2.3 earth|9.33 155 105 2 hit|9.67 160 100 2.2 blow|
    12.67 185 115 2 hit|12.83 55 145 1.7 earth|13.17 135 130 2.2 blow|13.33 195 100 1.9 hit|13.5 100 145 2.6 earth|13.83 155 125 2.2 blow|14.0 150 115 2.6 flame|14.6 172 130 1.8 hit|15.1 140 138 1.7 hit|
    25.83 150 125 2.8 blow|26.0 285 95 2.2 earth|26.17 215 120 2.4 blow|26.5 80 145 2.4 earth|26.6 120 180 2 earth|27.0 75 150 2 earth|27.4 178 130 2 hit|29.33 165 145 2 hit|29.5 145 135 2.2 blow|30.17 150 135 1.9 hit|
    30.67 185 120 1.9 hit|30.83 195 120 3 blow|31.33 150 105 2.1 hit|31.67 165 110 2 hit|32.0 150 120 2.4 blow|32.33 145 150 1.9 earth|33.0 155 160 2 earth|33.67 145 140 2.2 hit|33.83 175 105 4.4 fuel`
    .split('|').map(row => { const [t, x, y, size, kind] = row.trim().split(/\s+/); return {t: +t, x: +x, y: +y, size: +size, kind, done: false}; });
  // How far each kind throws the sight off.
  const GLARE = {hit: .34, earth: .1, blow: .8, fuel: 1, flame: .85};
  const glare = t => { let g = 0; for (const h of HITS) if (t >= h.t) g = Math.max(g, GLARE[h.kind] * Math.exp(-Math.max(0, t - h.t - (h.kind === 'fuel' && h.t < 9 ? 1.15 : h.kind === 'flame' ? .7 : .08)) * 5.2)); return g; };

  const eyeA = V(0, 0, 0), look = V(0, 0, 0), up = V(0, 1, 0);
  const shake = (t, k) => Math.sin(t * 23.1 + k) * .5 + Math.sin(t * 37.7 + 2.3 * k) * .3 + Math.sin(t * 9.1 + 4.1 * k) * .4;
  const VIEW = {road: {d: 1250, down: 9, base: 0}, berm: {d: 1900, down: 4.5, base: .8}};
  function sight(t, wide = shape()) {
    const road = t < CUT, {d, down, base} = road ? VIEW.road : VIEW.berm, a = down * Math.PI / 180, jolt = .03 + .1 * glare(t);
    if (road) look.set(read(roadX, t), base + read(roadY, t), ROAD); else look.set(150 + read(bermX, t), base + .35 + read(bermY, t), -90);
    look.x += jolt * shake(t, 1); look.y += jolt * .7 * shake(t, 5);
    // The aircraft itself drifts far less than its sight swings.
    eyeA.set((road ? 26 : 149) + (look.x - (road ? 26 : 149)) * .25, look.y + d * Math.sin(a), look.z + d * Math.cos(a));
    const lean = -(road ? -1.6 : read(roll, t)) * Math.PI / 180;
    camera.fov = road ? .516 : .52; camera.aspect = wide; if (wide < 4 / 3) camera.fov *= Math.min(1.75, 4 / 3 / wide); camera.near = d - 260; camera.far = d + 420;
    camera.position.copy(eyeA); camera.up.set(0, 1, 0); camera.lookAt(look); camera.rotateZ(lean); camera.up.copy(up);
    camera.updateProjectionMatrix();
    // The cross does not lie in the middle of the glass.
    camera.projectionMatrix.elements[8] = .0042; camera.projectionMatrix.elements[9] = .1528;
    camera.projectionMatrixInverse.copy(camera.projectionMatrix).invert(); camera.updateMatrixWorld();
  }

  // Where each round met something: the picture of that moment, looked back through.
  const ray = new T.Raycaster(), targets = [...lorries, ...guns, flak]; place(FIRST + .4); scene.updateMatrixWorld(true);
  for (const h of HITS) {
    sight(h.t, 4 / 3);
    ray.setFromCamera(new T.Vector2(h.x / 160 - 1, 1 - h.y / 120), camera); ray.near = 0; ray.far = 3000;
    const o = ray.ray.origin, r = ray.ray.direction; let far = -o.y / r.y;
    for (let s = (o.y - 9) / -r.y; s < far + 90; s += .25) if (o.y + r.y * s < ground(o.x + r.x * s, o.z + r.z * s)) { far = s; break; }
    const met = h.kind === 'earth' ? null : ray.intersectObjects(targets, true).find(m => m.distance < far);
    h.on = met && targets.find(x => { let p = met.object; while (p && p !== x) p = p.parent; return p; });
    if (met) far = met.distance; else if (h.kind !== 'earth') {
      // Past everything: it burst against the nearest of them at that height.
      far = (o.z - (h.t < CUT ? ROAD : -90)) / -r.z;
    }
    h.p = V(o.x + r.x * far, 0, o.z + r.z * far); h.p.y = Math.max(ground(h.p.x, h.p.z) + .05, o.y + r.y * far);
  }


  // Who is near enough to any of it to be hurt, and how: metres in which nobody lives, by kind and size.
  const REACH = {hit: .5, earth: .6, blow: .95, flame: .95, fuel: 1.2};
  story.settle([...HITS.filter(h => h.p.y < ground(h.p.x, h.p.z) + 4.2).map(h => [FIRST + h.t, h.p.x, h.p.z, (h.kind === 'fuel' && h.t > CUT ? 2.3 : REACH[h.kind]) * h.size]), ...REGISTRY.desertDumps.map(d => [d.t + d.whole, ...d.at, d.size * .75])]);

  // ---- the guns under the noses -------------------------------------------
  // The lead's rounds leave while they are still a second and a half from where they land; the
  // second one's are laid out along the bank. Each has its place, so the gun can look there first.
  const rounds = [];
  for (const [d, list, who] of [[1250, HITS.filter(h => h.t < CUT), 0], [1900, HITS.filter(h => h.t > CUT), 1]]) {
    const flight = d / 805; let group = [];
    const run = () => { if (group.length) for (let t = group[0].t - flight; t <= group.at(-1).t - flight + .2; t += .096) { const h = group.findLast(g => g.t - flight <= t + .05) || group[0]; rounds.push({t: FIRST + t, who, p: h.p, done: false}); } group = []; };
    for (const h of list) { if (group.length && h.t - group.at(-1).t > .72) run(); group.push(h); }
    run();
  }
  for (const s of story.strafes) for (let k = 0; k * .096 < s.long; k++) {
    const u = k * .096 / s.long, [x, z] = story.along(s, u), p = V(x + (rng() - .5) * 1.5, 0, z + (rng() - .5) * 2.6), hit = s.t + k * .096; p.y = ground(p.x, p.z);
    const h = story.helicopter(1, hit - .5), far = Math.hypot(h.x - p.x, h.y - p.y, h.z - p.z); rounds.push({t: hit - far / 805, who: 1, p, hit, done: false, down: false});
  }
  rounds.sort((a, b) => a.t - b.t);
  aimed = (i, w) => {
    const next = rounds.find(r => r.who === i && r.t >= w - .02), last = rounds.findLast(r => r.who === i && r.t < w), r = next && (next.t - w < 2.6 || !last) ? next : last && w - last.t < 1.5 ? last : next && next.t - w < 5 ? next : null;
    if (r) return r.p; const m = story.missiles.find(m => m.from === i && w > m.t - 2.4 && w < m.to + .3); if (m) return V(m.x, 2, ROAD);
    return i && w > story.RUN ? V(30, 0, -30) : i && w > FIRST - 6 ? flak.position : null;
  };

  const char = (o, to) => { if (o) o.userData.rig.want = Math.max(o.userData.rig.want || 0, to); };
  const ear = new T.PerspectiveCamera(), away = V(0, 0, 0), tmp = V(0, 0, 0), dir = V(0, 0, 0);
  let view = {look: 'lens'};
  // Things that follow a little later: [how long yet, what].
  const later = [], soon = (t, act) => later.push([t, act]), waves = []; let stirred = 0;
  // The blow of a blast through the air and over the ground: a front that bends what is seen through
  // it, a wall of sand that it drives outwards, and what the wall leaves hanging. `size` 2 is a shell, 9 a missile.
  function shock(p, size, tone = 3) {
    waves.push({p: p.clone(), age: 0, size}); while (waves.length > 5) waves.shift();
    // In the sight the gunner has to go on seeing what he shoots at.
    const clear_ = view.look === 'tube' ? .45 : 1, n = Math.round(Math.min(110, 16 + 11 * size) * (.4 + .6 * clear_)), speed = 9 + 6.5 * Math.sqrt(size), turn = rng() * 6.283;
    for (let i = 0; i < n; i++) {
      // Not a ring from a compass: it runs further here than there, in a few great tongues.
      const a = i / n * 6.283 + .2 * rng(), far = .62 + .3 * Math.sin(a * 3 + turn) * Math.sin(a * 5 + 2 * turn) + .35 * rng(), v = speed * far, x = p.x + Math.cos(a) * size * .35, z = p.z + Math.sin(a) * size * .35;
      dust.puff(x, ground(x, z) + .15 + .2 * rng(), z, Math.cos(a) * v, .5 + 1.3 * rng() * Math.sqrt(size) * .6, Math.sin(a) * v, .35 + .10 * size * rng(), .8 + .17 * size + .4 * rng(), (2.2 + .35 * size + 1.8 * rng()) * (.4 + .6 * clear_), 0, .5 * (.3 + .7 * clear_), {drag: 1.35, tone: rng() < .3 ? 2 : tone});
    }
    // What stays: a bank of it as wide as the wall ran, that the wind takes away.
    soon(.35, () => { for (let i = 0; i < n * .7; i++) { const a = rng() * 6.283, r = speed * .62 * Math.sqrt(rng()), x = p.x + Math.cos(a) * r, z = p.z + Math.sin(a) * r; dust.puff(x, ground(x, z) + .3 + .5 * rng(), z, Math.cos(a) * 2.4 + rng() - .5, .3 + .9 * rng() ** 2 * Math.sqrt(size), Math.sin(a) * 2.4, .8 + .14 * size, .75 + .13 * size, (4.5 + .6 * size + 3 * rng()) * clear_, 0, (.30 + .10 * rng()) * clear_, {tone}); } });
    const away_ = p.distanceTo(eye); soon(away_ / 150, () => { jolt = Math.max(jolt, hold(.16 * size * (1 - away_ / (30 + 14 * size)))); stirred = Math.max(stirred, hold(.14 * size * (1 - away_ / (40 + 16 * size)))); });
  }
  // How the ground goes up. Each has a shape of its own, thrown the way the round was going.
  const STYLES = {
    // Fingers of black earth that shoot up, slow, and fall back.
    crown(p, s) { const n = 6 + Math.floor(4 * rng()); for (let i = 0; i < n; i++) { const a = rng() * 6.283, lean = .08 + .42 * rng(), v = (6.5 + 5 * rng()) * Math.sqrt(s); for (let k = 0; k < 13; k++) { const u = (k + .4 + rng()) / 13, w = v * (.2 + .8 * u); debris.puff(p.x, p.y + .1, p.z, Math.cos(a) * lean * w, w, Math.sin(a) * lean * w, s * .13 * (1.5 - u), s * .24 * (1.5 - u), .9 + .7 * rng() + .7 * (1 - u), k > 11 ? .4 * rng() : 0, .85, {tone: 2, fall: 8.5, drag: .5}); } } billow(p, s * .4, 9, 2.4, .6, 2); },
    // It comes in low: nearly all of it is thrown on ahead, in a fan.
    fan(p, s, way) { const at_ = Math.atan2(way.z, way.x); for (let i = 0; i < 44; i++) { const a = at_ + .95 * (rng() + rng() - 1), up = .35 + .65 * rng(), v = (5 + 11 * rng()) * Math.sqrt(s); debris.puff(p.x, p.y + .1, p.z, Math.cos(a) * Math.cos(up) * v, Math.sin(up) * v, Math.sin(a) * Math.cos(up) * v, s * (.10 + .12 * rng()), s * (.26 + .2 * rng()), (1.3 + 1.6 * rng()) * (1 - .5 * hold(up) * hold(v / 16 / Math.sqrt(s))), i < 5 ? .7 : 0, .62, {tone: i % 3 ? 2 : 3, fall: 5.5, drag: .9}); } },
    // Hard ground: a flat skirt and a short white flash, hardly anything goes up.
    skirt(p, s) { for (let i = 0; i < 40; i++) { const a = rng() * 6.283, v = (8 + 9 * rng()) * Math.sqrt(s); dust.puff(p.x, p.y + .15, p.z, Math.cos(a) * v, .5 + 2.4 * rng() ** 2, Math.sin(a) * v, s * .12, s * (.24 + .14 * rng()), 1.8 + 2 * rng(), 0, .6, {drag: 2.1, tone: i % 4 ? 0 : 4}); } billow(p, s * .32, 7, 3.4, .5, 4); },
    // Powder and fuses: a pale burst with streamers out of it.
    streamers(p, s) { for (let i = 0; i < 9; i++) { const a = rng() * 6.283, up = .25 + 1.1 * rng(), v = (9 + 9 * rng()) * Math.sqrt(s) * .8; for (let k = 0; k < 18; k++) { const w = v * (.10 + .052 * (k + .6 * rng())); debris.puff(p.x, p.y + .4, p.z, Math.cos(a) * Math.cos(up) * w, Math.sin(up) * w, Math.sin(a) * Math.cos(up) * w, s * .06, s * .13 * (1.7 - k / 18), 1.0 + .5 * rng() + .6 * (1 - k / 18), k > 15 ? 1.2 : 0, .6, {tone: 4, fall: 4.6, drag: .45}); } } billow(p, s * .45, 12, 1.6, .55, 4); },
    // Fuel: a ball that rolls up on its own stalk and goes black from the outside.
    ball(p, s) { for (let i = 0; i < 46; i++) { const a = rng() * 6.283, u = rng(), top = u > .4, r = s * (top ? .75 * Math.sqrt(rng()) : .22); debris.puff(p.x + Math.cos(a) * r, p.y + s * (top ? .5 : .1), p.z + Math.sin(a) * r, Math.cos(a) * (top ? 2.2 : .4), top ? 4.6 + 2.2 * rng() : 1 + 4 * u, Math.sin(a) * (top ? 2.2 : .4), s * (.22 + .16 * rng()), s * (.22 + .16 * rng()), 3.4 + 3.4 * rng(), top && rng() < .5 ? .9 : .2, .85, {tone: 1, blown: -1.8, drag: .5}); } }
  };
  // Which way a round of the first machine was going when it came down at `p`; `from` 1 the second.
  const inbound = (p, from = 0) => { const o = craft[from].o.position; return V(p.x - o.x, 0, p.z - o.z).normalize(); };
  let last_ = '';
  function strike(h) {
    const {p, size: s, kind} = h, c = p.clone();
    const foot = c.clone(), way = inbound(c); foot.y = ground(c.x, c.z) + .05; foot.z += 1;
    if (kind === 'earth') {
      fire.add(c, s * (1.2 + rng()), 'dust', {tone: rng() < .5 ? EARTH : CLAY, linger: 1.5 + rng(), drift: way.x * .9 - .3});
    } else {
      fire.add(c, s * {fuel: .95, blow: .62, hit: .3, flame: .6}[kind], 'burst', {tone: kind === 'fuel' || rng() < .3 ? OIL : rng() < .4 ? ASH : EARTH, bare: true, brief: kind === 'fuel' ? 3.2 : 1.7 + rng(), drift: -.25});
      fire.add(foot, s * 1.7, 'dust', {tone: SAND, linger: 2.6, drift: -.35});
      billow(c, s * .45, kind === 'hit' ? 7 : 11, kind === 'hit' ? 1.6 : 2.8, .55, rng() < .5 ? 1 : 0);
    }
    // One shape after another, never the same twice running.
    const some = {earth: ['crown', 'fan', 'skirt'], hit: ['skirt', 'fan'], blow: ['streamers', 'crown', 'ball', 'fan'], flame: ['ball'], fuel: ['ball']}[kind].filter(n => n !== last_), pick = some[Math.floor(rng() * some.length)] || last_; last_ = pick;
    STYLES[pick](foot, s * (kind === 'fuel' ? 1.25 : kind === 'hit' ? .62 : .95), way);
    if (kind === 'blow' && rng() < .55) soon(.16 + .3 * rng(), () => { const q = c.clone().add(V(3 * (rng() - .5), .4, 2 * rng())); flare(q, s * .5, .3); STYLES[rng() < .5 ? 'streamers' : 'crown'](q, s * .55, way); });
    if (kind !== 'hit' || s > 1.9) shock(foot, kind === 'fuel' ? 6 : s * (kind === 'hit' ? .8 : 1.25));
    const front = c.clone().add(V(0, 0, 1.2));
    if (kind === 'fuel') flare(front, 2.7, 1.5, 1); else if (kind === 'flame') flare(front, 1.7, 1.3, .8); else flare(front, s * (kind === 'blow' ? .8 : kind === 'hit' ? .52 : .3), kind === 'blow' ? .42 : .2);
    if (c.y < ground(c.x, c.z) + .6) { scorch(c, .7 + .55 * s); shot_.hole(c.x, c.z, .3 + .16 * s, way); }
    for (let i = 0; i < 2; i++) shot_.hole(c.x + 3 * (rng() - .5), ROAD * +(h.t < CUT) - 90 * +(h.t > CUT) + 5 * (rng() - .3), .22 + .14 * rng(), way);
    // The big ones dig; what they stand beside jumps on its springs, is pushed away and rocks itself still.
    if (kind === 'fuel') crater(c.x + 1.6, (h.t > CUT ? -86.2 : ROAD + 2.9), 2.3, way, .25); else if (kind === 'earth' && s > 2.2 || kind === 'blow' && s > 2.3) crater(c.x + .8, h.t < CUT ? ROAD + 2.6 + rng() : -90 + 3.4 + rng(), .55 * s, way, .6 + .35 * rng());
    shot_.blast(c, REACH[kind] * s * 1.6);
    if (h.on) { const big = {hit: .35, earth: .2, blow: .8, flame: 1, fuel: 1.5}[kind] * s / 2.4, way = rng() < .5 ? -1 : 1, heavy = lorries.includes(h.on) ? 1 : .5; knock(h.on, FIRST + h.t, {lift: big > .6 ? 1.7 * big * heavy : 0, x: .10 * big * way * heavy, z: -.34 * big * heavy, yaw: .05 * big * way * heavy, roll: -.07 * big * heavy, pitch: .05 * big * way * heavy, shiver: .045 * big * heavy}); }
    debris.launch(c, .3 * s, kind === 'hit' || kind === 'earth' ? 1 : 3);
    splinter(c, kind === 'earth' ? 3 : Math.round(3 + 3 * s), 5 + 2.4 * s);
    flash.position.copy(c).add(V(0, 2.2, 1.6)); flash.userData.power = GLARE[kind] * 60;
    char(h.on, kind === 'fuel' ? .85 : (h.on?.userData.rig.want || 0) + .13);
    // In the sight it comes over the wire, as if from close by; on the ground from where it is.
    if (view.look === 'tube') away.set((h.x - 160) * .05, 0, -16 - 2 * rng()); else away.copy(c);
    sfx.play(kind === 'fuel' ? 'huge' : s > 2.1 ? 'blast' : 'pop', away, {gain: (kind === 'fuel' ? .5 : .34 + .07 * s) * (view.look === 'tube' ? 1 : 2), pitch: .74 + .1 * rng()});
    if (kind !== 'earth' && rng() > .5) sfx.play('metal', away, {gain: .8, delay: .1});
  }
  // No two fires smoke alike. `oil` rolls up thick and black and leans over with the wind, `rags` draws a
  // thin grey ribbon, `tyres` comes in great dirty gulps, `earth` crawls away brown along the ground.
  const smoulder = (kind, from, to, x, y, z, size) => Array.from({length: Math.floor((to - from) / .19)}, (_, i) => [from + i * .19, () => {
    const p = V(x + .5 * size * Math.sin(i * 1.7), y, z), t = i * .19, r = () => rng() - .5, lick = (every, k) => { if (i % every === 0) flare(V(x + .6 * Math.sin(i * 2.9), y + .1, z + 1), k * size, .5); };
    if (kind === 'oil') { for (let n = 0; n < 3; n++) debris.puff(p.x + size * r(), p.y + size * .4 * rng(), p.z + size * .8 * r(), 1.2 * r(), 3.6 + 2.6 * rng(), 1.2 * r(), size * (.30 + .25 * rng()), size * (.42 + .3 * rng()), 6 + 3.5 * rng(), n ? 0 : .3, .86, {tone: 1, blown: -2.2 - 1.6 * rng(), drag: .3}); lick(3, .42); }
    else if (kind === 'rags') { const s = Math.sin(t * .9) + .5 * Math.sin(t * 2.3); debris.puff(p.x + .25 * r(), p.y, p.z + .25 * r(), .5 * s, 2.1 + .5 * rng(), .3 * Math.cos(t * 1.3), size * .22, size * (.30 + .14 * rng()), 5 + 2 * rng(), 0, .44, {tone: 4, blown: -.9 + .4 * s}); if (rng() < .3) debris.puff(p.x + r(), p.y, p.z + r(), r(), 1.4, r(), size * .3, size * .5, 3.4, 0, .38, {tone: 5}); lick(7, .34); }
    else if (kind === 'tyres') { const gulp = Math.max(0, Math.sin(t * 2.6)) ** 3; for (let n = 0; n < 1 + Math.round(5 * gulp); n++) debris.puff(p.x + size * r(), p.y, p.z + size * r(), 2.4 * r(), 2.4 + 6.5 * gulp * (.4 + .6 * rng()), 2 * r(), size * (.22 + .3 * gulp * rng()), size * (.34 + .34 * rng()), 3.4 + 3.6 * rng(), gulp * .5 * rng(), .5 + .3 * gulp, {tone: n % 3 ? 1 : 5, blown: -1.2 - rng()}); if (gulp > .5) lick(2, .5); }
    else for (let n = 0; n < 2; n++) debris.puff(p.x + size * r(), p.y - .9, p.z + size * r(), -1.4 + r(), .5 + .9 * rng(), .8 * r(), size * .4, size * (.55 + .3 * rng()), 5 + 3 * rng(), 0, .46, {tone: n ? 5 : 2, blown: -3.4 - 1.4 * rng()});
  }]);
  // What the hits leave behind, each once: seconds after the first round.
  const lay = (o, x) => { o.userData.hit = true; o.userData.laid = x; o.userData.rig.gun.rotation.x = x; };
  // A missile strikes: far more than a shell, and what was on the lorry goes with it.
  function hammer(x, on) {
    const c = V(x, 1.9, ROAD), foot = V(x, ground(x, ROAD) + .1, ROAD + 1.5);
    fire.add(V(x, ground(x, ROAD) + .3, ROAD), 3.4, 'burst', {tone: OIL, bare: true, brief: 4.5, drift: -.5}); fire.add(foot, 6.5, 'dust', {tone: SAND, linger: 4, drift: -.5});
    flare(c.clone().add(V(0, 1.6, 0)), 5, .8, 1); flare(c, 4.6, .22); billow(c, 3.4, 26, 5, .7, x > 100 ? 1 : 5); debris.launch(c, 1.4, 9); splinter(c, 22, 17); crater(x - .9, ROAD + 3.3, 3.5, inbound(c), .55); shot_.blast(c, 9); shock(foot, 9);
    if (x > 100) { STYLES.ball(foot, 5.2); soon(.5, () => { const q = foot.clone().add(V(-2.6, .6, .8)); fire.add(q, 1.7, 'burst', {tone: OIL, bare: true, brief: 3, drift: -.6}); flare(q, 2.6, .7, 1); STYLES.streamers(q, 2.6, inbound(q)); shock(q, 3); }); }
    else { STYLES.crown(foot, 4.2); STYLES.streamers(foot, 3.4); soon(.28, () => { const q = foot.clone().add(V(3.2, .4, .4)); flare(q, 2.2, .3); STYLES.fan(q, 3, V(1, 0, .3).normalize()); }); }
    for (let i = 0; i < 9; i++) shot_.hole(x + 13 * (rng() - .5), ROAD + 9 * (rng() - .4), .18 + .2 * rng(), inbound(c));
    const cloth = new T.Color(.30, .28, .2); for (let i = 0; i < 46; i++) { const a = rng() * 6.28, r = 3 + 8 * rng(); shot_.shred(V(x + 3 * (rng() - .5), 3, ROAD + rng() - .5), V(Math.cos(a) * r, 7 + 9 * rng(), Math.sin(a) * r), .12 + .5 * rng() ** 2, cloth); }
    flash.position.copy(c).add(V(0, 4, 3)); flash.userData.power = 420; char(on, 1); jolt = Math.max(jolt, 1.2 * hold(1.4 - c.distanceTo(eye) / 90));
    knock(on, world, {lift: 5.2, x: x > 100 ? 1.5 : -1.3, z: -2.1, yaw: x > 100 ? .30 : -.24, roll: -.42, pitch: x > 100 ? .16 : -.13, rest: -.05, shiver: .09});
    for (const o of targets) if (o !== on && o !== flak) { const far = Math.abs(o.position.x - x); if (far < 60) knock(o, world, {shiver: .05 * (1 - far / 60), z: -.12 * (1 - far / 60)}); }
    slack(on, -2.9, 1, 13);
    sfx.play('huge', c, {gain: 1.6, pitch: .8}); sfx.play('metal', c, {gain: 1.2, delay: .3});
  }
  // The howitzer goes off: a tongue at the muzzle, two jets back from its brake, and then the
  // whole place is gone in the dust that the blow lifts off the ground.
  function thunder() {
    const g = guns[0].userData.rig.gun, m = g.localToWorld(V(0, 0, 3.9)), way = dir.set(0, 0, 1).transformDirection(g.matrixWorld).clone(), side = V(way.z, 0, -way.x).normalize();
    flare(m.clone().addScaledVector(way, 1.2), 2.6, .16); flare(m.clone().addScaledVector(way, 2.8), 1.7, .1); shot_.fire(m, way, {speed: 690, glow: 0, flash: 3.4});
    for (const s of [-1, 1]) { shot_.fire(m, side.clone().multiplyScalar(s).addScaledVector(way, -.5), {glow: 0, flash: 1.7}); for (let i = 0; i < 16; i++) { const v = 26 * rng(); debris.puff(m.x, m.y, m.z, side.x * s * v - way.x * v * .5, .6 * rng() + v * .02, side.z * s * v - way.z * v * .5, .35, 1.4 + rng(), 1.6 + 2 * rng(), i < 3 ? .5 : 0, .4); } }
    for (let i = 0; i < 26; i++) { const v = 34 * rng(); debris.puff(m.x, m.y, m.z, way.x * v + 2 * (rng() - .5), way.y * v, way.z * v + 2 * (rng() - .5), .4, 1.8 + rng(), 2 + 2.6 * rng(), i < 5 ? .7 : 0, .42); }
    // Dust: a skirt that runs outwards along the ground, and what stays hanging in it.
    for (let i = 0; i < 150; i++) { const a = rng() * 6.283, r = 1 + 6 * rng() ** .6, v = 11 * rng() + 3; dust.puff(7.9 + 1.6 + Math.cos(a) * r, .2 + .3 * rng(), ROAD + Math.sin(a) * r, Math.cos(a) * v, .4 + 1.9 * rng() ** 2, Math.sin(a) * v, .5 + .5 * rng(), 1.1 + 1.1 * rng(), 5 + 5.5 * rng(), 0, .30 + .22 * rng()); }
    fire.add(V(12.4, .1, ROAD), 4.6, 'dust', {tone: SAND, linger: 5, drift: -.4}); flash.position.copy(m); flash.userData.power = 260; waves.push({p: m.clone(), age: 0, size: 6}); jolt = 1; stirred = .8;
    sfx.play('main', m, {gain: 1.7, pitch: .86}); sfx.play('huge', m, {gain: .55, pitch: 1.2, delay: .04}); sfx.play('rain', m, {gain: 1.4, delay: .9});
  }
  const muzzle = (() => { const b = new T.Box3(), g = flak.userData.rig.tube; let z = 0; g.traverse(o => { if (o.isMesh) { o.geometry.computeBoundingBox(); b.copy(o.geometry.boundingBox); z = Math.max(z, b.max.z); } }); return V(0, 0, z); })();
  function answer(n) {
    const g = flak.userData.rig.tube, from = g.localToWorld(muzzle.clone()), way = V(0, 0, 1).transformDirection(g.matrixWorld);
    flare(from, 1.1, .08); shot_.fire(from, way, {speed: 880, glow: 2.2, wide: .05, flash: 1.9, life: 2.6, tail: .014}); flash.position.copy(from); flash.userData.power = 90; jolt = Math.max(jolt, .35);
    for (let i = 0; i < 14; i++) dust.puff(from.x + 3 * (rng() - .5), ground(from.x, from.z) + .3, from.z - 1 + 3 * rng(), 6 * (rng() - .5), .8 * rng(), 5 * rng(), .7, 1.5, 2.6 + rng(), 0, .32); for (let i = 0; i < 6; i++) debris.puff(from.x, from.y, from.z, way.x * 14 * rng(), way.y * 14 * rng(), way.z * 14 * rng(), .22, 1, 1 + rng(), i ? 0 : .5, .4);
    const b = flak.userData.rig.gun.localToWorld(V(-.5, .02, -.5)); shot_.eject(b, V(-2.6 - rng(), 1.3, -1.4), 2.6); sfx.play('metal', b, {gain: 1, delay: .55});
    sfx.play('heavy', from, {gain: 1.5, pitch: .62}); sfx.play('cannon', from, {gain: .9, pitch: .7});
  }
  // The missiles: each drops its clamp, burns off its rail and climbs away before it tips over.
  const whole = rig => { const m = new T.Group(); rig.children.forEach(o => { const c = o.clone(); m.add(c); }); m.visible = false; scene.add(m); return m; };
  const shells = story.missiles.map(s => ({...s, m: whole(craft[s.from].rig[s.rail]), left: false}));
  const rockets = story.rockets.map(s => { const m = new T.Mesh(new T.LatheGeometry([[0, .7], [.02, .66], [.035, .52], [.035, -.7], [0, -.7]].map(([x, y]) => new T.Vector2(x, y)), 10).rotateX(W), new T.MeshStandardMaterial({color: 0x4b4c3d, roughness: 1, ...kit.patina})); m.visible = false; scene.add(m); return {...s, m, left: false, to: 0}; });
  const burner = (p, way, size) => shot_.fire(p, way.clone().negate(), {glow: 0, flash: size});
  function guide(w, dt) {
    for (const s of shells) {
      const u = w - s.t, c = craft[s.from], part = c.rig[s.rail], long = s.to - s.t; part.visible = u < 0; s.m.visible = u >= 0 && u < long; if (!s.m.visible) continue;
      if (!s.left) { // light, a shudder through the airframe, and the blast back past the wing
        s.left = true; part.updateWorldMatrix(true, false); part.getWorldPosition(s.a = V(0, 0, 0)); part.getWorldQuaternion(s.q = new T.Quaternion()); s.way = V(0, 0, 1).applyQuaternion(s.q); c.kick = s.rail[0] === 'l' ? .035 : -.035; s.m.position.copy(s.a);
        for (let i = 0; i < 46; i++) { const v = 30 * rng(); (i < 3 ? debris : dust).puff(s.a.x, s.a.y, s.a.z, -s.way.x * v + 3 * (rng() - .5), -s.way.y * v + 2 * (rng() - .5), -s.way.z * v + 3 * (rng() - .5), .16, .8 + .6 * rng(), 1.1 + 1.6 * rng(), i < 3 ? .5 : 0, .42); }
        flash.position.copy(s.a); flash.userData.power = 60; sfx.play('desertLaunch', s.a, {gain: 1.6});
      }
      const was = s.m.position.clone(), k = hold(u / long), b = V(s.x, 2, ROAD), far = 9 * u + 70 * u * u, on = ease(hold((u - .25) / 1.5)); tmp.copy(s.a).addScaledVector(s.way, far); s.m.position.lerpVectors(s.a, b, k * k * .3 + k * .7); s.m.position.y += 70 * Math.sin(Math.PI * Math.min(1, k * 1.05)) * (1 - k); s.m.position.lerpVectors(tmp, s.m.position.clone(), on);
      const back = s.m.position.clone().sub(was), far_ = back.length(); if (far_ > .001 && dt < .2) { s.m.quaternion.setFromUnitVectors(V(0, 0, 1), back.clone().normalize()); dir.copy(back).normalize(); if (u < 1.9) burner(s.m.position.clone().addScaledVector(dir, -.85), dir, 1 + .4 * rng()); const n = Math.min(24, Math.ceil(far_ / .9)); if (u < 2.6) for (let i = 0; i < n; i++) { const q = was.clone().addScaledVector(back, i / n).addScaledVector(dir, -1); debris.puff(q.x, q.y, q.z, 0, .15, 0, .14, .42, 1.3 + rng(), 0, .3); } }
    }
    for (const s of rockets) {
      const u = w - s.t; if (u < 0 || s.done) { s.m.visible = false; continue; } if (u > 4) continue;
      if (!s.left) { s.left = true; const o = craft[1].o; s.a = o.localToWorld(V(s.side * 2.4, 1.4, 3)); s.b = V(s.x, ground(s.x, s.z), s.z); s.far = s.a.distanceTo(s.b); s.way = s.b.clone().sub(s.a).normalize(); s.m.quaternion.setFromUnitVectors(V(0, 0, 1), s.way); sfx.play('desertLaunch', s.a, {gain: .9, pitch: 1.5}); craft[1].kick = s.side * .012;
        for (let i = 0; i < 16; i++) { const v = 24 * rng(); debris.puff(s.a.x, s.a.y, s.a.z, -s.way.x * v, -s.way.y * v + rng(), -s.way.z * v, .12, .6, .7 + rng(), i < 4 ? 1 : 0, .36); } }
      const far = Math.min(s.far, 70 * u + 190 * u * u); if (far >= s.far) { s.done = true; s.m.visible = false; rocketed(s.b); continue; }
      const was = s.m.visible ? s.m.position.clone() : s.a.clone(); s.m.visible = true; s.m.position.copy(s.a).addScaledVector(s.way, far); if (dt < .2) { burner(s.m.position.clone().addScaledVector(s.way, -.8), s.way, .7); const n = Math.min(12, Math.ceil(was.distanceTo(s.m.position) / 1.6)); for (let i = 0; i < n; i++) { tmp.lerpVectors(was, s.m.position, i / n); debris.puff(tmp.x, tmp.y, tmp.z, 0, .1, 0, .08, .3, .8 + .6 * rng(), 0, .26); } }
    }
  }
  let salvo_ = 0;
  const fuel = REGISTRY.desertFuel(T, {kit, scene, ground, tent, clock: () => world, men: troop.filter(q => q.m.alight), fx: {
    scorch: (p, r) => scorch(p, r),
    flare: (p, size, life, climb) => flare(p, size, life, climb, 1), shock, splinter, puff: debris.puff, dust: dust.puff, sound: (...a) => sfx.play(...a), blast: (p, r) => shot_.blast(p, r), fireball: (p, s) => STYLES.ball(p, s),
    light(p, power) { flash.position.copy(p); flash.userData.power = Math.max(flash.userData.power || 0, power); jolt = Math.max(jolt, power * .0024 * hold(1.2 - p.distanceTo(eye) / 80)); },
    great(p, s) {
      fire.add(p.clone().add(V(0, .3, 0)), s * .52, 'burst', {tone: OIL, bare: true, brief: 4.6, drift: -.5}); fire.add(p, s * 1.1, 'dust', {tone: SAND, linger: 4, drift: -.5});
      shock(p, s * 1.45); crater(p.x, p.z, s * .36, V(1, 0, -.3).normalize(), .15); scorch(p, s * .8); splinter(p, 14, 17); debris.launch(p, 1.2, 9); shot_.blast(p, s * 1.3); soon(.3, () => STYLES.streamers(p, s * .55));
      flash.position.copy(p).add(V(0, 4, 2)); flash.userData.power = 520; jolt = Math.max(jolt, 1.3 * hold(1.4 - p.distanceTo(eye) / 90));
      for (const o of targets) { const far = o.position.distanceTo(p); if (far < 34) knock(o, world, {shiver: .07 * (1 - far / 34), roll: -.05 * (1 - far / 34), lift: 0, x: .1 * Math.sign(o.position.x - p.x) * (1 - far / 34)}); }
      sfx.play('huge', p, {gain: 1.7, pitch: .72}); sfx.play('rain', p, {gain: 1.2, delay: 1.1});
    }
  }});
  function rocketed(p) {
    fire.add(p.clone().add(V(0, .4, 0)), 1.5, 'burst', {tone: rng() < .5 ? EARTH : ASH, bare: true, brief: 2 + rng(), drift: -.4}); fire.add(p, 2.6 + 1.6 * rng(), 'dust', {tone: rng() < .5 ? SAND : CLAY, linger: 3.4, drift: -.45}); const way = inbound(p, 1); STYLES[['fan', 'crown', 'streamers', 'fan', 'skirt'][salvo_++ % 5]](p, 2.6, way); shock(p, 3.4); flare(p.clone().add(V(0, .8, 0)), 1.6, .16); billow(p, 1.1, 10, 6, .6, 2); debris.launch(p, .8, 9); splinter(p, 7, 13); crater(p.x, p.z, 1.5 + .7 * rng(), way, .7 + .29 * rng()); shot_.blast(p, 5);
    flash.position.copy(p).add(V(0, 2, 0)); flash.userData.power = 160; jolt = Math.max(jolt, .5 * hold(1 - p.distanceTo(eye) / 60)); sfx.play('blast', p, {gain: 1.3, pitch: .9 + .2 * rng()});
  }
  const turns = [
    [1.4, () => slack(first, -2.7, 1, 21)], [2.05, () => { first.userData.lean = .035; char(guns[0], .1); }],
    [9.7, () => { guns[0].userData.lean = -.05; lay(guns[0], -.2); char(guns[0], .5); }],
    [13.2, () => slack(third, -2.6, 1, 34)], [13.9, () => { third.userData.lean = -.04; char(third, .7); lay(guns[1], -.12); char(guns[1], .35); }],
    [26.2, () => lay(flak, -.5)], [30.9, () => { flak.userData.lean = .07; lay(flak, -.28); char(flak, .6); }],
    [33.9, () => { lay(flak, .05); char(flak, 1); }],
    [34.2, () => fire.add(V(150.4, 2.2, -90), 1.5, 'burst', {tone: OIL, bare: true, brief: 3.4, drift: -.4})],
    ...fuel.cues.map(([t, act]) => [t - FIRST, act]), ...REGISTRY.desertDumps.flatMap((d, i) => smoulder(['oil', 'tyres', 'oil', 'oil', 'tyres'][i], d.t + d.whole + .8 - FIRST, 100, d.at[0], ground(...d.at) + .4, d.at[1], d.size * .34)),
    ...story.lorries.slice(1).map(({stop}, i) => {
		const brake = stop - 3.4;
		return [brake - FIRST, () => {
			if (view.look === 'lens' && world - brake < .18) {
				const {x} = story.lorry(i + 1, brake);
				sfx.play('lorryBrake', V(x, 1.15, ROAD), {gain: 1.15, pitch: 1 - i * .025});
			}
		}];
	}),
    ...story.missiles.map(s => [s.to - FIRST, () => hammer(s.x, lorries[s.x === 113 ? 4 : 3])]),
    ...story.answers.map((t, i) => [t - FIRST, () => answer(i)]), ...FIRES.map(t => [t - FIRST, thunder]),
    // The breech falls open: smoke, and the case out after it.
    ...story.thrown.map(t => [t - FIRST, () => { const v = bore(.1, hand).clone(); for (let i = 0; i < 14; i++) { const k = 3.5 * rng(); debris.puff(hand.x, hand.y, hand.z, -v.x * k, -v.y * k + .5 * rng(), -v.z * k + .5 * (rng() - .5), .07, .34, 1.4 + 1.6 * rng(), 0, .34); } sfx.play('bolt', hand, {gain: 2, pitch: .5}); sfx.play('metal', hand, {gain: 1.6, pitch: .8, delay: .42}); sfx.play('metal', hand, {gain: .8, pitch: 1.1, delay: .8}); }]),
    ...FIRES.flatMap(f => [[f - 7.3 - FIRST, () => sfx.play('metal', bore(0, hand) && hand, {gain: 1.4, pitch: .6})], [f - 3.9 - FIRST, () => sfx.play('bolt', bore(0, hand) && hand, {gain: 2, pitch: .45})]]),
    ...story.torn.map(k => [k.t - FIRST, () => { const who = troop.find(x => x.m === k.m); who.root.visible = true; shot_.tear(who.body, who.root, k.dx != null ? V(k.dx, 0, k.dz) : V(.2, 0, -1), 1); who.root.visible = false; tmp.copy(who.root.position); if (k.t < story.RUN) shot_.strike(tmp, 1); sfx.play('hit', tmp, {gain: 1.6, pitch: .7}); }]),
    // Thrown down dead: struck as he goes, and what runs out of him where he comes to lie.
    ...story.cast.flatMap(m => { const s = m.steps.find(q => q.t >= m.dead - 1e-6); if (!s || s.act === 'torn' || m.alight) return []; const who = troop.find(x => x.m === m);
      return [[s.t - FIRST, () => { who.body.bones[who.body.B.chest].getWorldPosition(tmp); shot_.gore.burst(tmp, V((s.dx || 0) * 3, 1, (s.dz || -1) * 3), .55); sfx.play('hit', tmp, {gain: 1.2, pitch: .8}); }], [s.t - FIRST + (s.flight || .6) + .3, () => { tmp.copy(who.root.position); shot_.gore.pool(tmp.x, tmp.z, 1); for (let i = 0; i < 7; i++) dust.puff(tmp.x, ground(tmp.x, tmp.z) + .1, tmp.z, 2.4 * (rng() - .5), .5 * rng(), 2.4 * (rng() - .5), .25, .9, 1.6, 0, .3); }]]; }),
    ...story.volleys.map(({m}, i) => [story.volleys[i].t - FIRST, () => volley(m, i)]),
    ...story.cries.map(c => [c.t - FIRST, () => cry(c)]),
    // What goes on burning: smoke by the armful, and a lick of flame now and then.
    ...smoulder('rags', 2.5, 100, 1.6, 1.7, ROAD, 1.5), ...smoulder('earth', 14.2, 100, 54.6, 1.7, ROAD, 1.1), ...smoulder('tyres', 33.95, 100, 150.1, 1.6, -89, 1.5),
    ...smoulder('oil', 22.4, 100, 113.6, 2, ROAD, 2.5), ...smoulder('tyres', 24.8, 100, 84.4, 2, ROAD, 2.1), ...smoulder('rags', 26, 100, 86.6, 1.4, ROAD + 1.6, 1.3)
  ].map(([t, act]) => ({t, act, done: false})).sort((a, b) => a.t - b.t);
  // A rifle goes off: out of its muzzle, where the barrel looks.
  const tip = (() => { const g = kit.make('rifle'), b = new T.Box3().setFromObject(g); let y = 0, n = 0; g.updateMatrixWorld(true); g.traverse(o => { if (!o.isMesh) return; const p = o.geometry.attributes.position; for (let i = 0; i < p.count; i++) if (p.getZ(i) > b.max.z - .02) { y += p.getY(i); n++; } }); return V(0, y / n, b.max.z); })();
  function volley(m, i) {
    const who = troop.find(x => x.m === m); if (!who.root.visible || !who.gun || shot.look === 'tube') return; who.gun.updateWorldMatrix(true, false);
    const from = who.gun.localToWorld(tip.clone()), way = V(0, 0, 1).transformDirection(who.gun.matrixWorld); way.x += (rng() - .5) * .012; way.y += (rng() - .5) * .012;
    shot_.fire(from, way, {speed: 720, glow: i % 3 ? 0 : .75, wide: .008, flash: .17 + .09 * rng(), life: 1.7, tail: .012});
    if (from.distanceTo(eye) < 40) { debris.puff(from.x, from.y, from.z, way.x * 5, way.y * 5, way.z * 5, .05, .3, .5 + .3 * rng(), 0, .2); shot_.eject(who.gun.localToWorld(V(-.02, .06, .1)), V(-way.z * -2.4 + rng() - .5, 1.6 + rng(), -way.x * 2.4 + rng() - .5), .42); if (who.p.act === 'belly') dust.puff(from.x, from.y - .15, from.z, way.x * 3, .3, way.z * 3, .15, .6, 1.1, 0, .3); }
    sfx.play('rifle', from, {gain: .8, pitch: .92});
  }
  function cry(c) { const who = troop.find(x => x.m === c.m); if (who.root.visible && shot.look === 'lens' && sfx.cry) sfx.cry(tmp.copy(who.root.position).add(V(0, 1.6, 0)), c.loud, who.m.k, c.pain || 0); }

  // ---- the film -----------------------------------------------------------
  // [first second of the story, how long, look, what the camera does]. The story runs on
  // within a shot; between two it may leap ahead, or go back to what happened meanwhile elsewhere.
  const wide = new T.PerspectiveCamera(30, 16 / 9, .3, 40000), haze = new T.FogExp2(0xd8bd96, .00021), eye = V(0, 0, 0), aim = V(0, 0, 0), look3 = (a, b, u, to) => to.set(a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, a[2] + (b[2] - a[2]) * u);
  let jolt = 0;
  // A camera carried from one place to another while it turns from one thing to the next; `hand` is how much it shakes.
  const move = (e0, e1, a0, a1, f0, f1 = f0, {hand = .3, light, shimmer = 0, soft = true} = {}) => ({shimmer, light, aim(u) { const k = soft ? ease(u) : u; look3(e0, e1, k, eye); look3(a0, a1, k, aim); return [f0 + (f1 - f0) * k, hand]; }});
  // Beside an aircraft: `by` nought keeps the horizon level, one is bolted to it.
  const chase = (i, from, to, f0, f1, at0 = [0, 1.6, 0], at1 = at0, by = 0) => ({light: 'craft', craft: i, aim(u, w) {
    const o = craft[i].o, k = ease(u); look3(from, to, k, eye); look3(at0, at1, k, aim); if (by) { o.updateMatrixWorld(true); o.localToWorld(eye); o.localToWorld(aim); } else { eye.add(o.position); aim.add(o.position); } return [f0 + (f1 - f0) * k, .25];
  }});
  const SHOTS = [
    // Far off through a long glass: the guns, and dust standing over the road where more come.
    {id: 'far', at: 1, long: 4, ...move([98, 4.6, 62], [92, 6.4, 57], [15, 3.4, -8], [12, 2.4, -7], 15, 10, {hand: .12, shimmer: .00035, light: 60})},
    {id: 'column', at: 12.6, long: 2.6, light: 40, aim(u, w) { const x = story.lorry(1, w).x; eye.set(112, .8, .2); aim.set(x, 1.9, ROAD); return [mix(17, 46, hold(1 - (x - 116) / 60)), .5]; }},
    {id: 'wheels', at: 19.1, long: 3.2, ...move([5.2, 1.42, -7.5], [5.7, 1.5, -7.25], [7.4, 1.06, -5.6], [7.6, 1.24, -5.5], 34, 30, {hand: .3, light: 13})},
    {id: 'jump', at: 25.6, long: 2.7, ...move([38.8, 1.2, -10.4], [38.2, 1.45, -10.5], [31, 1.45, -4.9], [31.8, 1, -4.6], 37, 35, {hand: .4, light: 20})},
    {id: 'unload', at: 40.6, long: 4.4, ...move([44.6, 1.7, 2.4], [43.4, 1.65, 2.9], [34.8, 1.15, -3.6], [38.2, .85, -2.4], 36, 32, {hand: .35, light: 28})},
    // From the loading detail to the first report; the preparations between them are elided.
    {id: 'ram', at: 71.5, long: 2.1, ...move([3.4, 1.9, -11.8], [4.2, 1.8, -11.4], [6.6, 1.1, -4.8], [7, 1.05, -4.9], 37, 34, {hand: .35, light: 18})},
    {id: 'cord', at: 78.47, long: 1.15, ...move([1.4, 1.9, 2.8], [1.9, 1.85, 2.5], [8.4, 1.5, -4.2], [8.4, 1.6, -4.2], 36, 32, {hand: .3, light: 20})},
    {id: 'blast', at: 79.62, long: 1.8, ...move([32, 1.5, 7.5], [32.3, 1.7, 7.8], [9.6, 2.2, -5], [10, 2.8, -5], 38, 40, {hand: .5, light: 32})},
    {id: 'feed', at: 84.2, long: 7.4, look: 'drone'},
    {id: 'skyline', at: 86.3, long: 4.5, ...move([17.6, 1.5, -8.6], [17.4, 1.55, -8.4], [66, 26, 1500], [60, 32, 1500], 17, 7, {hand: .1, shimmer: .0011, light: 45})},
    {id: 'low', at: 93.0, long: 3.5, aim(u, w) { const a = craft[0].o.position, b = craft[1].o.position, k = ease(u); eye.set(a.x + 13 - 3 * k, a.y - 3 + 4 * k, a.z - 30 + 12 * k); aim.set(eye.x - 3, mix(a.y, b.y, .3) + 1.5, eye.z + 40); return [40, .3]; }, light: 'craft', craft: 0},
    {id: 'second', at: 100.2, long: 1.7, ...move([-9, 2.6, 13], [-8.4, 2.7, 13], [7.5, 2.4, -5], [9, 3, -5], 34, 36, {hand: .3, light: 30})},
    {id: 'scatter', at: 109.8, long: 2.2, ...move([24, 1.2, -21], [21, 1.5, -20], [16, 1.2, -8], [17.4, 1.2, -12], 46, 46, {hand: .9, light: 34})},
    {id: 'nose', at: 114.1, long: 3, ...chase(0, [3.4, .5, 9.6], [2.7, .35, 8.6], 33, 30, [0, 1.35, 5.4], [0, 1.2, 5.6], 1)},
    {id: 'sight', at: FIRST, long: 8.5, look: 'tube'},
    {id: 'under', at: FIRST + 8.2, long: 2.2, ...move([19.6, .7, -14], [20.6, .8, -14.6], [8, 1.8, -5], [6, 1.8, -5], 52, 52, {hand: 2.2, light: 30})},
    {id: 'gun', at: 129, long: 2.5, ...chase(0, [2.3, .35, 6.2], [2, .15, 6.5], 42, 38, [0, .75, 4.7], [0, .7, 4.9], 1)},
    {id: 'sight2', at: FIRST + 12.4, long: 3.3, look: 'tube'},
    {id: 'rifles', at: 129.2, long: 3.4, ...move([29.4, .55, -37.6], [29.9, .7, -37.9], [18.4, 1.5, -24], [17.6, 1.6, -24], 33, 30, {hand: 1, light: 26})},
    {id: 'flakfire', at: 133.2, long: 2.5, ...move([158.8, 2.7, -83.8], [158.2, 2.8, -84.2], [149.6, 2.7, -88.6], [149.6, 2.8, -88.4], 41, 39, {hand: 1.2, light: 20})},
    {id: 'dodge', at: 135.4, long: 2, ...chase(1, [-13, 3.6, -13], [-12, 3.4, -14], 36, 34, [0, 2, 0], [0, 2, 0])},
    {id: 'launch', at: 137.0, long: 2, ...chase(0, [-5.4, 1.9, -3.4], [-5.2, 1.8, -3.2], 40, 38, [-1.2, 1.3, 2.5], [-1.2, 1.4, 6], 1)},
    {id: 'impact', at: 138.8, long: 5, ...move([100, 5.6, 27], [97, 7, 29], [111, 3.2, -6], [87, 3, -6], 46, 48, {hand: .8, light: 44})},
    {id: 'sight3', at: FIRST + 25.6, long: 10.4, look: 'tube'},
    // The second one comes down on the men on the bank.
    {id: 'runin', at: 162.2, long: 3.8, ...chase(1, [-9.5, 3.2, 12.5], [-7.5, 2.4, 10.5], 38, 40, [0, 1.7, 0], [0, 1.4, -8])},
    {id: 'rockets', at: 166.3, long: 2.9, ...move([10.6, 4.4, -44.6], [9.6, 5.6, -45.4], [36, 1.6, -27], [38, 2, -26], 46, 48, {hand: 1.8, light: 40})},
    {id: 'stand', at: 169.3, long: 2.6, ...move([84.6, .9, -39.4], [84, 1, -38.8], [75, 1.4, -25], [76, 1.4, -26], 40, 38, {hand: 1, light: 28})},
    {id: 'strafe', at: 171.9, long: 3, ...move([1.6, 1.35, -38.8], [3.4, 1.5, -39.4], [14, 1, -29.5], [30, 1.1, -31], 46, 42, {hand: 1.3, light: 32})},
    {id: 'gun2', at: 175, long: 1.7, ...chase(1, [-2, .2, 5.2], [-1.8, .1, 5.5], 44, 42, [.1, .75, 4.9], [.1, .7, 5.1], 1)},
    {id: 'strafe2', at: 176.3, long: 2.9, ...move([97, 1.2, -38.4], [95, 1.35, -38.9], [76, 1, -30], [80, 1, -31], 46, 44, {hand: 1.4, light: 34})},
    {id: 'over', at: 179.2, long: 4.4, light: 40, aim(u, w) { const o = craft[1].o.position; eye.set(53.5, 1, -46); aim.copy(o).add(V(0, 1.5, 0)); const far = aim.distanceTo(eye); return [mix(52, 26, hold((far - 45) / 160)), 1.1]; }},
    {id: 'quiet', at: 183.4, long: 5.4, ...move([70.5, 4.6, -45], [66, 6.2, -46.5], [56, .2, -27], [50, .4, -25], 46, 46, {hand: .35, light: 26})},
    {id: 'after', at: 197, long: 11, ...move([-14, 11, -58], [-34, 25, -76], [52, 0, -16], [62, 6, -12], 46, 48, {hand: .12, light: 90, shimmer: .0002})}
  ];
  let sum = 0; for (const s of SHOTS) { s.look ??= 'lens'; s.from = sum; sum += s.long; }
  const LENGTH = sum, start = (id, off = 0) => SHOTS.find(s => s.id === id).from + off;
  const shotAt = T_ => SHOTS.findLast(s => T_ >= s.from) || SHOTS[0];
  // Who says what, and when in the film.
  const CALLS = [['found', start('feed', .25)], ['count', start('feed', 4)], ['clear', start('feed', 7.65)], ['copy', start('skyline', 2.8)], ['split', start('low', .2)], ['cover', start('low', 2.1)], ['road', start('nose', .3)],
    ['guns', start('sight', 6.4)], ['flak', start('flakfire', .1)], ['rifle', start('launch', .1)], ['onflak', start('impact', 3)], ['down', start('sight3', 8.4)], ['inhot', start('runin', .2)], ['rockets', start('rockets', .1)], ['breaking', start('over', 2.4)], ['home', start('after', 2.6)]].filter(([id]) => REGISTRY.desertData.radio[id]).map(([id, at]) => ({id, at, done: false, ...REGISTRY.desertData.radio[id]}));

  // A single net cannot carry overlapping calls. Move later cues only as far as necessary.
  let radioFree = 0;
  for (const c of CALLS.sort((a, b) => a.at - b.at)) {
    c.at = Math.max(c.at, radioFree);
    radioFree = c.at + c.long + .09;
  }

  // Music makes room for the first report, regathers on the approach and drops out
  // around the two main impacts. Timing follows the edit rather than the story clock.
  const score = [
		[0, .46], [start('column'), .40], [start('wheels'), .23],
		[start('unload'), .36], [start('ram'), .56], [start('cord'), .25],
		[start('blast') - .13, .045], [start('blast') + .65, .085],
		[start('feed'), .27], [start('skyline'), .62], [start('low'), .88],
		[start('scatter'), 1.12], [start('sight') - .23, .09], [start('sight', .26), .09],
		[start('sight', 1.4), 1.25], [start('flakfire'), 1], [start('dodge'), .58],
		[start('impact') - .26, .04], [start('impact', .32), .08], [start('impact', 1.7), 1.42],
		[start('sight3'), .93], [start('runin'), 1.12], [start('rockets', .6), 1.55],
		[start('over'), .60], [start('quiet'), .15], [start('after'), .38],
		[LENGTH - 3, .28], [LENGTH, 0],
  ];
  function scoreAt(t) {
		const i = score.findIndex(([at]) => at > t);
		if (i < 1)
			return i === 0 ? score[0][1] : score.at(-1)[1];
		const [from, low] = score[i - 1], [to, high] = score[i];
		return mix(low, high, ease((t - from) / (to - from)));
  }

  await begin('sound');
  await sfx.init(null, part); await sfx.add(REGISTRY.desertSounds); await sfx.add(REGISTRY.desertRoad);
  const voices = {};
  if (sfx.ctx) {
		for (const c of CALLS) {
			if (!c.data)
				continue;
			try {
				voices[c.id] = await sfx.ctx.decodeAudioData(Uint8Array.from(atob(c.data), x => x.charCodeAt(0)).buffer);
			} catch {
				console.warn('The radio call "' + c.id + '" cannot be read; its words are shown.');
			}
		}
  }
  await begin('shaders');
  const tube = REGISTRY.gunsight(T, renderer); tube.air.field.value = REGISTRY.weather(T); tube.air.high.value = heights; tube.air.holes.value = pits; tube.air.box.value = box; tube.air.sun.value.copy(dome.material.uniforms.sun.value);

  let passed = false, time = 0, world = SHOTS[0].at, held = V(0, 0, 0), slide = new T.Vector2(), share = 1, shot = SHOTS[0], dusty = 0, frames = 0, iris = 1;
  const lit = V(0, -99, 0);
  function lamp(x, y, z, r, inSight) {
    // One sun for the film, low behind the battery; the tube has its own, higher, as the record shows it.
    const low = V(-.62, .40, -.66).normalize(), off = inSight ? V(-46, 92, -58) : low.clone().multiplyScalar(130), c = sun.shadow.camera;
    sun.target.position.set(x, y, z); sun.position.set(x, y, z).add(off); sun.intensity = inSight ? 3.1 : 4.1; sky.intensity = inSight ? .62 : 1.12; sun.color.set(inSight ? 0xfff1d8 : 0xffdcae);
    if (c.right !== r) { c.left = c.bottom = -r; c.right = c.top = r; c.near = 20; c.far = 300; c.updateProjectionMatrix(); sun.shadow.bias = -.00012; sun.shadow.normalBias = r > 30 ? .035 : .02; }
    // The wide picture: all that stands about, drawn anew only now and then.
    const far = wideSun.shadow.camera, R = 165, cx = hold(x, 10, 120), cz = hold(z, -70, 40), up_ = y > 60 ? y : 0, moved = Math.hypot(lit.x - cx, lit.y - up_, lit.z - cz) > 12;
    if (far.right !== R) { far.left = far.bottom = -R; far.right = far.top = R; far.near = 20; far.far = 620; far.updateProjectionMatrix(); wideSun.shadow.bias = -.0006; wideSun.shadow.normalBias = .12; }
    if (moved) lit.set(up_ ? x : cx, up_, up_ ? z : cz); wideSun.target.position.copy(lit); wideSun.position.copy(lit).addScaledVector(inSight ? off.normalize() : low, 300); if (moved || frames % 4 === 0) wideSun.shadow.needsUpdate = true;
  }
  const feedFrom = V(0, 0, 0), feedAim = V(0, 0, 0);
  function outside(u, w) {
    const [fov, hand_] = shot.aim(u, w), k = hand_ * .012 * eye.distanceTo(aim) * Math.min(1, fov / 40);
    aim.x += k * shake(w * .23, 2); aim.y += k * .8 * shake(w * .23, 7);
    { const j = ((flash.userData.power || 0) * .0006 * hand_ + jolt * .035) * Math.min(1, eye.distanceTo(aim) / 6); if (hand_ > .28) { aim.x += j * shake(w, 3); aim.y += j * shake(w, 8); } }
    if (shot.light !== 'craft') eye.y = Math.max(eye.y, ground(eye.x, eye.z) + .35);
    // A window taller than wide keeps what matters by opening up.
    const a = shape(), open = a < 1.5 ? 2 * Math.atan(Math.tan(fov * Math.PI / 360) * Math.min(1.9, 1.5 / a)) * 180 / Math.PI : fov;
    wide.near = shot.light === 'craft' ? .4 : .15; wide.position.copy(eye); wide.up.set(0, 1, 0); wide.lookAt(aim); wide.fov = open; wide.aspect = a; wide.updateProjectionMatrix(); wide.updateMatrixWorld();
  }
  // The pilotless craft looks first at all of it, then at the gun that fired, then along the column.
  const FEED = [[0, 9, -5, 1.3], [2.8, 9, -5, 1.3], [4.2, 62, -20, 4.6], [6.6, 62, -20, 4.6], [7.8, 149, -88, 1.4], [9.2, 149, -88, 1.4], [10.2, 60, -20, 4.6], [30, 60, -20, 4.6]];
  let zooming = 0;
  function feed(t, w) {
    const i = Math.max(0, FEED.findLastIndex(k => t >= k[0])), a = FEED[i], b = FEED[Math.min(i + 1, FEED.length - 1)], u = a === b ? 0 : ease((t - a[0]) / (b[0] - a[0])); zooming = a[3] !== b[3] || a[1] !== b[1] ? Math.sin(u * Math.PI) : 0;
    const p = story.drone(w); feedFrom.set(p.x, p.y, p.z); feedAim.set(a[1] + (b[1] - a[1]) * u + .7 * Math.sin(t * .9), 0, a[2] + (b[2] - a[2]) * u + .6 * Math.sin(t * 1.3));
    wide.near = 900; wide.position.copy(feedFrom); wide.up.set(0, 1, 0); wide.lookAt(feedAim); wide.fov = Math.exp(Math.log(a[3]) + (Math.log(b[3]) - Math.log(a[3])) * u) * (shape() < 1.2 ? 1.5 : 1) * 1.35; wide.aspect = shape(); wide.updateProjectionMatrix(); wide.updateMatrixWorld();
  }
  const pad = n => String(Math.floor(n)).padStart(2, '0'), hour = w => { const s = 15 * 3600 + 41 * 60 + 12 + w; return [Math.floor(s / 3600), pad(s / 60 % 60), pad(s % 60)]; };
  function figures(t, w) { const [h, m, s] = hour(w); tube.above(w, {boxes: [], lines: ['RPV 07', '22 JAN 91'], right: [`${h}:${m}:${s}`, 'ALT 4750', 'RNG ' + Math.round(feedFrom.distanceTo(feedAim))]}); }

  // The world goes on by dt: what flies, burns and drifts.
  function onward(dt) {
    world += dt; const w = world, t = w - FIRST; jolt *= Math.exp(-dt * 2.2); stirred *= Math.exp(-dt * .45);
    for (let i = later.length - 1; i >= 0; i--) if ((later[i][0] -= dt) <= 0) later.splice(i, 1)[0][1]();
    for (let i = waves.length - 1; i >= 0; i--) if ((waves[i].age += dt) > .7) waves.splice(i, 1);
    for (const r of rounds) if (!r.done && w >= r.t) {
      r.done = true; const c = craft[r.who], near_ = shot.light === 'craft' && shot.craft === r.who; if (w - r.t > .3) continue; c.fired = r.t;
      const from = c.rig.barrel.localToWorld(V(0, -.42, 1.40)), way = V(0, 0, 1).transformDirection(c.rig.barrel.matrixWorld);
      if (view.look !== 'tube') { shot_.fire(from, way, {carry: c.velocity, speed: 805, glow: .5, wide: .016, flash: .62 + .2 * rng(), life: 2.6, tail: .008});
        for (let i = 0; i < (near_ ? 5 : 1); i++) { const k = 9 * rng(); debris.puff(from.x, from.y, from.z, way.x * k + c.velocity.x + rng() - .5, way.y * k + rng() - .7, way.z * k + c.velocity.z + rng() - .5, .06, .34, .3 + .5 * rng(), 0, .2); }
        // Down out of the gun, a hail of brass.
        const q = c.o.quaternion, v = V(-1.1 + .9 * (rng() - .5), -2.4 - 1.2 * rng(), -1.5 + 1.2 * (rng() - .5)).applyQuaternion(q).add(c.velocity); shot_.eject(c.rig.gun.localToWorld(V(-.1, -.34, .06)), v, 1.25); if (near_ && rng() > .4) sfx.play('metal', from, {gain: .3, pitch: 1.9, delay: .12}); }
      if (view.look === 'tube' || near_) { if (view.look === 'tube') away.set(1.5, -2, -9); else away.copy(from); sfx.play('cannon', away, {gain: near_ ? .9 : .62, pitch: 1.05}); if (rng() > .5) sfx.play('heavy', away, {gain: .5, pitch: .8}); }
      else if (r.who && w > story.RUN) sfx.play('cannon', from, {gain: 1.2, pitch: .95});
    }
    for (const r of rounds) if (r.hit && !r.down && w >= r.hit) { r.down = true; if (w - r.hit < .4) { shot_.strike(r.p, 1.1); shot_.blast(r.p, 1.5); sfx.play('pop', r.p, {gain: .9, pitch: 1.1 + .2 * rng()}); if (rng() > .5) sfx.play('stone', r.p, {gain: 1, delay: .15}); jolt = Math.max(jolt, .3 * hold(1 - r.p.distanceTo(eye) / 22)); } }
    for (const h of HITS) if (!h.done && t >= h.t) { h.done = true; strike(h); }
    for (const c of turns) if (!c.done && t >= c.t) { c.done = true; if (t - c.t < 8) c.act(); }
    guide(w, dt); fuel.update(dt);
    // Wheels raise dust, feet a little, and what flies low blows a ring of it outwards.
    dusty += dt; const each = dt > .06 ? .16 : .055;
    while (dusty > each) {
      dusty -= each;
      for (const {p, body, root, smoke} of troop) if (smoke?.visible && root.position.distanceTo(eye) < 60) {
        const f = p.u > 2.5 ? (p.u - 2.5) % men.PUFF : 0; smoke.updateWorldMatrix(true, false); smoke.localToWorld(tmp.set(0, .04, 0)); if (p.u > 1.7) mist.puff(tmp.x, tmp.y, tmp.z, .05 * (rng() - .5), .2 + .08 * rng(), .05 * (rng() - .5), .007, .055, 2.2, 0, .42);
        // Ash knocked off, still alight.
        if (f > 2.3 && f < 2.42) for (let i = 0; i < 3; i++) mist.puff(tmp.x, tmp.y, tmp.z, .5 * (rng() - .5), .1 - .5 * rng(), .5 * (rng() - .5), .004, .001, .5, 1.4, .9);
        if (f > 1.05 && f < 2) { root.localToWorld(tmp.copy(body.at[body.B.head]).add(V(0, .05, .15))); const a = root.rotation.y; for (let i = 0; i < 3; i++) { const v = .5 + .7 * rng(); mist.puff(tmp.x, tmp.y, tmp.z, Math.sin(a) * v + .1 * (rng() - .5), .03 + .12 * rng(), Math.cos(a) * v + .1 * (rng() - .5), .016, .13 + .08 * rng(), 1.3 + 1.2 * rng(), 0, .19); } }
      }
      story.lorries.forEach((_, i) => {
        const {x, speed} = story.lorry(i, w); if (speed < .8 || x > 420) return;
        const k = Math.min(1, speed / 9), far = x > 150 ? 1.5 : 1;
        for (const z of [-1.05, 1.05]) dust.puff(x + 2.4 + rng(), .25, ROAD + z + .3 * (rng() - .5), speed * -.22 + rng() - .5, .35 + .9 * rng() * k, (rng() - .5) * 1.6, .35 + .3 * k, (.75 + .7 * rng()) * far, 3.2 + 4.2 * rng() * k, 0, .34 * k);
      });
      for (const {p} of troop) if (p?.seen && (p.act === 'sprint' || p.act === 'run' || p.act === 'duck' || p.act === 'jump' && p.step.J && p.u > p.step.J.land && p.u < p.step.J.land + .25) && rng() > .35) dust.puff(p.x, ground(p.x, p.z) + .08, p.z, rng() - .5, .25 * rng(), rng() - .5, .12, .34, .9 + .8 * rng(), 0, .24);
      for (const {o} of craft) { const p = o.position, low = p.y - ground(p.x, p.z); if (!o.visible || low > 55 || Math.abs(p.z) > 190) continue; const k = 1 - low / 60; for (let i = 0; i < 9; i++) { const a = rng() * 6.283, r = 5 + 9 * rng(); dust.puff(p.x + Math.cos(a) * r, ground(p.x, p.z) + .3, p.z + Math.sin(a) * r, Math.cos(a) * 15 * k, 1.4 * rng(), Math.sin(a) * 15 * k, .7, 1.7, 2.4 + 2 * rng(), 0, .32 * k); } }
    }
    for (const o of targets) { const r = o.userData.rig; if (r.want) r.char.value += (Math.min(1, r.want) - r.char.value) * (1 - Math.exp(-dt * 2.4)); }
    for (let i = flying.length - 1; i >= 0; i--) {
      const f = flying[i], p = f.m.position; f.v.y -= 9.8 * dt; p.addScaledVector(f.v, dt); f.m.rotation.x += f.w.x * dt; f.m.rotation.y += f.w.y * dt;
      if (p.y < ground(p.x, p.z) + .03) { p.y = ground(p.x, p.z) + .03; flying.splice(i, 1); }
    }
    for (let i = balls.length - 1; i >= 0; i--) { const b = balls[i], u = b.m.material.uniforms.age; u.value += dt / b.life; if (b.go) b.m.position.addScaledVector(b.go, dt); if (u.value > 1) { scene.remove(b.m); b.m.material.dispose(); balls.splice(i, 1); } }
    flash.userData.power = (flash.userData.power || 0) * Math.exp(-dt * 11); flash.intensity = flash.userData.power;
  }
  const eyes = () => view.look === 'tube' ? camera : wide;
  function aimAt() {
    const u = hold((time - shot.from) / shot.long), t = world - FIRST;
    if (shot.look === 'tube') sight(t); else if (shot.look === 'drone') feed(time - shot.from, world); else outside(u, world);
  }
  const smoke = (d, thermal, cam) => { fire.update(d, {x: 0}, false, cam, share); dust.most_seen = view.look === 'tube' ? 70 : Infinity; debris.update(d, thermal, cam); dust.update(d, false, cam); mist.update(d, false, cam); shot_.update(d, cam, thermal); };
  function advance(dt, silentRadio = false) {
    time += dt; const next = shotAt(time); frames++;
    if (next !== shot) {
      // A cut. What was missed in between is made up in larger steps, as far as it can still be seen.
      shot = next; view = shot; lit.y = -99; if (shot.look === 'tube') { let i = 0; for (const p of dust.puffs) p.thick *= i++ % 3 ? .12 : .45; } const to = shot.at + (time - shot.from) - dt;
      if (to < world - .01) { world = to; back(to); } else { if (to - world > 7) { world = to - 7; } while (world < to - .001) { const d = Math.min(.1, to - world); if (story.torn.some(k => k.t > world && k.t < world + d) || story.volleys.length && shot.id === 'x') place(world); onward(d); smoke(d, false, wide); } }
    }
    onward(dt); place(world); fly(world, dt); aimAt();
    if (!passed && time >= start('over', .1)) { passed = true; if (sfx.pass) sfx.pass(.8); }
    for (const c of CALLS) {
      if (c.done || time < c.at)
        continue;
      c.done = true;
      if (!silentRadio)
        sfx.radio(voices[c.id], time - c.at);
    }
    const cam = eyes(), tubed = view.look !== 'lens', t = world - FIRST;
    smoke(dt, view.look === 'drone', cam);
    const engines = tubed ? [] : story.lorries.map((_, i) => { const {x, speed} = story.lorry(i, world); return {p: V(x, 1.5, ROAD), speed, power: speed ? 1.05 : world < story.lorries[i].stop + 60 && i ? .58 : 0}; }).filter(e => e.power);
    const inAir = shot.light === 'craft' || view.look === 'tube';
    if (view.look === 'tube') { ear.position.set(0, 0, 0); ear.quaternion.identity(); ear.updateMatrixWorld(); }
    const near_ = Math.min(...craft.map(c => c.o.visible ? c.o.position.distanceTo(wide.position) : 9e3));
    sfx.listen(view.look === 'tube' ? ear : wide, {dt, air: inAir, height: view.look === 'tube' ? 14 : 9, battle: 0, quiet: time > start('after') ? 1 : 0, tense: time > start('skyline'), piece: 'desert', at: time, scoreLevel: scoreAt(time), rotor: tubed ? 0 : Math.min(.34, .34 * (900 / Math.max(900, near_)) ** 1.6), inside: view.look === 'tube' ? .55 : 0, craft: tubed ? [] : craft.filter(c => c.o.visible).map(c => ({p: c.o.position, v: c.velocity})), engines,
      fires: view.look === 'tube' ? (t > 2 ? [{p: V(0, 0, -30), power: .4}] : []) : t > 2 ? [{p: V(1.6, 1, ROAD), power: 1}, ...(t > 22 ? [{p: V(113, 1, ROAD), power: 1.5}] : [])] : []});
  }
  function render() {
    const t = world - FIRST, u = time - shot.from, inSight = view.look === 'tube', above = view.look === 'drone';
    kit.thermal.value = above ? .35 : 0; dome.visible = !inSight && !above; beyond.visible = !inSight; scene.fog = inSight || above ? null : haze; scene.background = null; wind.mesh.visible = !inSight && !above && shot.light !== 'craft'; for (const c of craft) c.o.visible &&= !inSight && !above;
    if (!inSight) {
      const {light = 26} = shot;
      if (above) { lamp(feedAim.x, 0, feedAim.z, wide.fov > 2.6 ? 110 : 45); return figures(u, world), tube.draw(scene, wide, fire, 'drone', {clock: world, share, roughness: Math.max(zooming * .5, 1 - hold(u / .35)), fade: 1}); }
      if (light === 'craft') { const p = craft[shot.craft].o.position; lamp(p.x, p.y, p.z, 13); }
      else { const d = Math.min(light * .8, eye.distanceTo(aim)), v = aim.clone().sub(eye).normalize().multiplyScalar(d).add(eye); lamp(v.x, 0, v.z, light); }
      // The iris closes on a flash and is slow to open again.
      const want = 1 / (1 + .0021 * (flash.userData.power || 0)); iris += (want - iris) * (want < iris ? .35 : .045); wind.set(world, wide, jolt * .4 + stirred);
      { const {waves: at_, force} = tube.air; for (let i = 0; i < 5; i++) { const o = waves[i]; force.value[i] = 0; if (!o) continue; at_.value[i].set(o.p.x, o.p.y, o.p.z, 1 + .3 * o.size + (70 + 6 * o.size) * o.age); force.value[i] = Math.min(1.5, .35 + .14 * o.size) * Math.exp(-o.age * 4.6) * hold(o.age / .02); } }
      const [h, m, s] = hour(world); return tube.draw(scene, wide, fire, 'lens', {clock: world, share, shimmer: shot.shimmer || 0, iris, gust: wind.gust(world) * (shot.light === 'craft' ? .5 : 1) + .7 * stirred, roughness: Math.max(0, .9 - u / .09) * .5 + jolt * .05, stamp: ['JAN.22.1991', `PM ${h - 12}:${m}:${s}`], fade: hold(time / 1.6) * hold((LENGTH - time) / 2.2)});
    }
    lamp(look.x, 0, look.z, 26, true);
    const road = t < CUT, g = glare(t), bend = !road && Math.sin(t * 2.3) + Math.sin(t * 5.1) > .7 ? 1 : 0;
    road ? tube.road(t, 2 - look.x * .02, 0) : tube.berm(t, ranges.findLast(r => r[0] <= t)?.[1] ?? 282, bend);
    // How far the picture ran in the time one field takes.
    const now = held.clone(); sight(t - 1 / 50); now.copy(look); sight(t); slide.set((look.x - now.x) / ((road ? 11.3 : 17.2) * shape()), (look.y - now.y) / (road ? 11.3 : 17.2)); if (Math.abs(t - CUT) < .03 || u < .03) slide.set(0, 0);
    return tube.draw(scene, camera, fire, 'tube', {clock: world, share, gain: 1.06 - .52 * g, wash: .72 * (g), slide, roughness: 1 - Math.min(1, u / .16)});
  }

  // Everything once, so that nothing is made ready in the middle of a shot.
  place(world); fly(world);
  for (const kind of ['burst', 'dust']) fire.add(V(0, 1, 0), 1, kind, {bare: true});
  debris.puff(0, 1, 0, 0, 0, 0, .1, .1, 1, 0, .1); dust.puff(0, 1, 0, 0, 0, 0, .1, .1, 1, 0, .1); mist.puff(0, 1, 0, 0, 0, 0, .1, .1, 1, 0, .1); splinter(V(0, 3, 0), 4, 1); flare(V(0, 2, 0), 1, 1);
  const mute = sfx.play, hush = sfx.cry; sfx.play = () => 0; sfx.cry = null; crater(0, 6, 1); shot_.strike(V(3, 0, 4)); shot_.eject(V(0, 3, 0), V(0, 0, 0)); shot_.fire(V(0, 3, 0), V(1, 0, 0)); { const a = troop.find(x => x.m.kind === 'fighter'), b = troop.find(x => x.m.kind === 'elder'); for (const x of [a, b]) shot_.tear(x.body, x.root, V(1, 0, 0)); }
  // The programs first, made side by side while the page goes on being drawn; then one picture of each
  // kind; then everything painted is handed to the card, a little at a time.
  const views = ['far', 'column', 'wheels', 'feed', 'nose', 'sight'], paints = new Set(), send = v => { if (v?.isTexture && !v.isRenderTargetTexture && v.image) paints.add(v); };
  scene.traverse(o => { for (const m of [o.material, o.customDepthMaterial].flat()) if (m) { Object.values(m).forEach(send); for (const u of Object.values(m.uniforms || {})) send(u?.value); } });
  const all_ = 3 + views.length + Math.ceil(paints.size / 3); let ready = 0;
  const later_ = renderer.debug.checkShaderErrors; renderer.debug.checkShaderErrors = false;
  for (const o of craft.map(c => c.o)) o.visible = true;
  for (const thin of [haze, null]) {
    scene.fog = thin; renderer.setRenderTarget(tube.sheet); wide.layers.enableAll();
    const made = renderer.compileAsync(scene, wide); renderer.setRenderTarget(null); await made; await part(++ready, all_, '着色');
  }
  await tube.ready(); await part(++ready, all_, '着色');
  let n_ = 0; for (const v of paints) { renderer.initTexture(v); if (++n_ % 3 === 0) await part(++ready, all_, '贴图'); }
  ready = all_ - views.length;
  for (const id of views) { shot = view = SHOTS.find(s => s.id === id); time = shot.from + .01; world = shot.at; for (const o of craft.map(c => c.o)) o.visible = true; advance(1e-4, true); render(); await part(Math.min(++ready, all_), all_, '画面'); }
  renderer.debug.checkShaderErrors = later_;
  sfx.play = mute; sfx.cry = hush;

  // Going back to what happened meanwhile: only what lies ahead of `t` is still to come.
  function back(t) {
    for (const h of HITS) h.done = FIRST + h.t < t; for (const c of turns) c.done = FIRST + c.t < t - .001; for (const r of rounds) { r.done = r.t < t; r.down = r.hit < t; } for (const c of craft) c.fired = -9;
  }
  function rewind() {
    sfx.clearRadio();
    later.length = waves.length = 0; stirred = salvo_ = 0; last_ = ''; fire.clear(); for (const d of [debris, dust, mist]) d.puffs.length = d.chunks.length = 0; shot_.clear();
    for (const f of flying) scene.remove(f.m); flying.length = 0; fuel.clear();
    for (const b of balls) scene.remove(b.m); balls.length = 0;
    scene.children.filter(o => /^fracture_shard/.test(o.name)).forEach(o => scene.remove(o));
    for (const list of [HITS, rounds, turns, CALLS]) for (const x of list) x.done = x.down = false;
    for (const m of marks) m.w = 0; for (const m of pits) m.z = 0; for (const b of bowls) if (b) scene.remove(b); for (const [o, i, m] of lost_) { o.setMatrixAt(i, m); o.instanceMatrix.needsUpdate = true; } lost_.length = 0; marked = pitted = 0; flash.userData.power = jolt = 0; iris = 1; time = 0; passed = false; shot = view = SHOTS[0]; world = shot.at; dusty = 0; for (const c of craft) { c.fired = -9; c.kick = 0; } for (const s of [...shells, ...rockets]) { s.m.visible = s.left = s.done = false; }
    for (const o of targets) { o.userData.rig.want = 0; o.userData.rig.char.value = 0; o.userData.hit = false; o.userData.lean = 0; o.userData.knocks = []; }
    slack(lorries[0], -2.1, 1, 3); slack(lorries[2], -1.7, .74, 8); slack(lorries[3], 1, 0, 1); slack(lorries[4], 1, 0, 1);
    // The column has been on its way for a while.
    world -= 6; while (world < shot.at - .001) { onward(.1); dust.update(.1, false, wide); mist.update(.1, false, wide); }
  }
  rewind();
  return {advance, render, rewind, scene, fire, kit, story, men, troop, shots: SHOTS, hits: HITS, targets, apache, craft, wide, camera, length: LENGTH, start, rounds: shot_, guns, flak, ground, place, fly,
    get time() { return time; }, get world() { return world; }, get shot() { return shot.id; }, set share(x) { share = x; }, get share() { return share; },
    get caption() { return CALLS.find(c => time >= c.at && time < c.at + c.long) || null; },
    seek(t) { sfx.clearRadio(); if (t < time) rewind(); while (time < t - 1e-6) advance(Math.min(t - time > 5 ? .1 : 1 / 30, t - time), true); render(); }};
};
