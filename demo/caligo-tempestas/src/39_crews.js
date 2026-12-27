// The heavy weapons and those who serve them: what each looks for, how fast it
// can be laid, when it may fire, and what the shot does to what carries it.
REGISTRY.sector = function(id,t){
  // On the march each gun has a side of its own to watch: a slow sweep, a stop,
  // a look back, now and then a long one ahead. The same at any second.
  const hash = n=>{const r=Math.sin(id*91.17+n*47.31)*43758.5453;return r-Math.floor(r);}, side = id%2?-1:1, span = 4.6+1.7*hash(1), at = t/span+hash(2), k = Math.floor(at), u = at-k;
  const spot = n=>hash(n*3+5)<.22 ? side*.12*hash(n+9) : side*(.35+1.25*hash(n*7+3)), turn = Math.min(1,Math.max(0,(u-.12)/(.34+.3*hash(k+40)))), e = turn*turn*turn*(turn*(6*turn-15)+10);
  return {yaw:spot(k)+(spot(k+1)-spot(k))*e+.012*Math.sin(t*1.3+id),pitch:.05+.07*hash(k*5+1)+(.07*hash(k*5+6)-.07*hash(k*5+1))*e};
};
REGISTRY.crews = function(T,{height,squad,enemies,rim,infantry,firstContact,discharge,dust,time}){
  const rng = makeRng(5521), wrap = a=>Math.atan2(Math.sin(a),Math.cos(a)), V = ()=>new T.Vector3();
  const p = V(), q = V(), way = V(), local = V();
  //  rad/s, rad/s², up and down
  const LAY = {mech:[1.15,2.6,.42],ifv:[1.05,2.4,.55],supertank:[.62,1.1,.30]};
  function approach(o,key,want,top,acc,dt,round){
    const v = key+'V', off = round?wrap(want-o[key]):want-o[key], wish = Math.sign(off)*Math.min(top,Math.sqrt(2*acc*.7*Math.abs(off)),Math.abs(off)*9);
    o[v] = (o[v]||0)+Math.max(-acc*2*dt,Math.min(acc*2*dt,wish-(o[v]||0))); o[key] += o[v]*dt; if(round) o[key] = wrap(o[key]);
  }
  const sees = (a,b,skip)=>{
    const hit = firstContact(a,b,[...enemies.filter(e=>!e.alive && e!==skip),...[]].map(e=>({mesh:e.mesh,type:e.type,alive:true})),height);
    return !hit || hit.t>.96;
  };
  // Lays the weapon on a point; true when the barrel really points there.
  function lay(o,part,at,point,kind,speed,dt){
    part.updateWorldMatrix(true,false);
    p.set(...at).applyMatrix4(part.matrixWorld); way.copy(point).sub(p); const far = way.length(); way.y += .5*9.8*(far/speed)**2; way.normalize();
    const yaw = Math.atan2(way.x,way.z)-o.mesh.rotation.y, pitch = Math.asin(way.y), [top,acc,up] = LAY[kind];
    approach(o,'turretYaw',yaw,top,acc,dt,true); approach(o,'gunPitch',pitch-(o.trim||0),up,acc,dt);
    q.set(0,0,1).transformDirection(part.matrixWorld);
    // Suspension and slope are taken out by the sight.
    const err = pitch-Math.asin(q.y); if(Math.abs(err)<.2 && Math.abs(o.gunPitchV||0)<.05) o.trim = Math.max(-.15,Math.min(.15,(o.trim||0)-err*Math.min(1,dt*3)));
    return q.angleTo(way);
  }
  // ---- what a shot does to its carrier
  const spring = (o,x,v,k,c,dt)=>{ o[v] = (o[v]||0)+(-k*o[x]-c*(o[v]||0))*dt; o[x] += o[v]*dt; };
  function settleBody(o,dt){
    if(o.type){
      const r = o.rock ??= {pitch:0,roll:0,surge:0}; for(let n=0;n<2;n++) for(const x of ['pitch','roll','surge']) spring(r,x,x+'V',x==='surge'?42:o.type==='supertank'?46:68,x==='surge'?7:4.6,dt/2);
    } else {
      const r = o.push ??= {x:0,z:0,pitch:0,roll:0,drop:0}; for(let n=0;n<2;n++) for(const x of ['x','z','pitch','roll','drop']) spring(r,x,x+'V',52,x==='pitch'||x==='roll'?5.2:6.8,dt/2);
    }
  }
  function shove(o,power){
    const s = Math.sin(o.turretYaw), c = Math.cos(o.turretYaw);
    if(o.type){ const r = o.rock; r.pitchV = (r.pitchV||0)-power*.55*c; r.rollV = (r.rollV||0)+power*.75*s; r.surgeV = (r.surgeV||0)-power*1.5*c; }
    else { const r = o.push; r.zV = (r.zV||0)-power*2.9*c; r.xV = (r.xV||0)-power*2.2*s; r.pitchV = (r.pitchV||0)-power*.95*c; r.rollV = (r.rollV||0)+power*.85*s; r.dropV = (r.dropV||0)+power*1.7; }
  }
  const burst = (o,key,dt,{many,gap,rest},ready,shoot)=>{
    const g = (o.arms ??= {})[key] ??= {left:0,wait:.4+rng()*rest}; g.wait -= dt;
    if(g.wait>0) return;
    if(!ready){ g.left = 0; g.wait = Math.max(g.wait,-.02); return; }
    if(g.left<=0) g.left = many[0]+Math.floor(rng()*(many[1]-many[0]+1));
    shoot(); o.shotAt = time(); g.wait = --g.left>0 ? gap : rest*(.6+.8*rng());
  };

  // ---- the three on the ridge
  const taken = o=>squad.some(u=>u!==o && u.foe===o.wantFoe);
  function choose(u){
    const from = u.mesh.userData.rig.gunPitch.getWorldPosition(V()), t = time(); let best = null, most = -1e9;
    const list = [...enemies.filter(e=>e.alive),...infantry.filter(i=>i.alive && i.f && !i.dismount && i.f.stance!=='yield')];
    for(const e of list){
      const at = e.mesh.position, far = at.distanceTo(from); if(far>150) continue;
      const danger = e.type ? {supertank:9,ifv:6,cmdapc:3.4,scout:2,ammotruck:2.2,truck:1.6}[e.type]+(t-(e.shotAt??-99)<4?3:0) : e.f.tube ? 13 : e.f.gun==='machine' ? 3.2 : 1.1;
      q.copy(at).setY(at.y+(e.type?1.8:.7));
      const turn = Math.abs(wrap(Math.atan2(at.x-from.x,at.z-from.z)-u.mesh.rotation.y-u.turretYaw));
      const score = danger-far*.035-turn*1.3-(squad.some(o=>o!==u && o.foe===e)?3.4:0)+(u.foe===e?1.6:0)+rng()*.8;
      if(score>most && (sees(from,q,e) || e===u.mark)){ most = score; best = e; }
    }
    return best;
  }
  function walker(u,dt,t,{fight,main}){
    const rig = u.mesh.userData.rig; settleBody(u,dt); u.recoil = Math.max(0,u.recoil-dt*(u.recoil>.12?.62:.5));
    if(!fight){
      // Nothing left to shoot at: watches the road, then what is around.
      const w = REGISTRY.sector(squad.indexOf(u)+31,t*.7); approach(u,'turretYaw',w.yaw*.6,.4,.6,dt,true); approach(u,'gunPitch',-.12,.2,.5,dt); u.low = (u.low||0)*Math.exp(-dt); return;
    }
    const due = main ? main.at-t : 99;
    if(due<6 && main.foe.alive) u.foe = main.foe;
    else if((u.look=(u.look||0)-dt)<=0 || !u.foe?.alive){ u.foe = choose(u); u.look = 1.6+1.8*rng(); }
    // Up to fire, down behind the crest while it loads.
    u.cycle = (u.cycle??rng()*4)-dt; if(u.cycle<=0){ u.hide = !u.hide; u.cycle = u.hide?1.3+1.1*rng():4.4+3.4*rng(); }
    if(due<3.4){ u.hide = false; u.cycle = Math.max(u.cycle,3.8); }
    u.low = (u.low||0)+((u.hide?1:0)-(u.low||0))*Math.min(1,dt*2.6);
    if(!u.foe) return;
    const at = u.foe.mesh.position; local.copy(at).setY(at.y+(u.foe.type?1.7:.55)); if(u.foe.curSpeed) local.x += u.foe.curSpeed*local.distanceTo(u.mesh.position)/(due<6?980:560);
    // The heavy gun and the small ones share one mount.
    const heavy = due<3.4, miss = lay(u,rig.gunPitch,heavy?[0,0,4.1]:[.24,.16,2.95],local,'mech',heavy?980:560,dt);
    u.miss = miss; const ready = miss<.022 && u.low<.3 && !heavy;
    burst(u,'cannon',dt,{many:[3,6],gap:.19,rest:1.7},ready && (u.foe.type || rng()<.02),()=>{ shove(u,.10); discharge('cannon',rig.gunPitch,[.24,.16,2.95],0,.004); u.recoil = Math.max(u.recoil,.06); });
    burst(u,'heavy',dt,{many:[12,30],gap:.09,rest:.8},ready,()=>{ shove(u,.022); discharge('heavy',rig.gunPitch,[.36,-.06,1.7],0,.008); });
  }
  function mainShot(u){
    discharge('main',u.mesh.userData.rig.cannonRecoil,[0,0,4.1],0,0); u.recoil = .62; shove(u,1.25); u.hide = true; u.cycle = 2.6; dust(u.mesh.position,2.6); u.shotAt = time();
  }

  // ---- the column
  function threat(e){
    const from = e.mesh.userData.rig.gunPivot.getWorldPosition(V()), t = time(); let best = null, most = -1e9;
    for(const o of [...squad,...rim.filter(r=>r.alive && r.f)]){
      const at = o.mesh.position, far = at.distanceTo(from), fresh = t-(o.shotAt??o.f?.shotAt??-99);
      if(o.f && fresh>5) continue;                     // not seen until he fires
      q.copy(at).setY(at.y+(o.f?.4:2.4)); if(!sees(from,q)) continue;
      const score = (o.f?(o.f.gun==='machine'?4.2:2):6.5)+(fresh<2.5?2:0)-(o.low>.6?3:0)-far*.03+(e.foe===o?1.4:0)+rng();
      if(score>most){ most = score; best = o; }
    }
    return best;
  }
  function gunner(e,dt,t,{fight,main}){
    const rig = e.mesh.userData.rig, kind = e.type==='ifv'?'ifv':'supertank'; settleBody(e,dt);
    e.kick = Math.max(0,(e.kick||0)-dt*(e.type==='ifv'?5:1.5));
    if((e.stun=(e.stun||0)-dt)>0){ approach(e,'turretYaw',e.turretYaw,.1,.8,dt,true); return; }
    if(!fight){ const w = REGISTRY.sector(e.laneId,t); approach(e,'turretYaw',w.yaw,.45,.8,dt,true); approach(e,'gunPitch',w.pitch,.2,.6,dt); return; }
    const due = main ? main.at-t : 99;
    if((e.lookIn=(e.lookIn||0)-dt)<=0 || e.foe && e.foe.alive===false){ e.foe = threat(e); e.lookIn = 1.2+1.6*rng(); if(e.foe){ e.last = e.foe.mesh.position.clone(); e.last.y += e.foe.f?.4:2.2; } }
    // Fires on, then shifts its place a few metres before they have its range.
    e.move = (e.move??3+4*rng())-dt; if(e.move<=0){ e.wish = e.wish ? 0 : (e.dir=-(e.dir||1))*2.1; e.move = e.wish ? 1.7+rng() : 5+5*rng(); }
    if(due<3.2) e.wish = 0;
    // Nobody is driven over.
    if(e.wish){ const s = Math.sign(e.wish), at = e.mesh.position; if(infantry.some(m=>{ if(m.gone || m.mountedOn) return false; const q_ = m.limp?m.limp.p[0]:m.mesh.position, dx = (q_.x-at.x)*s; return dx>0 && dx<9 && Math.abs(q_.z-at.z)<2.7; })) e.wish = 0; }
    if(due<6) local.copy(main.point);
    else if(e.foe){ local.copy(e.foe.mesh.position); local.y += e.foe.f?.4:e.foe.low>.6?1.4:2.4; e.last?.copy(local); }
    else if(e.last) local.copy(e.last);                // keeps their heads down where he last saw them
    else { const w = REGISTRY.sector(e.laneId,t*1.6); local.copy(e.mesh.position).add(p.set(Math.sin(w.yaw)*40,9,60)); }
    const big = kind==='ifv' ? [0,.02,3.0] : [0,0,5.3], miss = lay(e,rig.gunPivot,big,local,kind,due<6?980:560,dt), ready = miss<.024 && (e.foe||e.last) && Math.abs(e.curSpeed)<1.2;
    e.miss = miss;
    if(kind==='ifv') burst(e,'cannon',dt,{many:[4,8],gap:.17,rest:1.5},ready && e.foe,()=>{ e.kick = 1; shove(e,.20); discharge('cannon',rig.slide,[0,.02,3.0],1,.006); });
    burst(e,'coax',dt,{many:[14,34],gap:.08,rest:.8},ready && due>1,()=>{ shove(e,.012); kind==='ifv' ? discharge('machine',rig.gunPivot,[-.18,.02,1.12],1,.011) : discharge('heavy',rig.gunPivot,[.3,.1,1.2],1,.010); });
  }
  function tankShot(e){ discharge('main',e.mesh.userData.rig.slide,[0,0,5.3],1,0); e.kick = 1; shove(e,1.5); dust(e.mesh.position,3.4); e.shotAt = time(); }
  // Dead: nobody holds the gun up any more.
  function wreck(e,dt){ settleBody(e,dt); e.kick = Math.max(0,(e.kick||0)-dt); if(e.gunPitch>-.13){ e.fallV = (e.fallV||0)+.35*dt; e.gunPitch = Math.max(-.13,e.gunPitch-e.fallV*dt); } }
  return {walker,gunner,mainShot,tankShot,wreck,shove,settleBody};
};
