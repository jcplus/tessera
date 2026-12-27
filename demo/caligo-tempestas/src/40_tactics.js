// What the men on either side think of. Nobody runs about for its own sake: a
// place is chosen because the enemy cannot see into it and it sees the enemy;
// one of a pair moves while the other fires; what cannot be seen is not aimed at.
REGISTRY.tactics = function(T,{solid=()=>null,height,roadZ,rim,infantry,enemies,squad,crags,firstContact,sees,fires}){
  const rng = makeRng(31337), V = (x=0,y=0,z=0)=>new T.Vector3(x,y,z), a = V(), b = V();
  const rocks = crags.map(c=>({type:c.r>1.9?'ifv':'scout',alive:true,mesh:{position:V(c.x,height(c.x,c.z),c.z)},r:c.r}));
  let shields = [];
  const clear = (from,to,own)=>{ const hit = firstContact(from,to,own?shields.filter(s=>s!==own):shields,height); return !hit || hit.t>.97; };
  const eye = man=>({prone:.42,crawl:.35,kneeling:1.0,stand:1.45,go:1.3,hands:.7,sit:.7}[man.f.stance]??.9);
  const eyes = side=>side ? [...rim.filter(m=>m.alive).slice(0),...squad].map(o=>V(o.mesh.position.x,o.mesh.position.y+(o.f?.45:2.6),o.mesh.position.z)) :
    [...infantry.filter(m=>m.alive && m.f && !m.dismount),...enemies.filter(e=>e.alive)].map(o=>V(o.mesh.position.x,o.mesh.position.y+(o.f?.8:2),o.mesh.position.z));
  // A few of them stand for all; which ones changes from time to time.
  const some = (list,n)=>{ const out = []; for(let i=0;i<n && list.length;i++) out.push(list.splice(Math.floor(rng()*list.length),1)[0]); return out; };
  const hot = (x,z)=>enemies.some(e=>!e.alive && Math.hypot(e.mesh.position.x-x,(e.mesh.position.z-z)*1.15)<(e.type==='ammotruck'?10:e.type==='scout'?3.4:6.2));
  const friendInWay = (man,from,to)=>{
    const dx = to.x-from.x, dz = to.z-from.z, l = Math.hypot(dx,dz)||1, reach = Math.min(l,45);
    for(const o of man.f.side?infantry:rim){ if(o===man || !o.alive || o.mountedOn) continue; const px = o.mesh.position.x-from.x, pz = o.mesh.position.z-from.z, u = (px*dx+pz*dz)/l; if(u>.6 && u<reach && Math.abs(px*dz-pz*dx)/l<.75) return true; }
    return false;
  };

  // ---- whom to shoot at: whom he can see, the dangerous before the near
  function pick(man){
    const f = man.f;
    if(f.order?.alive) return f.order;
    const from = a.copy(man.mesh.position); from.y += eye(man); let best = null, most = -1e9;
    const men = (f.side?rim:infantry).filter(o=>o.alive && o.f && !o.mountedOn && !o.dismount && o.f.stance!=='yield' && !o.gone);
    for(const o of some(men.slice(),7)){
      const at = o.mesh.position; b.copy(at).setY(at.y+Math.min(.8,eye(o)*.75));
      const far = b.distanceTo(from), worth = (o.f.tube?6:0)+(o.f.gun==='machine'?2:0)+(o.f.v>1?1.6:0)+(o.f.quiet?-1.5:0)-far*.03+(o===f.foe?1:0)+rng()*1.2;
      if(worth>most && clear(from,b) && !friendInWay(man,from,b)){ most = worth; best = o; }
    }
    if(best){ man.sight = {at:best.mesh.position.clone(),t:0}; return best; }
    // Machine guns on armour that has shown itself: its glass and its crew.
    if(f.gun==='machine'){ const iron = (f.side?squad:enemies.filter(e=>e.type!=='supertank')).filter(o=>o.alive && !(o.low>.6)); for(const o of some(iron,2)){ b.copy(o.mesh.position); b.y += f.side?2.4:1.8; if(clear(from,b,o) && !friendInWay(man,from,b)) return o; } }
    // Else where he last saw one, so that they stay down.
    if(man.sight && (man.sight.t+=1)<3) return {alive:true,ghost:true,f:{},mesh:{position:man.sight.at}};
    return null;
  }

  // ---- where to be
  function* search(man,want){
    const f = man.f, foes = some(eyes(f.side),4), list = [], near = want.reach;
    for(const e of enemies){
      const p = e.mesh.position; if(Math.abs(p.x-man.x)>near+6) continue;
      const long = e.type==='scout'?1.5:e.type==='ammotruck'||e.type==='truck'||e.type==='supertank'?4.9:4.1, deep = (e.type==='scout'?1.0:1.75)+.95;
      if(Math.abs(e.curSpeed)>.4) continue;
      for(const s of [-1,1]) list.push({x:p.x+s*(long-.35),z:p.z-deep,step:[s*1.25,.15],fire:'kneeling',hide:'kneeling',bonus:1.5});
      list.push({x:p.x+(rng()-.5)*long,z:p.z-deep,hide:'kneeling',fire:'kneeling',bonus:.2});
    }
    for(const c of rocks) if(Math.hypot(c.mesh.position.x-man.x,c.mesh.position.z-man.z)<near+4) for(const s of [-1,1]){
      const back = f.side?-1:1; list.push({x:c.mesh.position.x+s*c.r*.62,z:c.mesh.position.z+back*(c.r+.55),step:[s*.95,0],hide:'kneeling',fire:'kneeling',bonus:1.8});
    }
    for(let i=0;i<11;i++){ const u = rng()*6.283, d = 2+near*Math.sqrt(rng())*.9; list.push({x:man.x+Math.cos(u)*d+want.x*near*.4,z:man.z+Math.sin(u)*d*.7+want.z*near*.4,hide:'prone',fire:'prone',bonus:0}); }
    let best = null, most = -1e9, n = 0;
    for(const c of list){
      const d = Math.hypot(c.x-man.x,c.z-man.z), off = Math.abs(c.z-roadZ(c.x)); if(d>near*1.25 || solid(c.x,c.z) || hot(c.x,c.z) || off>46 || f.side && c.z>roadZ(c.x)+30) continue;
      if((f.side?infantry:rim).some(o=>o!==man && o.alive && o.mind?.spot && Math.hypot(o.mind.spot.x-c.x,o.mind.spot.z-c.z)<1.9)) continue;
      const y = height(c.x,c.z), fx = c.x+(c.step?.[0]||0), fz = c.z+(c.step?.[1]||0); let safe = 0, view = 0;
      for(const e of foes){ if(!clear(e,b.set(c.x,y+(c.hide==='prone'?.30:.8),c.z))) safe++; if(clear(b.set(fx,height(fx,fz)+(c.fire==='prone'?.42:1.0),fz),e)) view++; }
      const k = foes.length||1, worth = c.bonus+2.6*safe/k+(view?1.5+.8*view/k:-1.4)-d*want.near+(c.x-man.x)*want.x*.16+(c.z-man.z)*want.z*.16+rng()*.5;
      if(worth>most){ most = worth; best = c; }
      if(++n%2===0) yield null;
    }
    return best || {x:man.x,z:man.z,hide:'prone',fire:'prone'};
  }
  const pairOf = man=>{ const list = man.rim?rim:infantry, o = list[list.indexOf(man)^1]; return o?.alive && o.f && !o.dismount && !o.f.script ? o : null; };
  const busy = o=>o && (o.mind?.phase==='go' || o.f.load>0);

  // Who does what in the column, by the clock of the fight.
  function wantOf(man,t){
    const role = man.mind.role;
    if(t<7) return {reach:12,near:.17,x:0,z:-.3};
    if(t>66) return {reach:13,near:.05,x:-.2,z:-1};
    if(role==='flank' && t>20 && t<56) return {reach:12,near:.03,x:-.75,z:1.15};
    return {reach:11,near:.10,x:0,z:0};
  }
  function begin(man,role){ man.mind = {role,phase:'look',clock:0,turns:0,spot:null,seek:null}; man.f.quiet = false; man.f.idle = 0; }
  function column(man,dt,t){
    const f = man.f, m = man.mind, mate = pairOf(man);
    if(!m || f.script || f.roll || f.dying) return;
    if(f.order?.alive){ f.quiet = false; f.rest = f.stance==='prone'?'prone':'kneeling'; if(m.phase!=='go') return; }
    if(f.launch && t>f.launch-6){ f.quiet = false; f.goal = f.goal && t<f.launch-4 ? f.goal : null; return; }
    m.clock -= dt;
    if(m.seek){ const r = m.seek.next(); if(r.done){ m.seek = null; m.spot = r.value; m.phase = 'go'; m.turns = 0; m.clock = 9; const d = Math.hypot(m.spot.x-man.x,m.spot.z-man.z);
        f.goal = [m.spot.x,m.spot.z]; f.crawling = d<3.2 && f.stance==='prone' && f.fear>.5; f.pace = f.crawling?1:4.2+.8*rng(); f.low = .35+.35*rng(); f.quiet = false; } return; }
    if(m.phase==='look'){ m.seek = search(man,wantOf(man,t)); return; }
    if(m.phase==='go'){
      // Somebody or something in the way: where he has got to will have to do.
      const left = f.goal ? Math.hypot(f.goal[0]-man.x,f.goal[1]-man.z) : 0;
      if(left<(m.least??1e9)-.25){ m.least = left; m.stuck = 0; } else if((m.stuck=(m.stuck||0)+dt)>1.7){ m.clock = -1; m.spot = {x:man.x,z:man.z,hide:'prone',fire:'prone'}; }
      if(!f.goal || m.clock<0){ if(m.clock<0) f.goal = null; m.least = 1e9; m.stuck = 0; m.phase = 'hide'; m.clock = .5+.9*rng(); }
      return;
    }
    if(m.phase==='hide'){
      f.quiet = true; f.rest = m.spot.hide; f.duckTo = 1;
      if(!f.load && f.rounds<(f.gun==='machine'?30:11)) f.load = .001;
      if(m.clock<0 && !f.load && f.fear<.9){
        // His turn, unless the other is out there now and all is well.
        m.phase = 'peek'; m.clock = 3.4+3.2*rng(); f.quiet = false; f.duckTo = 0; f.rest = m.spot.fire;
        if(m.spot.step){ f.goal = [m.spot.x+m.spot.step[0],m.spot.z+m.spot.step[1]]; f.side_ = true; f.low = .55; }
      }
      return;
    }
    if(m.phase==='peek' && (m.clock<0 || f.fear>1.25 || f.load>0)){
      m.turns++; f.quiet = true;
      if(m.spot.step){ f.goal = [m.spot.x,m.spot.z]; f.side_ = true; }
      m.phase = 'hide'; m.clock = 1.0+1.5*rng()+f.fear;
      const spoilt = hot(m.spot.x,m.spot.z), due = m.turns>=(m.role==='flank'?1:3);
      if(spoilt || due && !busy(mate)){
        // The other one gives fire while he goes.
        if(mate?.mind){ const o = mate.mind; if(o.phase==='hide'){ o.clock = 0; } else if(o.phase==='peek') o.clock = Math.max(o.clock,2.6); }
        m.phase = 'look'; f.side_ = false; f.goal = null;
      }
    }
  }
  // On the ridge: fire by turns, then back below the edge, along it, and up again
  // somewhere else before the answer comes.
  function* shift(man){
    const x0 = man.x, way = rng()<.5?-1:1;
    for(const w of [way,-way]) for(const d of [2.2+3.2*rng(),1.4+1.6*rng()]){
      const x = x0+w*d; if(x<-84 || x>26 || rim.some(o=>o!==man && o.alive && Math.abs((o.mind?.spot?.x??o.x)-x)<1.9)) continue;
      for(let z=man.z+2;z>man.z-3.5;z-=.5){ if(!solid(x,z) && sees(x,z)) return {x,z}; yield null; }
    }
    return null;
  }
  function ridge(man,dt,t){
    const f = man.f, m = man.mind ??= {phase:'fire',clock:7+17*rng(),spot:{x:man.x,z:man.z}}, i = rim.indexOf(man);
    if(f.script || f.roll || f.dying) return;
    f.rest = 'prone';
    // Two of the three machine guns speak while the third feeds and cools.
    const speaks = f.gun!=='machine' || Math.floor(t/3.1+.2)%3!==((i-1)/4)%3;
    f.quiet = !f.order?.alive && (!speaks || m.phase!=='fire');
    if(m.route){
      if(!f.goal){ const next = m.route.shift(); if(!next){ m.route = null; m.phase = 'fire'; m.clock = 11+10*rng(); return; } f.goal = next.at; f.crawling = !next.run; f.back = !!next.back; f.pace = 3.6; f.low = .9; }
      return;
    }
    if(m.seek){ const r = m.seek.next(); if(r.done){ m.seek = null; const s = r.value;
        if(s){ m.spot = s; m.phase = 'shift'; const far = Math.abs(s.x-man.x)>2.6; m.route = [{at:[man.x+(s.x-man.x)*.12,man.z+1.7],back:true},{at:[s.x,s.z+1.7],run:far},{at:[s.x,s.z]}]; } else m.clock = 4+4*rng(); } return; }
    if((m.clock-=dt)<0 && !f.order?.alive && !f.load && !busy(pairOf(man))){
      // Never more than three off the line at once.
      if(rim.filter(o=>o.alive && o.mind && (o.mind.route || o.mind.seek)).length<Math.min(3,rim.filter(o=>o.alive).length/3)) m.seek = shift(man); else m.clock = 1+2*rng();
    }
  }
  // Two who can see him are given one man to deal with.
  const orders = [];
  function order(victim,t){ if(victim?.alive && !orders.some(o=>o.victim===victim)){ victim.marked = true; orders.push({victim,until:t+6,next:0,by:[]}); } }
  function command(dt,t){
    shields = [...enemies.filter(e=>!e.gone).map(e=>({type:e.type,alive:true,mesh:e.mesh})),...rocks];
    for(let i=orders.length-1;i>=0;i--){
      const o = orders[i], v = o.victim;
      if(!v.alive || t>o.until){ for(const m of o.by){ m.f.order = null; m.f.sure = false; } v.marked = false; orders.splice(i,1); continue; }
      if(t<o.next) continue; o.next = t+1.4;
      for(const m of o.by){ m.f.order = null; m.f.sure = false; } o.by = [];
      const p = v.mesh.position, own = (v.rim?infantry:rim).filter(m=>m.alive && m.f && !m.dismount && !m.f.script && !m.f.goal && !m.f.launch && m.f.stance!=='yield').sort((x,y)=>x.mesh.position.distanceTo(p)-y.mesh.position.distanceTo(p));
      for(const m of own){ a.copy(m.mesh.position); a.y += Math.max(.42,eye(m)); b.copy(p); b.y += .55; if(!clear(a,b) || friendInWay(m,a,b)) continue; m.f.order = v; m.f.sure = true; m.f.turn = 0; m.f.quiet = false; if(m.f.rounds<8) m.f.rounds = 12; o.by.push(m); if(o.by.length>=3) break; }
      if(!o.by.length){ const iron = (v.rim?enemies.filter(e=>e.alive && e.type==='ifv'):squad); for(const e of iron){ e.foe = v; e.look = e.lookIn = 2.4; } }
    }
  }
  return {pick,begin,column,ridge,order,command,clear,get orders(){ return orders; }};
};
