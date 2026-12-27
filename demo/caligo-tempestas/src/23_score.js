// Under the pictures: low strings that hardly move, a drum far off. Two channels
// of samples, twenty-four seconds round.
REGISTRY.score = function(rate){
  const long=24, n=rate*long, tau=2*Math.PI, rng=makeRng(314159);
  const roots=[36.708,36.708,29.135,32.703];
  return [0,1].map(c=>{
    const out=new Float32Array(n);
    // Each chord on six slightly disagreeing strings, bowed in and out.
    roots.forEach((root,k)=>{
      const begin=k*6, voices=[1,2,3,4,2*(k%2?1.4983:1.1892),6].map((r,i)=>[root*r*(1+(rng()-.5)*.005),(i<2?.5:.22)/(1+i*.4),rng()*tau,.15+.2*rng()]);
      for(const [f,g,p,w] of voices){
        const top=Math.min(14,Math.floor(1500/f));
        for(let i=0;i<8*rate;i++){
          const t=i/rate, env=Math.min(1,t/2.2)*Math.min(1,(8-t)/2.4), at=(Math.round(begin*rate)+i)%n;
          if(env<=0) continue;
          const ph=tau*f*t+p+.35*Math.sin(tau*w*t+c*1.4), dull=.80+.08*Math.sin(tau*.11*t+p);
          // Sum of dull**k sin(k x): a sawtooth with its edge taken off.
          const q=dull, s=q*Math.sin(ph)/(1-2*q*Math.cos(ph)+q*q);
          out[at]+=s*g*env*env*(3-2*env)*.05*(top>3?1:.8);
        }
      }
    });
    for(let beat=0;beat<16;beat++){
      const strong=beat%8===0?1:beat%8===3?.55:beat%8===6?.42:0;
      if(!strong) continue;
      let l=0;
      for(let i=0;i<1.6*rate;i++){
        const t=i/rate; l+=.05*((rng()*2-1)-l);
        out[(Math.round(beat*1.5*rate)+i)%n]+=strong*((.22*Math.sin(tau*(88*t+1.6*(1-Math.exp(-18*t))))+.24*Math.sin(tau*(44*t+1.6*(1-Math.exp(-18*t)))))*Math.exp(-3.6*t)+1.3*l*Math.exp(-14*t));
      }
    }
    return out;
  });
};
