// When the guns are silent: those on the ridge come down in turns, one moving
// while the other covers; they go to the fallen, to the wrecks, to the last of
// the column, and then stand in a ring.
REGISTRY.aftermath = function(T,{orders,roadZ,ground,dead,wrecks,fellows,prisoner}) {
  const rng = makeRng(4077), pause = function*(s){let t=0;while(t<s) t+=yield;};
  const taken = new Set(), posts = [];
  const nearest = (man,list)=>list.filter(o=>!taken.has(o)).sort((a,b)=>Math.hypot(a.mesh.position.x-man.x,(a.mesh.position.z-man.z)*.4)-Math.hypot(b.mesh.position.x-man.x,(b.mesh.position.z-man.z)*.4))[0];
  function* down(man,turn,x){
    // By halves, so that somebody always covers.
    const z1 = roadZ(x)+9, far = z1-man.z, legs = turn%2?[.30,.72,1]:[.52,1];
    if(turn%2) yield* orders.wait(man,1.5+rng(),{stance:'kneeling',carry:'aim',face:Math.PI});
    const x0 = man.x, z0 = man.z;
    for(const [i,u] of legs.entries()){
      yield* orders.go(man,x0+(x-x0)*u+(rng()-.5)*2,z0+far*u,{pace:i===legs.length-1?2.3:3.6,low:.42-.2*u});
      if(u<1){
        yield* orders.wait(man,1.3+1.3*rng(),{stance:'kneeling',carry:'aim',face:Math.PI+(rng()-.5)*.6});
        if(i===0) yield* orders.sign(man,'wave',1.1);
      }
    }
  }
  const post = (man,i,n)=>{
    const a = -1+2*i/Math.max(1,n-1), out = i%2?1:-1; let x = man.x+a*4;
    // Not where another of the ring already is.
    for(let k=1;posts.some(p=>p.out===out && Math.abs(p.x-x)<3.4);k++) x = man.x+a*4+(k%2?1:-1)*1.8*Math.ceil(k/2);
    posts.push({x,out});
    return [x,roadZ(x)+out*(i%2?8.5:11),out>0?.25*a:Math.PI-.25*a];
  };
  const parts = {
    *leader(man){
      yield* orders.wait(man,.5,{stance:'kneeling',carry:'ready',face:Math.PI});
      yield* orders.sign(man,'halt',1.0);
      yield* orders.wait(man,.5,{stance:'stand',carry:'ready',face:Math.PI,low:.1});
      yield* orders.sign(man,'point',1.5);
      yield* down(man,0,man.x*.9);
      yield* orders.go(man,man.x+1.5,roadZ(man.x)+6.2,{pace:1.3,low:.05});
      yield* orders.wait(man,1.2,{stance:'stand',carry:'ready',face:Math.PI});
      for(;;){
        yield* orders.sign(man,'ear',3.6); yield* orders.wait(man,1.4,{stance:'stand',carry:'ready',face:Math.PI+(rng()-.5)*2.4});
        yield* orders.sign(man,rng()<.5?'point':'wave',1.5); yield* orders.wait(man,2+2*rng(),{stance:'stand',carry:'ready',face:Math.PI+(rng()-.5)*2.4});
      }
    },
    *searcher(man,i,n,{shots=0}={}){
      const first = nearest(man,dead()); if(first) taken.add(first);
      yield* down(man,i,first?first.mesh.position.x+1:man.x);
      if(first) yield* orders.check(man,first,{shots,search:3.4});
      const next = nearest(man,dead());
      if(next && Math.hypot(next.mesh.position.x-man.x,next.mesh.position.z-man.z)<26){ taken.add(next); yield* orders.check(man,next,{shots:i%3===1?1:0,search:2.4}); }
      yield* orders.guard(man,...post(man,i,n),{stance:i%4===3?'prone':'kneeling'});
    },
    *wrecker(man,i,n,id){
      const e = wrecks().find(e=>e.id===id) || wrecks()[0], p = e.mesh.position, side = p.z<man.z?1:-1;
      yield* down(man,i,p.x+7);
      yield* orders.go(man,p.x+6.5,p.z+side*6.2,{pace:1.5,low:.3,carry:'aim'});
      const f = man.f; f.rest = 'stand'; f.low = .2; f.sure = true; f.shots = 0; f.mark = p.clone().add(new T.Vector3(0,2,0)); yield* pause(2.2); f.mark = null;
      yield* orders.go(man,p.x-1,p.z+side*5.6,{pace:1.1,low:.25,carry:'aim'});
      f.rest = 'stand'; f.mark = p.clone().add(new T.Vector3(-1,1.7,0)); yield* pause(1.8); f.mark = null; f.sure = false;
      yield* orders.go(man,p.x-7,p.z+side*6.5,{pace:1.2,low:.15});
      yield* orders.wait(man,.6,{stance:'stand',carry:'ready',face:Math.PI*.5}); yield* orders.sign(man,'wave',1.3);
      yield* orders.guard(man,p.x-9,p.z+side*8,side>0?.4:Math.PI);
    },
    // Back along the ridge to those of his own who did not get up.
    *medic(man){
      const own = fellows().sort((a,b)=>Math.hypot(a.mesh.position.x-man.x,a.mesh.position.z-man.z)-Math.hypot(b.mesh.position.x-man.x,b.mesh.position.z-man.z));
      for(const o of own){
        const p = o.mesh.position, d = Math.hypot(man.x-p.x,man.z-p.z)||1, ux = (man.x-p.x)/d, uz = (man.z-p.z)/d, f = man.f;
        yield* orders.go(man,p.x+ux*.85,p.z+uz*.85,{pace:4,low:.2,near:.2});
        f.rest = 'search'; f.face = Math.atan2(-ux,-uz); let t = 0; const long = 15;
        f.errand = {kind:'down',age:0,long,w:0,at:[0,.2,.6]};
        while(t<long){ t += yield; if(f.errand) f.errand.at = [-.04+.08*Math.sin(t*3.1),.22+.05*Math.max(0,Math.sin(t*6)),.60+.06*Math.sin(t*1.3)]; }
        // Then his hand on him, and still.
        f.errand = {kind:'down',age:0,long:5,w:0,at:[-.02,.24,.60]}; yield* pause(5);
      }
      yield* orders.wait(man,1e9,{stance:'kneeling',carry:'rest',face:Math.PI});
    },
    *escort(man,i,n){
      const p = prisoner();
      if(!p){ yield* parts.searcher(man,i,n); return; }
      yield* down(man,i,p.x+2.5);
      yield* orders.go(man,p.x+1.6,p.z+(p.z<man.z?3.1:-3.1),{pace:1.2,low:.25,carry:'aim'});
      const f = man.f; f.rest = 'stand'; f.low = .12; f.shots = 0; f.sure = true; f.mark = p.mesh.position.clone().setY(p.mesh.position.y+.8);
      for(;;){ yield* pause(6+5*rng()); f.low = .05+.15*rng(); }
    },
    *runs(man,delay){
      yield* pause(delay);
      const x = man.x-26-20*rng();
      yield* orders.go(man,man.x-9,man.z-7,{pace:4.6,low:.4}); yield* orders.wait(man,.5,{stance:'kneeling',carry:'aim',face:0});
      yield* orders.go(man,x,roadZ(x)-48,{pace:4.8,low:.2}); yield* orders.go(man,x-40,roadZ(x)-105,{pace:4.3,low:.1});
      man.alive = false; man.gone = true; man.mesh.visible = false;
    },
    // Out of the smoke with his hands up, towards those who are coming down.
    *yields(man){
      const side = man.z>roadZ(man.x)?1:-1; let x = man.x, best = -1;
      for(let k=-12;k<=12;k+=3){ const d = Math.min(...wrecks().map(e=>Math.hypot(e.mesh.position.x-man.x-k,e.mesh.position.z-roadZ(man.x+k)-side*9)))-.25*Math.abs(k); if(d>best){ best = d; x = man.x+k; } }
      yield* orders.go(man,x,roadZ(x)+side*9,{pace:1.7,low:.3,carry:'hand'});
      yield* orders.wait(man,1e9,{stance:'yield',carry:'ready',face:.1});
    },
    // Hit, but not dead: away from it on his elbows, then no further.
    *crawls(man){
      const a = Math.atan2(man.x*0-1,man.z-roadZ(man.x))+(rng()-.5), far = 3.5+4*rng();
      yield* orders.go(man,man.x+Math.sin(a)*far,man.z+Math.cos(a)*far,{crawl:true});
      const f = man.f; f.rest = rng()<.5?'sit':'prone'; f.face = f.look; f.carry = 'aim'; yield* pause(1.5);
      if(f.rest==='sit') for(;;){ f.errand = {kind:'wound',age:0,long:30,w:0}; yield* pause(30); }
      yield* pause(1e9);
    }
  };
  return parts;
};
