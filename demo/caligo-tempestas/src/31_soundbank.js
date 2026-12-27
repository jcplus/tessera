// The sounds themselves, made once while loading. Each is built from what makes
// it: the pressure jump, the gas behind it, the parts that ring, and the valley
// that answers. Arrays of samples, so they can be measured without a browser.
// Those in `given` are there already, cut from recordings.
REGISTRY.soundBank = async function(rate, part=()=>{}, given={shots:{},beds:{}}) {
  const rng = makeRng(27182), noise = ()=>rng()*2-1, tau = 2*Math.PI;
  const make = (seconds,fn)=>{const a=new Float32Array(Math.ceil(seconds*rate));for(let i=0;i<a.length;i++)a[i]=fn(i/rate,i);return a;};
  const mix = (a,b,gain=1,at=0)=>{const o=Math.round(at*rate);for(let i=0;i<b.length && i+o<a.length;i++) if(i+o>=0) a[i+o]+=b[i]*gain;return a;};
  // Second-order filters; `f` may move with time.
  function pass(kind,a,f,Q=.707) {
    const out = new Float32Array(a.length), still = typeof f==='number';
    let x1=0,x2=0,y1=0,y2=0,b0,b1,b2,a1,a2;
    const set = hz=>{
      const w=tau*Math.min(rate*.46,Math.max(12,hz))/rate, c=Math.cos(w), al=Math.sin(w)/(2*Q), n=1+al;
      if(kind==='low'){b0=b2=(1-c)/2/n;b1=(1-c)/n;}
      else if(kind==='high'){b0=b2=(1+c)/2/n;b1=-(1+c)/n;}
      else {b0=al/n;b1=0;b2=-al/n;}
      a1=-2*c/n;a2=(1-al)/n;
    };
    if(still) set(f);
    for(let i=0;i<a.length;i++){
      if(!still && i%32===0) set(f(i/rate));
      const x=a[i], y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2;
      x2=x1;x1=x;y2=y1;y1=y;out[i]=y;
    }
    return out;
  }
  const low=(a,f,q)=>pass('low',a,f,q), high=(a,f,q)=>pass('high',a,f,q), band=(a,f,q)=>pass('band',a,f,q);
  const hiss = (seconds,env)=>make(seconds,t=>noise()*env(t));
  // A microphone near a gun gives up; that is much of what a gun sounds like.
  // `lift` brings forward what a small loudspeaker can still give back.
  function finish(a,drive,lift=0,edge=230,peak=.95) {
    a=high(a,24);
    if(lift){ const b=high(a,edge,.6); for(let i=0;i<a.length;i++) a[i]+=lift*b[i]; }
    let top=0; for(const x of a) top=Math.max(top,Math.abs(x));
    let most=0;
    for(let i=0;i<a.length;i++){a[i]=Math.tanh(a[i]/top*drive);most=Math.max(most,Math.abs(a[i]));}
    const fade=Math.min(a.length,Math.round(.03*rate));
    for(let i=0;i<a.length;i++) a[i]*=peak/most*Math.min(1,(a.length-1-i)/fade);
    return a;
  }
  // Pressure that leaps up, falls through zero and creeps back.
  const front = (seconds,long)=>make(seconds,t=>(1-t/long)*Math.exp(-1.1*t/long));
  const ring = (seconds,modes)=>make(seconds,t=>modes.reduce((s,[f,g,d,p=0])=>s+g*Math.sin(tau*f*t+p)*Math.exp(-t/d),0));

  // A shot as a good microphone hears it: the jump of pressure, then gas whose
  // high notes are gone in a hundredth of a second and whose low ones last ten
  // times as long, the action, and the land giving it back in ever denser pieces.
  //   size 1: a rifle; everything is slower and lower as it grows
  function gun({dur,size,crack=1,boom=1,open=1,echo=1,metal=0,drive=2.6,lift=1.2,edge=700}) {
    const j=(w=.12)=>1-w+2*w*rng(), a=new Float32Array(Math.ceil(dur*rate)), jump=.00034*size**1.25;
    const near=new Float32Array(Math.ceil(Math.min(dur,.9*size**.5)*rate));
    mix(near,front(.02+jump*7,jump*j()),1.9*crack);
    mix(near,front(.02+jump*7,jump*1.3*j()),-.6*crack,.0016*size**.3+.0014*rng());      // off the ground
    for(const [f,g,d] of [[62,.9,.120],[125,1.35,.085],[250,1.5,.056],[500,1.35,.037],[1000,1.1,.024],[2000,.95,.0150],[4000,.8,.0095],[8000,.6,.0060]]){
      const hz=f/size**.42, fall=d*size**.55*j(), n=hiss(near.length/rate,t=>Math.min(1,t*rate/3)*(Math.exp(-t/fall)+.10*Math.exp(-t/(fall*3.2))));
      mix(near,band(n,hz*j(.06),.8),g*(f<200?boom:1)*j()*2.1/Math.sqrt(hz/250));
    }
    // It drops in pitch as the gas spreads.
    const deep=78/size**.38; mix(near,make(near.length/rate,t=>Math.sin(tau*deep*(t+.022*(1-Math.exp(-t*45))))*Math.exp(-t/(.050*size**.6))),.8*boom);
    if(metal) for(const [at,g] of [[.019,.8],[.047,1],[.061,.5]]){
      mix(near,ring(.07,[[1870,.5,.007],[2940,.45,.005],[4630,.4,.0035],[6900,.25,.0022],[1130,.35,.010]].map(([f,g,d])=>[f*j(.08),g,d*j(),rng()*6])),metal*g,at*j());
      mix(near,high(hiss(.02,t=>Math.exp(-t/.0022)),3000),metal*.7*g,at*j());
    }
    mix(a,near);
    // Two softer copies stand for all that comes back; sparse at first, then dense.
    const soft=low(near,2100/size**.2,.6).slice(0,Math.ceil(.10*size**.5*rate)), dull=low(soft,680/size**.15,.6), span=.42*size**.45*open;
    for(let t=.021*size**.3;t<dur*.86;t+=(.0045+.020*rng())*(1+.5*Math.min(size,3)*.3)){
      const g=echo*.30*Math.exp(-t/span)*(.35+.9*rng())*(rng()<.5?-1:1);
      mix(a,t<span*.45?soft:dull,g,t);
    }
    for(const at of [.115,.205,.34,.58,.91]) if(at*size**.2<dur*.8) mix(a,dull,echo*.55*Math.exp(-at*1.5/size**.3)*j(.4),at*size**.2*j());
    return finish(a,drive,lift,edge);
  }
  const bank = {}, several = (n,fn)=>Array.from({length:n},(_,i)=>fn(i));
  const recipes = {
    rifle:   ()=>several(8,()=>gun({dur:1.5,size:1,metal:.30,drive:3.1,lift:1.5,edge:900})),
    machine: ()=>several(8,()=>gun({dur:1.5,size:1.7,boom:1.2,metal:.34,drive:3.3,lift:1.8,edge:620})),
    heavy:   ()=>several(5,()=>gun({dur:1.9,size:3.2,boom:1.3,metal:.26,drive:3.5,lift:2.2,edge:420})),
    cannon:  ()=>several(5,()=>gun({dur:2.6,size:7,boom:1.4,metal:.22,open:1.1,drive:3.9,lift:2.8,edge:300})),
    main:    ()=>several(2,()=>gun({dur:5.5,size:34,crack:1.3,boom:1.6,open:1.25,echo:1.2,drive:5,lift:3.6,edge:200})),
    // The same guns from across the valley: no edge left, all thud and echo.
    farGun:  ()=>several(6,()=>{const a=gun({dur:1.9,size:1.9,crack:.35,boom:1.1,echo:2.1,open:1.3,drive:2,lift:.8});return finish(low(a,1500),1.2);}),
    blast:   ()=>several(4,i=>blast(3.4,.011,2900,1.0,30-3*i)),
    huge:    ()=>several(2,i=>blast(6.5,.021,2300,1.9,24-3*i)),
    pop:     ()=>several(4,()=>blast(1.5,.0042,3600,.36,52)),
    // Struck
    snow:    ()=>several(6,()=>{const a=new Float32Array(Math.ceil(.42*rate));
      mix(a,low(hiss(.09,t=>Math.exp(-t/.014)),1300),2.4); mix(a,make(.12,t=>Math.sin(tau*(140-300*t)*t)*Math.exp(-t/.024)),.9);
      mix(a,band(hiss(.42,t=>Math.min(1,t*50)*Math.exp(-t/.085)*(rng()<.35?1:.25)),3400+900*rng(),.6),.8);return finish(a,1.6);}),
    // Thick plate held by tons of hull does not ring: a hard short knock, the
    // jacket bursting on it, and a dull answer from inside.
    metal:   ()=>several(8,()=>{const a=new Float32Array(Math.ceil(.36*rate)), k=.85+.3*rng();
      mix(a,front(.004,.00030),2.6); mix(a,high(hiss(.03,t=>Math.exp(-t/.0016)),2600),1.7);
      mix(a,ring(.05,Array.from({length:22},()=>{const f=(480+5200*rng()**1.6)*k;return [f,.22+.2*rng(),.0045*Math.sqrt(900/f)*(.7+.6*rng()),rng()*6];})),.62);
      mix(a,make(.12,t=>Math.sin(tau*(205*k-420*t)*t)*Math.exp(-t/.017)),1.35); mix(a,low(hiss(.10,t=>Math.exp(-t/.013)),720*k),2.1);
      mix(a,band(hiss(.30,t=>Math.min(1,t*300)*Math.exp(-t/.045)*(rng()<.3?1.4:.35)),4200+1500*rng(),.5),.42,.002);
      return finish(a,2.3);}),
    // Rock: a crack, and the chips that patter down after it.
    stone:   ()=>several(5,()=>{const a=new Float32Array(Math.ceil(.62*rate));
      mix(a,front(.004,.00036),2.2); mix(a,band(hiss(.05,t=>Math.exp(-t/.0045)),2300+700*rng(),.6),2.4); mix(a,low(hiss(.08,t=>Math.exp(-t/.012)),650),1.6);
      for(let i=0;i<16;i++) mix(a,band(hiss(.02,t=>Math.exp(-t/.0022)),1500+3600*rng(),1.2),(.15+.5*rng())*Math.exp(-i*.07),.04+.45*rng()**1.4); return finish(a,2);}),
    whine:   ()=>several(6,()=>{const f0=2300+1500*rng(),f1=700+500*rng(),d=.55+.5*rng(),spin=38+50*rng();let p=0;
      const a=make(d+.1,t=>{const u=t/d,f=f1+(f0-f1)*Math.exp(-2.1*u);p+=tau*f/rate;return (Math.sin(p)+.45*Math.sin(2.01*p)+.22*Math.sin(3.03*p))*(.6+.4*Math.sin(tau*spin*t*(1-.35*u)))*Math.min(1,t*240)*Math.exp(-2.6*u)*(1+.35*noise());});
      return finish(high(a,500),1.3);}),
    // Going by faster than sound, and slower than it.
    crack:   ()=>several(6,()=>{const a=new Float32Array(Math.ceil(.26*rate)),n=make(.0004,t=>1-2*t/.0004);
      mix(a,n,2.2); mix(a,n,-1.1,.0011+.0012*rng()); mix(a,high(hiss(.08,t=>Math.exp(-t/.0055)),1900),1.5); mix(a,band(hiss(.26,t=>Math.exp(-t/.05)),1700,.7),.55);return finish(a,2.6);}),
    whizz:   ()=>several(5,()=>{const c=.10+.05*rng(),f=1500+1100*rng();
      return finish(band(hiss(.34,t=>1/(1+((t-c)/.026)**2)),t=>f*(1.55-1.0/(1+Math.exp(-(t-c)*70))),4.5),1.2);}),
    // A shell on its way down, and the earth it threw up coming down after it.
    incoming:()=>several(3,()=>{const f=880+260*rng(),d=1.75;
      const a=band(hiss(d,t=>(t/d)**2.2+.02),t=>f*(1.5-.75*(t/d)**2),5); mix(a,low(hiss(d,t=>(t/d)**4),500),.8); return finish(a,1.2);}),
    rain:    ()=>several(3,()=>{const a=new Float32Array(Math.ceil(3.2*rate));
      for(let i=0;i<70;i++) mix(a,low(hiss(.09,t=>Math.exp(-t/.016)),500+1500*rng()),(.25+.75*rng()**2)*Math.exp(-i*.022),3.0*(i/70)**1.3); return finish(a,1.6);}),
    launch:  ()=>several(2,()=>{const a=gun({dur:2.8,size:8,boom:1.1,drive:3.4,lift:2.2,edge:320});
      mix(a,band(hiss(2.2,t=>Math.min(1,Math.max(0,t-.1)*9)*Math.exp(-t*1.5)),t=>620+1500*Math.exp(-t*1.4),.8),1.7,.02);return finish(a,1.8);}),
    // Feet, hands
    // A body struck: cloth slapped flat, the weight of what is under it, and wet.
    hit:     ()=>several(8,()=>{const a=new Float32Array(Math.ceil(.34*rate)), k=.85+.3*rng();
      mix(a,low(hiss(.05,t=>Math.min(1,t*2500)*Math.exp(-t/.0065)),1900*k,.6),2.3); mix(a,band(hiss(.05,t=>Math.exp(-t/.005)),760*k,.8),1.8);
      mix(a,make(.16,t=>Math.sin(tau*(118*k-190*t)*t)*Math.exp(-t/.030)),2.2); mix(a,low(hiss(.14,t=>Math.exp(-t/.022)),330),2.6);
      // Wet: many small bubbles, each falling as it closes.
      for(let i=0;i<13;i++){ const f=(330+900*rng())*k, d=.006+.012*rng(); mix(a,make(d*4,t=>Math.sin(tau*f*(1-5*t)*t)*Math.exp(-t/d)),.16+.30*rng(),.008+.13*rng()**1.5); }
      mix(a,band(hiss(.2,t=>Math.min(1,t*90)*Math.exp(-t/.038)*(rng()<.22?1.9:.2)),1150*k,.7),1.0,.006); return finish(a,1.9);}),
    fall:    ()=>several(4,()=>{const a=new Float32Array(Math.ceil(.75*rate));
      for(const [at,g] of [[0,.7],[.10+.05*rng(),1],[.26+.08*rng(),.5]]){ mix(a,make(.2,t=>Math.sin(tau*(92-110*t)*t)*Math.exp(-t/.045)),g*1.1,at); mix(a,low(hiss(.22,t=>Math.exp(-t/.05)),900),g*1.4,at); mix(a,band(hiss(.3,t=>Math.min(1,t*30)*Math.exp(-t/.09)*(rng()<.3?1.8:.4)),2300,.6),g*.7,at); }
      mix(a,ring(.12,[[1900,.5,.008],[3300,.4,.005],[870,.4,.012]]),.35,.13); return finish(a,1.5);}),
    step:    ()=>several(6,()=>{const a=new Float32Array(Math.ceil(.26*rate));
      mix(a,band(hiss(.26,t=>(Math.exp(-(((t-.045)/.03)**2))+.7*Math.exp(-(((t-.13)/.04)**2)))*(rng()<.18?2.4:.35)),1900+700*rng(),.55),1);
      mix(a,low(hiss(.12,t=>Math.exp(-t/.03)),300),1.1);return finish(a,1.3);}),
    bolt:    ()=>several(3,()=>{const a=new Float32Array(Math.ceil(.62*rate));
      for(const [at,f,g] of [[0,1500,.7],[.21,2300,1],[.33,1750,.9],[.40,2600,.6]]){
        mix(a,ring(.12,[[f,1,.010],[f*1.73,.7,.007],[f*2.9,.5,.004],[f*.51,.5,.013]].map(([q,...r])=>[q*(.95+.1*rng()),...r,rng()*6])),g,at+.02*rng());
        mix(a,high(hiss(.03,t=>Math.exp(-t/.004)),2500),g*.6,at);
      }return finish(a,1.4);}),
    flare:   ()=>[(()=>{const a=gun({dur:3,size:3.4,crack:.6,drive:2});
      return finish(mix(a,band(hiss(2.8,t=>Math.min(1,t*3)*Math.exp(-t*1.1)),2600,.8),.5,.1),1.3);})()]
  };
  function blast(dur,jump,gas,fall,thump) {
    const a=new Float32Array(Math.ceil(dur*rate)), j=()=>.88+.24*rng();
    mix(a,front(jump*8,jump*j()),2.0);
    mix(a,front(jump*8,jump*j()),-.7,.006+.004*rng());
    // Burning gas tears: the roar comes in gusts, not evenly.
    let slow=0; const tear=make(dur,()=>slow+=.0016*(noise()*14-slow)*48000/rate);
    const roar=low(make(dur,(t,i)=>noise()*(1+.9*Math.tanh(tear[i]))*Math.exp(-t/(fall*.33))),t=>130+gas*j()*Math.exp(-t/(fall*.2)));
    mix(a,roar,2.0);
    let b=0; const deep=make(dur,t=>{b+=.012*(noise()-b);return b;});
    mix(a,low(make(dur,(t,i)=>deep[i]*(1+Math.tanh(tear[i]))*Math.min(1,t*40)*Math.exp(-t/(fall*.8))),115),26);
    mix(a,make(dur,t=>Math.sin(tau*thump*(t+.05*(1-Math.exp(-t*22))))*Math.exp(-t/(fall*.42))),1.5);
    const back=low(hiss(dur,t=>Math.exp(-t/(fall*.45))),520);
    for(const at of [.16,.31,.52,.83,1.3]) mix(a,back,.62*Math.exp(-at*1.1),at*j());
    // What went up comes down.
    const falls=Math.round(26*fall);
    for(let i=0;i<falls;i++){
      const at=.35+fall*1.7*rng()**.8, hard=rng()<.3;
      mix(a,hard?ring(.12,[[900+2600*rng(),1,.012],[2400+2600*rng(),.6,.007]]):low(hiss(.05,t=>Math.exp(-t/.009)),900+1500*rng()),(hard?.05:.22)*(.4+rng()),at);
    }
    return finish(a,5,4.2,200);
  }
  const names = Object.keys(recipes).filter(n=>!given.shots[n]);
  for(const [i,name] of names.entries()){ bank[name]=recipes[name](); await part(i+1,names.length+2); }

  // Long beds, each closed on itself so that it can go round.
  function loop(seconds,fn){
    const over=.6, raw=fn(seconds+over), n=Math.round(seconds*rate), m=Math.round(over*rate), a=raw.slice(0,n);
    for(let i=0;i<m;i++){const u=i/m;a[i]=raw[i]*Math.sqrt(u)+raw[n+i]*Math.sqrt(1-u);}
    return a;
  }
  const level = (a,rms)=>{let s=0;for(const x of a)s+=x*x;const g=rms/Math.sqrt(s/a.length);return a.map(x=>x*g);};
  const gusts = (k,s)=>t=>.5+.28*Math.sin(tau*t*k/s+k)+.22*Math.sin(tau*t*(k+3)/s+1.7*k);
  const loops = {
    // Air over snow, and the note it finds in antennas and rocks.
    wind: ()=>several(2,c=>level(loop(14,s=>{
      const g=gusts(2+c,14), a=low(hiss(s,t=>.4+g(t)),t=>240+620*g(t));
      mix(a,band(hiss(s,t=>g(t)**2),t=>390+260*g(t+.4),7),2.4); mix(a,band(hiss(s,t=>g(t+3)**3),t=>720+330*g(t+3),14),1.5);
      mix(a,high(hiss(s,t=>g(t)**2),4200),.055); return a;}),.16)),
    // A big diesel: uneven firing, its exhaust, gears and a blower on top.
    diesel: ()=>[level(loop(5,s=>{
      let p=0,q=0; const fire=make(s,t=>{p+=(27+.5*Math.sin(tau*t*.4))/rate;const n=Math.floor(p);if(n!==q)q=n;const u=p-n,g=1-.3*((n*7)%6===0)-.16*((n*5)%4===0);return Math.exp(-u*7)*g*(1+.5*noise());});
      const a=low(fire,150,.9); mix(a,band(fire,96,2.5),1.0); mix(a,high(low(fire,1500),170),1.5); mix(a,band(hiss(s,()=>1),720,.6),.10);
      mix(a,make(s,t=>Math.sin(tau*612*t+.8*Math.sin(tau*3*t))+.6*Math.sin(tau*918*t)),.012); return a;}),.2)],
    // Links coming over the sprocket one by one.
    tracks: ()=>[level(loop(4,s=>{
      const a=low(hiss(s,()=>1),260); for(let t=0;t<s-.1;t+=.092) mix(a,ring(.09,[[780+90*rng(),1,.010],[1710+160*rng(),.7,.007],[3050,.35,.004],[310,.9,.018]]),1.1*(.55+.45*rng()),t+.012*rng());
      return a;}),.15)],
    // Fire breathes low and snaps high.
    fire: ()=>[level(loop(7,s=>{
      const g=gusts(9,7), a=low(hiss(s,t=>.5+.7*g(t)),t=>170+330*g(t));
      mix(a,band(hiss(s,t=>g(t+1)),900,.6),.18);
      for(let i=0;i<150;i++){const f=1200+4200*rng();mix(a,ring(.03,[[f,1,.0016+.003*rng()],[f*1.9,.5,.001]]),.55*rng()**3+.08,rng()*(s-.1));}
      return a;}),.17)],
    // Four small rotors, never quite together.
    rotor: ()=>several(2,c=>level(loop(6,s=>{
      const ph=[0,0,0,0], f=[182,187,191,178];
      const a=make(s,t=>{let y=0;for(let i=0;i<4;i++){ph[i]+=(f[i]+3*Math.sin(tau*t*(i+1+c)/6))/rate;const u=ph[i]%1;y+=Math.sin(tau*u)+.7*Math.sin(tau*2*u+1)+.35*Math.sin(tau*3*u)+.2*Math.sin(tau*5*u);}return y*.2;});
      return mix(a,band(hiss(s,()=>1),1400,.5),.7);}),.12)),
    // High up there is nothing for the wind to blow against but the craft itself.
    aloft: ()=>several(2,c=>level(loop(12,s=>{
      const g=gusts(3+c,12), a=low(hiss(s,t=>.75+.35*g(t)),t=>150+190*g(t));
      mix(a,band(hiss(s,t=>.6+.5*g(t+2)),t=>820+260*g(t+2),.5),.34); mix(a,high(hiss(s,t=>.5+.5*g(t+1)),3600),.05);
      return a;}),.15)),
    // Far away along the front.
    front: ()=>[level(loop(16,s=>{
      const a=new Float32Array(Math.ceil(s*rate)), thud=bank.huge.map(x=>low(x,130)), rattle=bank.farGun.map(x=>low(x,700));
      for(let i=0;i<9;i++) mix(a,thud[i%2],.5+.5*rng(),rng()*(s-4));
      for(let i=0;i<13;i++){const at=rng()*(s-3),n=4+Math.floor(9*rng()),g=.12+.2*rng(),d=.085+.03*rng();for(let k=0;k<n;k++) mix(a,rattle[k%5],g,at+k*d);}
      return a;}),.10)]
  };
  const beds = {...given.beds};
  for(const [name,make] of Object.entries(loops)) beds[name] ??= make();
  await part(names.length+1,names.length+2);
  // How the valley answers: near slope, far slope, then everything at once.
  const answer = several(2,c=>{
    let a=low(hiss(3.4,t=>Math.min(1,t*14)*Math.exp(-t/.62)),t=>300+3300*Math.exp(-t*1.5));
    for(const [at,g] of [[.061,.5],[.128,.7],[.21,.9],[.37,.8],[.56,.5],[.86,.4]])
      mix(a,low(hiss(.12,t=>Math.exp(-t/.022)),2600*Math.exp(-at*1.7)),g*2.2,at*(1+(c?.06:-.05)*(rng()+.4)));
    a=high(a,90); let s=0; for(const x of a) s+=x*x; const g=1/Math.sqrt(s); return a.map(x=>x*g);
  });
  await part(names.length+2,names.length+2);
  return {shots:{...bank,...given.shots},beds,answer};
};
