// A man who no longer holds himself up. Sixteen weights on fixed lengths, with
// what is left of his strength in the first moments; then the bones are laid
// along them. No two fall alike.
REGISTRY.limp = function(T,ground){
  const N = ['pelvis','chest','head','upperArmL','upperArmR','forearmL','forearmR','handL','handR','thighL','thighR','shinL','shinR','footL','footR','pack'];
  const R = [.12,.13,.105,.09,.09,.055,.055,.045,.045,.10,.10,.07,.07,.06,.06,.13];
  const I = Object.fromEntries(N.map((n,i)=>[n,i]));
  // Pairs: which, how stiff, and whether the length is exact or only a least.
  const RODS = [['pelvis','chest',1],['pelvis','thighL',1],['pelvis','thighR',1],['thighL','thighR',1],['chest','upperArmL',1],['chest','upperArmR',1],['upperArmL','upperArmR',1],
    ['upperArmL','thighL',.3],['upperArmR','thighR',.3],['upperArmL','thighR',.4],['upperArmR','thighL',.4],['pelvis','upperArmL',.5],['pelvis','upperArmR',.5],['chest','thighL',.5],['chest','thighR',.5],
    ['chest','head',1],['head','upperArmL',.25],['head','upperArmR',.25],['chest','pack',1],['pack','upperArmL',1],['pack','upperArmR',1],['pack','pelvis',.7],
    ['upperArmL','forearmL',1],['forearmL','handL',1],['upperArmR','forearmR',1],['forearmR','handR',1],['thighL','shinL',1],['shinL','footL',1],['thighR','shinR',1],['shinR','footR',1]]
    .map(([a,b,k])=>[I[a],I[b],k]);
  const LEAST = [['thighL','footL',.40],['thighR','footR',.40],['upperArmL','handL',.26],['upperArmR','handR',.26],['shinL','shinR',.17],['footL','footR',.16],['head','pelvis',.52],
    ['handL','pelvis',.20],['handR','pelvis',.20],['forearmL','chest',.24],['forearmR','chest',.24],['shinL','chest',.42],['shinR','chest',.42],['handL','handR',.12]].map(([a,b,d])=>[I[a],I[b],d]);
  const V = ()=>new T.Vector3(), a = V(), b = V(), c = V(), x = V(), y = V(), z = V(), m = new T.Matrix4();
  const down = new T.Vector3(0,-1,0);

  // Torn through at the waist: each half keeps a weight there of its own.
  const lower = i=>i===0 || i>=9 && i<=14;
  function halve(w){
    const {p} = w, own = p.length, waist = p[0].clone().lerp(p[1],.5);
    for(let k=0;k<2;k++) for(const l of [p,w.was,w.start]) l.push(waist.clone());
    w.G = own; w.P = own+1;
    w.rods = w.rods.flatMap(([i,j,k])=>{
      if(lower(i)===lower(j)) return [[i,j,k]];
      const [a,b] = lower(i)?[i,j]:[j,i];
      if(a===0 && b===1) return [[0,w.G,1],[w.P,1,1]];
      return b===1 ? [[w.G,a,1]] : a===0 ? [[w.P,b,1]] : [];
    });
    w.halves = [V().set(Math.random()-.5,.2+.5*Math.random(),Math.random()-.5),V().set(Math.random()-.5,.4+.6*Math.random(),Math.random()-.5)].map(v=>v.multiplyScalar(5));
  }
  function drop(man,{push=V(),part='chest',lift=0,spin=0,going=V(),hold=.18+.4*Math.random(),cuts=[],tear=1}={}){
    const root = man.mesh, rig = root.userData.rig, B = rig.bones;
    root.updateWorldMatrix(true,true);
    const p = N.map(n=>n==='pack'?B.chest.localToWorld(V().set(0,-.02,-.25)):B[n].getWorldPosition(V()));
    const w = man.limp = {p,was:p.map(q=>q.clone()),start:p.map(q=>q.clone()),age:0,left:0,quiet:0,done:false,hold,turn:[Math.random(),Math.random()],going:going.clone(),size:root.scale.x};
    w.rods = RODS.map(([i,j,k])=>[i,j,k]);
    if(cuts.includes('lumbar')) halve(w);
    w.rods = w.rods.map(([i,j,k])=>[i,j,k,Math.max(.05,p[i].distanceTo(p[j]))]);
    // The bones know their own lengths, also where the pose had them pulled.
    for(const r of w.rods) for(const [u,v,n] of [['upperArm','forearm','forearm'],['forearm','hand','hand'],['thigh','shin','shin'],['shin','foot','foot']]) for(const s of ['L','R'])
      if(r[0]===I[u+s] && r[1]===I[v+s]) r[3] = B[n+s].position.length()*w.size;
    // What is torn off has a weight of its own where it hung before.
    w.cuts = cuts.filter(bone=>bone!=='lumbar').map(bone=>{
      const chain = {upperArm:['upperArm','forearm','hand'],forearm:['forearm','hand'],thigh:['thigh','shin','foot'],shin:['shin','foot']}[bone.slice(0,-1)].map(n=>I[n+bone.at(-1)]);
      const top = p.length; for(const l of [p,w.was,w.start]) l.push(p[chain[0]].clone());
      w.rods = w.rods.map(q=>chain.includes(q[0]) && chain.includes(q[1]) ? [q[0]===chain[0]?top:q[0],q[1]===chain[0]?top:q[1],q[2],q[3]] : q).filter(q=>!chain.slice(1).includes(q[0])===!chain.slice(1).includes(q[1]) || q[0]===top || q[1]===top);
      return {bone,top,chain,fling:V().set(1.4*(Math.random()-.5),.3+.8*Math.random(),1.4*(Math.random()-.5)).multiplyScalar((3+5*Math.random())*tear).clampLength(0,9.5)};
    });
    w.torn = new Set(w.cuts.flatMap(c=>c.chain.slice(1)));
    w.least = LEAST.filter(l=>!w.torn.has(l[0]) && !w.torn.has(l[1]) && !(w.halves && lower(l[0])!==lower(l[1])));
    // What still hangs together comes to rest together.
    const of = p.map((_,i)=>i), root_ = i=>of[i]===i?i:root_(of[i]);
    for(const [i,j,k] of w.rods) if(k===1) of[root_(i)] = root_(j);
    const bodies = new Map(); p.forEach((_,i)=>{ if(w.cuts.some(c=>c.chain[0]===i) && !w.rods.some(q=>q[2]===1 && (q[0]===i || q[1]===i))) return; const k = root_(i); bodies.has(k)?bodies.get(k).push(i):bodies.set(k,[i]); });
    w.bodies = [...bodies.values()].map(own=>({own,trunk:own.filter(i=>i<2),low:0}));
    const mid = p[I.chest], hit = I[part]??I.chest;
    p.forEach((q,i)=>{
      // Struck in one place: the rest is dragged along by the frame of him.
      const near = Math.exp(-q.distanceTo(p[hit])*3.2), v = going.clone().addScaledVector(push,.25+.75*near);
      v.y += lift*(.7+.6*Math.random());
      v.x += spin*(q.z-mid.z); v.z -= spin*(q.x-mid.x);
      v.x += (Math.random()-.5)*.5; v.z += (Math.random()-.5)*.5;
      const c = w.cuts.find(c=>c.top===i || c.chain.indexOf(i)>0); if(c) v.multiplyScalar(1.25).add(c.fling);
      if(w.halves) v.add(w.halves[+!(lower(i) || i===w.G || c && lower(c.chain[0]))]);
      w.was[i].copy(q).addScaledVector(v,-1/120);
    });
    const gun = rig.rifle; gun.visible = true;
    scatter(man,w,gun,push,going);
    man.fall ??= {};
    return w;
  }
  // His rifle goes its own way: two ends and a rod.
  function scatter(man,w,gun,push,going){
    gun.updateWorldMatrix(true,false);
    const ends = [[0,0,-.28],[0,.016,.40]].map(e=>gun.localToWorld(V().set(...e)));
    const fling = going.clone().addScaledVector(push,.35).add(a.set((Math.random()-.5)*1.6,.4+Math.random(),(Math.random()-.5)*1.6));
    w.gun = {ends,was:ends.map(e=>e.clone().addScaledVector(fling,-1/120).add(b.set((Math.random()-.5)*.006,(Math.random()-.5)*.006,(Math.random()-.5)*.006))),long:ends[0].distanceTo(ends[1]),roll:(Math.random()<.5?-1:1)*1.45};
  }
  // How far each joint goes. What is beyond is brought back, and its speed with it.
  const X = V(), Y = V(), Z = V(), d = V(), e = V(), n = V(), up_ = V(), fix = V(), clip = (v,lo,hi)=>Math.min(hi,Math.max(lo,v));
  function nudge(w,i,j,want,long,by){
    // j belongs at want from i.
    fix.copy(want).multiplyScalar(long).add(w.p[i]).sub(w.p[j]).multiplyScalar(by);
    fix.clampLength(0,.03);
    w.p[j].add(fix); w.was[j].addScaledVector(fix,1); w.p[i].addScaledVector(fix,-.3); w.was[i].addScaledVector(fix,-.3);
  }
  function frame(w,p,l,r_){ const arm = l===3; X.subVectors(p[r_],p[l]); Y.subVectors(p[arm?1:w.G??1],p[arm?w.P??0:0]).normalize(); X.addScaledVector(Y,-X.dot(Y)).normalize(); Z.crossVectors(X,Y); }
  function joints(w){
    const {p} = w;
    // The shoulders turn on the hips only so far.
    frame(w,p,9,10); a.subVectors(p[4],p[3]); let t = Math.atan2(-a.dot(Z),a.dot(X)); const most = .62;
    if(Math.abs(t)>most && !w.halves){
      const turn = (clip(t,-most,most)-t)*.5;
      for(const i of [3,4]){ b.subVectors(p[i],p[1]).applyAxisAngle(Y,turn).add(p[1]).sub(p[i]); p[i].add(b); w.was[i].addScaledVector(b,.85); }
      for(const i of [9,10]){ b.subVectors(p[i],p[0]).applyAxisAngle(Y,-turn*.5).add(p[0]).sub(p[i]); p[i].add(b); w.was[i].addScaledVector(b,.85); }
    }
    for(const limb of [[9,11,13,-1,0],[10,12,14,1,0],[3,5,7,-1,1],[4,6,8,1,1]]){
      const [h,k,f,o,arm] = limb;
      if(w.torn.has(k)) continue;
      frame(w,p,arm?3:9,arm?4:10);
      d.subVectors(p[k],p[h]); let long = d.length()||1e-6; d.divideScalar(long);
      const flex = Math.atan2(d.dot(Z),-d.dot(Y)), side = Math.asin(clip(d.dot(X)*o,-1,1));
      const F = arm?clip(flex<-2.4?flex+6.283:flex,-.75,2.9):clip(flex<-2.2?flex+6.283:flex,-.28,2.0), S = arm?clip(side,-.55,1.45):clip(side,-.28,.72);
      if(Math.abs(F-flex)>.004 || Math.abs(S-side)>.004){
        d.copy(Y).multiplyScalar(-Math.cos(F)*Math.cos(S)).addScaledVector(Z,Math.sin(F)*Math.cos(S)).addScaledVector(X,o*Math.sin(S));
        nudge(w,h,k,d,long,.5);
      }
      if(w.torn.has(f)) continue;
      // A hinge: in its plane from straight to folded, very little across it.
      // Its axis follows the trunk, but never jumps: with the limb straight out to
      // the side the trunk says nothing about it.
      const kept = (w.axes ??= {})[k] ??= X.clone();
      n.copy(X).addScaledVector(d,-X.dot(d)); const sure = Math.min(1,n.lengthSq()*2.5);
      n.normalize().multiplyScalar(sure*.10); kept.addScaledVector(d,-kept.dot(d)); if(kept.lengthSq()<.01) kept.copy(n); kept.normalize(); if(kept.dot(n)<0 && w.age>.1) n.multiplyScalar(0); n.add(kept).addScaledVector(d,-n.dot(d)).normalize(); kept.copy(n); up_.copy(d).negate(); Z.crossVectors(n,up_);
      e.subVectors(p[f],p[k]); long = e.length()||1e-6; e.divideScalar(long);
      const fore = e.dot(Z)*(arm?1:-1), bend = Math.atan2(fore,e.dot(d)), across = e.dot(n), A = clip(across,arm?-.75:-.26,arm?.75:.26), C = arm ? clip(bend<-2?bend+6.283:bend,-.05,2.5) : clip(bend<-2?bend+6.283:bend,0,2.35);
      if(Math.abs(bend-C)>.004 || Math.abs(A-across)>.004){
        const r_ = Math.sqrt(1-A*A);
        e.copy(d).multiplyScalar(Math.cos(C)*r_).addScaledVector(Z,(arm?1:-1)*Math.sin(C)*r_).addScaledVector(n,A);
        nudge(w,k,f,e,long,.5);
      }
    }
    // The head on its neck.
    frame(w,p,3,4); d.subVectors(p[2],p[1]); const long = d.length()||1e-6; d.divideScalar(long); const lean = Math.acos(clip(d.dot(Y),-1,1));
    if(lean>.8){ d.addScaledVector(Y,-d.dot(Y)).normalize().multiplyScalar(Math.sin(.8)).addScaledVector(Y,Math.cos(.8)); nudge(w,1,2,d,long,.5); }
  }
  function step(w,dt){
    const {p,was} = w, R_ = i=>R[i]??.06, tone = Math.max(0,1-w.age/w.hold);
    for(let i=0;i<p.length;i++){
      const q = p[i], k = was[i];
      // Lying, it loses what is left of its motion; what is still in the air does not.
      x.subVectors(q,k).multiplyScalar(w.low && q.y-ground(q.x,q.z)<.4?Math.max(.90,.998-.03*w.low):.998);
      k.copy(q); q.add(x); q.y -= 9.8*dt*dt;
    }
    // The knees still try, less every moment.
    if(tone>0) for(const i of [0,1,9,10,11,12,13,14]) if(!w.torn.has(i)){
      a.copy(w.start[i]).addScaledVector(w.going,w.age);
      p[i].lerp(a,.09*tone*(i>10?.5:1));
    }
    // Flesh is not string: joined parts drag each other's speed along.
    for(const [i,j,k] of w.rods) if(k===1){ x.subVectors(p[i],was[i]).sub(y.subVectors(p[j],was[j])).multiplyScalar(.022); was[i].add(x); was[j].sub(x); }
    // The hands go out towards where he falls.
    if(tone>0 && !w.cuts.length){ a.subVectors(p[1],was[1]).setY(0).multiplyScalar(120); if(a.length()>.4){ a.clampLength(0,1.6).multiplyScalar(.30); a.y = -.30; for(const [i,o] of [[7,-1],[8,1]]){ b.copy(p[1]).add(a); b.x += o*.12*Math.sign(p[4].x-p[3].x||1); p[i].lerp(b,.030*tone); } } }
    for(let round=0;round<9;round++){
      for(const [i,j,k,long] of w.rods){
        x.subVectors(p[j],p[i]); const d = x.length()||1e-6; x.multiplyScalar((d-long)/d*.5*k);
        p[i].add(x); p[j].sub(x);
      }
      for(const [i,j,least] of w.least){
        x.subVectors(p[j],p[i]); const d = x.length()||1e-6, min = least*w.size;
        if(d<min){ x.multiplyScalar((d-min)/d*.5); p[i].add(x); p[j].sub(x); }
      }
      if(round%3===2) joints(w);
      for(let i=0;i<p.length;i++){
        const low = ground(p[i].x,p[i].z)+R_(i)*.72;
        if(p[i].y<low){
          p[i].y = low;
          // Snow holds what comes down on it.
          was[i].x += (p[i].x-was[i].x)*.16; was[i].z += (p[i].z-was[i].z)*.16; was[i].y = p[i].y;
        }
      }
    }
    // Lengths, joints and ground never quite agree, and would pull at him for
    // ever. Once down, each piece may move less and less, and then lies still.
    for(const {own,low} of w.bodies) if(low>.5){
      const most = dt*3.2*Math.max(0,1-(low-.5)/2.1)**2;
      for(const i of own){ x.subVectors(p[i],was[i]); const far = x.length(); if(far>most) p[i].copy(was[i]).addScaledVector(x,most/far); }
    }
    const g = w.gun;
    for(const [i,e] of g.ends.entries()){ x.subVectors(e,g.was[i]); g.was[i].copy(e); e.add(x); e.y -= 9.8*dt*dt; }
    for(let round=0;round<4;round++){
      x.subVectors(g.ends[1],g.ends[0]); const d = x.length()||1e-6; x.multiplyScalar((d-g.long)/d*.5); g.ends[0].add(x); g.ends[1].sub(x);
      for(const [i,e] of g.ends.entries()){ const low = ground(e.x,e.z)+.03; if(e.y<low){ e.y = low; g.was[i].lerp(e,.4); g.was[i].y = e.y; } }
    }
  }
  // A limb by itself: put where its own weights are, whatever it hung from.
  const inv = new T.Quaternion();
  function loose(root,B,cut,names,at,p,chain,arm){
    const bone = B[names[0]], parent = bone.parent;
    parent.updateWorldMatrix(true,false);
    bone.position.copy(p[cut.top]); parent.worldToLocal(bone.position);
    parent.getWorldQuaternion(inv);
    chain(inv.clone(),names,at,arm);
  }
  const basis = (right,up)=>{ x.copy(right).normalize(); y.copy(up).addScaledVector(x,-up.dot(x)).normalize(); z.crossVectors(x,y); return new T.Quaternion().setFromRotationMatrix(m.makeBasis(x,y,z)); };
  // A straight limb does not say which way round it is. The bone keeps to how it
  // lay, and comes round to a new answer at the pace flesh rolls over.
  const held = V(), side = V();
  function roll(w,name,x,y,most){
    const last = (w.rolls ??= {})[name];
    if(last){
      held.copy(last).addScaledVector(y,-last.dot(y));
      if(held.lengthSq()>1e-4){
        held.normalize(); const t = Math.atan2(side.crossVectors(held,x).dot(y),held.dot(x));
        if(Math.abs(t)>most) x.copy(held).applyAxisAngle(y,Math.sign(t)*most);
      }
      last.copy(x);
    } else w.rolls[name] = x.clone();
  }
  function lay(man,w,dt){
    const root = man.mesh, rig = root.userData.rig, B = rig.bones, {p} = w, at = V();
    root.position.set(p[0].x,ground(p[0].x,p[0].z),p[0].z); root.quaternion.identity();
    B.pelvis.position.subVectors(p[0],root.position).divideScalar(w.size);
    const hip = basis(a.subVectors(p[10],p[9]),b.subVectors(p[w.G??1],p[0])), rib = basis(a.subVectors(p[4],p[3]),b.subVectors(p[1],p[w.P??0]));
    B.pelvis.quaternion.copy(hip);
    const loin = w.halves ? rib.clone() : hip.clone().slerp(rib,.5);
    if(w.halves) B.lumbar.position.copy(p[1]).sub(p[0]).divideScalar(w.size).sub(a.copy(B.chest.position).applyQuaternion(rib)).applyQuaternion(inv.copy(hip).invert());
    B.lumbar.quaternion.copy(hip).invert().multiply(loin); B.chest.quaternion.copy(loin).invert().multiply(rib);
    const back = rib.clone().invert();
    a.subVectors(p[2],p[1]).applyQuaternion(back).normalize();
    const nod = new T.Quaternion().setFromUnitVectors(b.set(0,1,0),a);
    B.neck.quaternion.identity().slerp(nod,.5);
    B.head.quaternion.identity().slerp(nod,.5).multiply(new T.Quaternion().setFromAxisAngle(b.set(0,1,0),(w.turn[0]-.5)*1.1*Math.min(1,w.age)));
    // Thigh and shin share the hinge between them, so that a knee bends as knees do.
    const chain = (turn,bones,at,arm)=>{
      d.subVectors(p[at[1]],p[at[0]]).normalize();
      n.set(1,0,0).applyQuaternion(turn); n.addScaledVector(d,-n.dot(d)).normalize();
      const kept = at.length>2 && w.axes?.[at[1]];
      if(at.length>2){ e.subVectors(p[at[2]],p[at[1]]).normalize(); a.crossVectors(d,e).multiplyScalar(arm?-1:1); if(kept) n.copy(kept); n.multiplyScalar(arm?.22:.5).add(a); if(n.lengthSq()<1e-4) n.set(1,0,0).applyQuaternion(turn); }
      let above = turn;
      bones.forEach((name,i)=>{
        const way = i?e:d; y.copy(way).negate(); x.copy(n).addScaledVector(y,-n.dot(y)).normalize(); roll(w,name,x,y,dt*(w.age<.5?30:w.age<1.5?12:4)); z.crossVectors(x,y);
        const world = new T.Quaternion().setFromRotationMatrix(m.makeBasis(x,y,z));
        B[name].quaternion.copy(above).invert().multiply(world); above = world;
      });
    };
    for(const s of ['L','R']){
      B['clavicle'+s].quaternion.identity();
      const swap = i=>w.cuts.find(c=>c.chain[0]===i)?.top??i;
      for(const [top,names,arm] of [[rib,['upperArm','forearm','hand'],true],[hip,['thigh','shin','foot'],false]]){
        const ids = names.map(n=>I[n+s]), cut = w.cuts.find(c=>ids.includes(c.chain[0]) && c.bone.endsWith(s));
        if(cut && cut.chain[0]===ids[1]){ chain(top,[names[0]+s],[ids[0],ids[1]],arm); loose(root,B,cut,[names[1]+s],[cut.top,ids[2]],p,chain); }
        else if(cut) loose(root,B,cut,[names[0]+s,names[1]+s],[cut.top,ids[1],ids[2]],p,chain,arm);
        else chain(top,[names[0]+s,names[1]+s],ids,arm);
      }
      B['hand'+s].rotation.set(0,0,0);
      B['foot'+s].rotation.set(.75*Math.min(1,w.age*1.5),(s==='L'?-1:1)*.35*w.turn[1],0);
    }
    const g = w.gun, gun = rig.rifle;
    a.subVectors(g.ends[1],g.ends[0]).normalize();
    gun.quaternion.setFromUnitVectors(b.set(0,0,1),a).multiply(new T.Quaternion().setFromAxisAngle(b.set(0,0,1),g.roll*Math.min(1,w.age*2)));
    gun.position.copy(at.lerpVectors(g.ends[0],g.ends[1],.41)).sub(root.position).divideScalar(w.size);
  }
  function update(man,dt){
    const w = man.limp;
    if(!w || w.done) return false;
    w.left += dt;
    let ran = 0;
    while(w.left>=1/120 && ran++<12){ step(w,1/120); w.left -= 1/120; w.age += 1/120; }
    if(ran>12) w.left = 0;
    // How long each piece has been down: a body by its trunk, a limb by all of it.
    const over = i=>w.p[i].y-ground(w.p[i].x,w.p[i].z);
    // Propped on his pack or an arm he may never lie flat: in time any touch will do.
    for(const b of w.bodies){
      const more = b.low>0?.12:0, flat = b.trunk.length ? b.trunk.every(i=>over(i)<(i?.55:.42)+more) : b.own.every(i=>over(i)<.30+more);
      b.low = flat || w.age>3 && b.own.some(i=>over(i)<.15) ? b.low+dt : 0;
    }
    w.low = w.bodies.find(b=>b.own.includes(0))?.low||0;
    let most = 0; for(const {own} of w.bodies) for(const i of own) most = Math.max(most,w.p[i].distanceToSquared(w.was[i]));
    w.quiet = most<(.09/120)**2 ? w.quiet+dt : 0;
    if(w.quiet>.35 || w.age>9) w.done = true;
    lay(man,w,dt);
    return w.done;
  }
  return {drop,update,names:N,joints};
};
