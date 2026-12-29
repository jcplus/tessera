// Foot soldiers in a fight: each finds a place, gets down, shoots in bursts at
// somebody in particular, ducks when it comes close, changes magazines and moves.
REGISTRY.whiten = function(T,mesh,snowPack=true){
  // Snow smocks for those who lie in wait.
  const over = REGISTRY.whiten.kept ??= new Map();
  mesh.traverse(o=>{
    if (!o.isMesh) return;
    const uniform = /^(soldier_(parka|trousers)|winter_helmet|parka_collar)/.test(o.name);
    const pack = /^(pack_(pocket|bedroll)|rucksack)/.test(o.name);
    if (!uniform && !(pack && snowPack)) return;
    const snow = o.geometry.hasAttribute('color');
    const key = o.material.uuid + snow;
    if(!over.has(key)){
      const m = o.material.clone();
      m.onBeforeCompile = o.material.onBeforeCompile;
      m.customProgramCacheKey = o.material.customProgramCacheKey;
      m.color.lerp(new T.Color(0xe9edf2),.82);
      m.vertexColors = snow;
      over.set(key,m);
    }
    o.material = over.get(key);
  });
};
REGISTRY.launcher = function(T,M,man){
  const rig = man.userData.rig, turn = rows=>M.ProfileLoft(rows.map(([y,r])=>({center:[0,y,0],radii:[r,r]})),{segments:20});
  const {oliveArmor,mechDark} = REGISTRY.helpers.getMaterials(T,M), g = new T.Group();
  const tube = new T.Mesh(turn([[-.52,.072],[-.47,.058],[-.40,.046],[.40,.046],[.45,.055],[.50,.056],[.50,.044],[.1,.040]]),oliveArmor);
  const grip = new T.Mesh(turn([[-.10,.016],[-.09,.021],[.03,.019],[.05,.026]]),mechDark);
  const sight = new T.Mesh(turn([[-.05,.014],[-.045,.02],[.045,.02],[.05,.014]]),mechDark);
  tube.rotation.x = sight.rotation.x = Math.PI/2;
  grip.position.set(0,-.09,-.02); sight.position.set(-.075,.02,.02);
  g.name = 'rocket_tube'; g.add(tube,grip,sight);
  g.traverse(o=>{o.castShadow = o.isMesh;});
  // Slung across his back until it is wanted.
  rig.bones.chest.add(g); g.position.set(...REGISTRY.launcher.slung.at); g.rotation.set(...REGISTRY.launcher.slung.turn);
  rig.launcher = g;
};
REGISTRY.launcher.slung = {at:[.10,.02,-.30],turn:[-1.25,.30,0]};
// Below, `f` is what a man is about. What he is told: `goal`, `pace`, `low`,
// `rest` (how he waits), `face`, `carry` (how he holds the rifle), `mark` (what
// he shoots at). What his body makes of it: `stance`, `hold`, `v`, `look`.
REGISTRY.skirmish = function(T,{ground,guns,pick,say,seen,traces,blocks=()=>[],walls=()=>[],men=()=>[]}) {
  const rng = makeRng(60119), up = new T.Vector3(0,1,0);
  const v = new T.Vector3(), to = new T.Vector3(), q = new T.Quaternion(), face = new T.Quaternion();
  const smooth = x=>{x=Math.min(1,Math.max(0,x));return x*x*(3-2*x);}, wrap = a=>Math.atan2(Math.sin(a),Math.cos(a));
  const HIGH = {hands:.8,kneeling:.98,prone:.32,crawl:.3,pivot:.3,sit:.75,search:.8,yield:1.0,roll:.5}, BODY = {hands:.45,dismount:.8,pivot:.22,kneeling:.62,prone:.22,crawl:.22,sit:.4,search:.5,yield:.7,roll:.35};
  const RANK = {stand:0,go:0,roll:0,dismount:0,hands:1.5,kneeling:1,search:1,yield:1,sit:2,prone:2,crawl:2,pivot:2};
  const FREE = {L:{},R:{}};

  // side: 0 the ridge, 1 the column. gun: rifle or machine.
  function enlist(man,side,more={}){
    man.habit = REGISTRY.habits(man.idleId);
    man.mesh.scale.setScalar(man.habit.tall);
    man.f = {side,gun:'rifle',stance:'kneeling',tv:0,plant:{},lead:0,rounds:30,burst:0,wait:.4+2.2*rng(),load:0,duck:0,down:0,kick:0,fear:0,flinch:0,tired:.3,
      stay:4+7*rng(),turn:0,blend:1,was:null,foe:null,look:man.mesh.rotation.y,v:0,phase:rng(),low:0,lowNow:0,
      goal:null,pace:4,rest:null,face:null,carry:null,mark:null,script:null,
      hold:'aim',before:'aim',held:1,eye:[0,0],see:[0,0],seeIn:rng()*3,errand:null,errandIn:2+6*rng(),drift:rng()*9,...more};
    if(man.f.gun==='machine') man.f.rounds = 120;
    man.plants = FREE;
    const s = frameOf(man); s.turns.forEach((t,i)=>{ s.now[i].copy(t); s.old[i].copy(t); }); s.spots.forEach((p,i)=>{ s.at[i].copy(p); s.was[i].copy(p); }); s.y = man.mesh.position.y;
    man.f.snap = true; man.f.long = .5; man.f.blend = 0; man.f.lay = true;
    return man;
  }
  // One posture passes into the next with the speed the body already has: what
  // is left between the two dies away like a well damped spring, bone by bone.
  const log = (q,out)=>{ if(q.w<0) q.set(-q.x,-q.y,-q.z,-q.w); const n = Math.hypot(q.x,q.y,q.z), a = 2*Math.atan2(n,q.w); return out.set(q.x,q.y,q.z).multiplyScalar(n>1e-7?a/n:2); };
  const exp = (x,out)=>{ const a = x.length(), k = a>1e-7?Math.sin(a/2)/a:.5; return out.set(x.x*k,x.y*k,x.z*k,Math.cos(a/2)); };
  const q2 = new T.Quaternion(), x1 = new T.Vector3();
  function frameOf(man){
    if(man.frame) return man.frame;
    const rig = man.mesh.userData.rig, fingers = new Set(rig.digits.map(d=>d.name));
    const turns = [...Object.entries(rig.bones).filter(([n])=>!fingers.has(n)).map(([,b])=>b.quaternion),man.mesh.quaternion,rig.rifle.quaternion], spots = [rig.pelvisBone.position,rig.rifle.position];
    const V = ()=>new T.Vector3(), Q = ()=>new T.Quaternion();
    return man.frame = {turns,spots,now:turns.map(t=>t.clone()),old:turns.map(t=>t.clone()),at:spots.map(p=>p.clone()),was:spots.map(p=>p.clone()),y:man.mesh.position.y,
      dt:1/60,tx:turns.map(V),tv:turns.map(V),px:spots.map(V),pv:spots.map(V),live:false,rate:14};
  }
  function change(man,stance,long){
    const f = man.f;
    if(f.stance===stance) return;
    if(stance!=='pivot') f.piv = null;
    const gone = Math.abs(RANK[stance]-RANK[f.stance]);
    f.long = (long ?? (stance==='roll' ? .14 : gone===0 ? .30 : RANK[stance]===2||RANK[f.stance]===2 ? .46 : .42))/man.habit.quick*(f.hurt?1.7:f.fear>1?.68:1);
    f.blend = 0; f.stance = stance; f.snap = true;
  }
  function ease(man,dt){
    const f = man.f, s = frameOf(man), y = man.mesh.position.y;
    f.blend = Math.min(1,f.blend+dt/f.long);
    if(f.snap){
      f.snap = false; s.live = true; s.rate = 4.6/f.long;
      const step = Math.max(s.dt,1/120), clip = (v,m)=>{const l=v.length(); if(l>m) v.multiplyScalar(m/l);};
      s.turns.forEach((t,i)=>{
        log(q.copy(s.now[i]).multiply(q2.copy(t).invert()),s.tx[i]);
        log(q.copy(s.now[i]).multiply(q2.copy(s.old[i]).invert()),s.tv[i]).divideScalar(step); clip(s.tv[i],7);
      });
      s.spots.forEach((p,i)=>{
        s.px[i].subVectors(s.at[i],p); s.px[i].y += (s.y-y)/man.mesh.scale.x;
        s.pv[i].subVectors(s.at[i],s.was[i]).divideScalar(step); clip(s.pv[i],1.8);
      });
    }
    if(s.live){
      const w = s.rate, e = Math.exp(-w*dt); let most = 0;
      const pass = (x,v)=>{ x1.copy(v).addScaledVector(x,w); v.addScaledVector(x1,-w*dt).multiplyScalar(e); x.addScaledVector(x1,dt).multiplyScalar(e); most = Math.max(most,x.lengthSq()); };
      s.turns.forEach((t,i)=>{ pass(s.tx[i],s.tv[i]); t.premultiply(exp(s.tx[i],q)); });
      s.spots.forEach((p,i)=>{ pass(s.px[i],s.pv[i]); p.add(s.px[i]); });
      if(most<1e-6) s.live = false;
    }
  }
  function keep(man,dt){
    if(dt<=0) return;
    const s = man.frame;
    s.turns.forEach((t,i)=>{ s.old[i].copy(s.now[i]); s.now[i].copy(t); });
    s.spots.forEach((p,i)=>{ s.was[i].copy(s.at[i]); s.at[i].copy(p); });
    s.y = man.mesh.position.y; s.dt = dt;
  }
  // The feet belong to the ground. One stays until the body has moved or turned
  // too far for it, then it is lifted and set down where it is wanted.
  function plant(man,feet,dt){
    const f = man.f, k = man.habit.tall, c = Math.cos(f.look), s = Math.sin(f.look), out = {}, going = f.stance==='go', near = {};
    let lag = 0, worst = null;
    for(const tag of ['L','R']){
      const d = feet[tag], wx = man.x+(c*d.x+s*d.z)*k, wz = man.z+(c*d.z-s*d.x)*k, wyaw = f.look+d.yaw;
      const p = f.plant[tag] ??= {x:wx,z:wz,yaw:wyaw,pitch:d.pitch,h:d.y,u:1,ex:0,ez:0,on:false};
      p.wx = wx; p.wz = wz; p.wyaw = wyaw; p.off = Math.hypot(wx-p.x,wz-p.z); p.turn = wrap(wyaw-p.yaw);
      if(going){
        p.u = 1;
        if(d.lift<.022){
          if(!p.on){ p.on = true; const lost = p.off>.45; p.ax = lost?wx:p.x; p.az = lost?wz:p.z; }
          const gx = p.ax-wx, gz = p.az-wz, g = Math.hypot(gx,gz), hold = g>.20?.20/g:1;
          p.ex = gx*hold; p.ez = gz*hold;
        } else {
          if(p.on || p.fresh){ const g = p.off>.6?.6/p.off:1; p.ex = (p.x-wx)*g; p.ez = (p.z-wz)*g; }
          p.on = false; const e = Math.exp(-9*dt); p.ex *= e; p.ez *= e;
        }
        p.fresh = false;
        p.x = wx+p.ex; p.z = wz+p.ez; p.yaw = wyaw; p.pitch = d.pitch; p.h = d.y;
      } else {
        p.on = false; p.fresh = true;
        if(p.u<1){
          const u = p.u = Math.min(1,p.u+dt/p.long), e = smooth(u);
          p.x = p.x0+(wx-p.x0)*e; p.z = p.z0+(wz-p.z0)*e; p.yaw = p.yaw0+wrap(wyaw-p.yaw0)*e; p.pitch = p.pitch0+(d.pitch-p.pitch0)*e;
          p.h = p.h0+(d.y-p.h0)*e+p.high*Math.sin(Math.PI*Math.min(1,u*1.08))**1.3;
        } else {
          const bad = p.off+.32*Math.abs(p.turn)+.25*Math.abs(d.pitch-p.pitch)+.8*Math.abs(d.y-p.h);
          p.idle = bad>.05 ? (p.idle||0)+dt : 0;
          if(bad>(p.idle>.7?.05:.15) && (!worst || bad>worst.bad)) worst = {p,bad,d};
        }
      }
      lag = Math.max(lag,Math.abs(p.turn)); near[tag] = p;
    }
    if(worst && Math.min(near.L.u,near.R.u)>.72){
      const {p,bad} = worst;
      Object.assign(p,{u:0,x0:p.x,z0:p.z,yaw0:p.yaw,pitch0:p.pitch,h0:p.h,long:(.24+.12*Math.min(1,p.off/.5))/man.habit.quick*(f.hurt?1.5:1),high:(f.stance==='stand'?.17:.09)*Math.min(1,.35+bad*2)});
    }
    f.lag = lag;
    for(const tag of ['L','R']){
      const p = near[tag], x = (p.x-man.x)/k, z = (p.z-man.z)/k;
      out[tag] = {...feet[tag],x:c*x-s*z,z:s*x+c*z,y:p.h,yaw:wrap(p.yaw-f.look),pitch:p.pitch};
    }
    return out;
  }
  // Round, at the rate a loaded man can: quickly on his feet, slowly on a knee.
  // Where the feet lag behind, the rest of him waits for them.
  function face_(man,yaw,dt){
    const f = man.f, off = wrap(yaw-f.look), top = (f.stance==='stand'?2.7:f.stance==='kneeling'||f.stance==='hands'?1.3:RANK[f.stance]===2?.8:1.6)*man.habit.quick*(f.hurt?.5:1)*(f.lag>.85?.15:f.lag>.6?.5:1);
    const wish = Math.max(-top,Math.min(top,off*4.5)), most = 11*dt;
    f.tv += Math.max(-most,Math.min(most,wish-f.tv));
    f.look = wrap(f.look+f.tv*dt);
    return off;
  }
  // About on the belly, a piece at a time: an elbow is set down that way and the
  // toes the other, the body is hauled round over them, and the rest follows.
  const LIES = {aL:[-.23,.50],aR:[.20,.58],fL:[-.19,-.80],fR:[.19,-.80]}, HUB = .22;
  function pivot(man,yaw,dt){
    const f = man.f, k = man.habit.tall, spot = (n,x,z,look)=>{ const [a,b] = LIES[n], c = Math.cos(look), s = Math.sin(look); return [x+(c*a+s*b)*k,z+(c*b-s*a)*k]; };
    if(!f.piv){ f.piv = {u:1,pins:{},bend:0}; for(const n in LIES){ const [x,z] = spot(n,man.x,man.z,f.look); f.piv.pins[n] = {x,z,up:0}; } }
    const p = f.piv;
    if(p.u>=1){
      const off = wrap(yaw-f.look);
      if(Math.abs(off)<.07){ f.piv = null; return; }
      p.turn = Math.max(-.46,Math.min(.46,off)); p.from = f.look; p.u = 0; p.long = (.50+.72*Math.abs(p.turn))/man.habit.quick*(f.hurt?1.7:f.fear>1?.8:1);
      p.hx = man.x+Math.sin(f.look)*HUB*k; p.hz = man.z+Math.cos(f.look)*HUB*k;
      const to = p.from+p.turn, x = p.hx-Math.sin(to)*HUB*k, z = p.hz-Math.cos(to)*HUB*k, right = p.turn>0;
      const when = right ? {aR:0,fL:.10,aL:.46,fR:.56} : {aL:0,fR:.10,aR:.46,fL:.56};
      for(const n in LIES){ const a = p.pins[n]; a.x0 = a.x; a.z0 = a.z; [a.x1,a.z1] = spot(n,x,z,to); a.at = when[n]; }
    }
    p.u = Math.min(1,p.u+dt/p.long);
    const u = p.u, e = .5*smooth((u-.18)/.42)+.5*smooth((u-.60)/.40), high = Math.min(1,.45+Math.abs(p.turn)*1.4);
    f.look = wrap(p.from+p.turn*e); man.x = p.hx-Math.sin(f.look)*HUB*k; man.z = p.hz-Math.cos(f.look)*HUB*k;
    p.bend = p.turn*(.62*smooth(u/.30)+.38*smooth((u-.44)/.32)-e);
    for(const n in LIES){ const a = p.pins[n], w = Math.min(1,Math.max(0,(u-a.at)/.33)), s = smooth(w); a.x = a.x0+(a.x1-a.x0)*s; a.z = a.z0+(a.z1-a.z0)*s; a.up = .085*high*Math.sin(Math.PI*w); }
  }
  // The same, as the body itself sees it.
  function pinned(man){
    const f = man.f, k = man.habit.tall, c = Math.cos(f.look), s = Math.sin(f.look), out = {bend:f.piv?.bend||0};
    for(const n in LIES){ const a = f.piv?.pins[n], x = a?(a.x-man.x)/k:0, z = a?(a.z-man.z)/k:0; out[n] = a ? {x:c*x-s*z,z:s*x+c*z,up:a.up} : {x:LIES[n][0],z:LIES[n][1],up:0}; }
    return out;
  }
  // Down or up by way of the knee and the hand, never straight through.
  const WAY = [['stand','go','roll','dismount'],['kneeling','search','yield'],['hands'],['prone','crawl','pivot','sit']], levelOf = k=>WAY.findIndex(l=>l.includes(k));
  function towards(man,want){
    const f = man.f, a = levelOf(f.stance), b = levelOf(want);
    if(f.stance===want) return true;
    if(f.blend<.82) return false;
    change(man,Math.abs(a-b)>1 ? WAY[a+Math.sign(b-a)][0] : want);
    return f.stance===want;
  }
  function carry(f,how){ if(f.hold!==how && f.held>=1){ f.before = f.hold; f.hold = how; f.held = 0; } }
  // Out of whatever is solid: each wall is an outline seen from above, its corners
  // in order. A man on his belly is as long as he is.
  const shove = [0,0];
  function out(x,z,wide){
    shove[0] = shove[1] = 0;
    for(const {at,x:cx,z:cz,r} of walls()){
      if(Math.abs(x-cx)>r+wide || Math.abs(z-cz)>r+wide) continue;
      let most = -1e9, nx = 0, nz = 0;
      for(let i=0,j=at.length-1;i<at.length;j=i++){
        const ex = at[i][0]-at[j][0], ez = at[i][1]-at[j][1], l = Math.hypot(ex,ez); if(l<1e-6) continue;
        const d = ((x-at[j][0])*ez-(z-at[j][1])*ex)/l; if(d>most){ most = d; nx = ez/l; nz = -ex/l; }
      }
      if(most<wide){ const d = wide-most; shove[0] += nx*d; shove[1] += nz*d; }
    }
    return shove[0] || shove[1] ? shove : null;
  }
  function clearOf(man,yaw,flat,dt){
    const k = flat ? [.55,-.25,-.95] : [0], most = man.f.kept ? (2.2+1.2*man.f.v)*dt : 9, x0 = man.x, z0 = man.z;
    for(const d of k){
      const p = out(man.x+Math.sin(yaw)*d,man.z+Math.cos(yaw)*d,flat?.26:.34); if(!p) continue;
      const l = Math.hypot(p[0],p[1]), s = Math.min(1,most/l); man.x += p[0]*s; man.z += p[1]*s;
    }
    man.f.kept = true;
    const p = man.f.piv, dx = man.x-x0, dz = man.z-z0; if(p && (dx || dz)){ p.hx += dx; p.hz += dz; for(const a of Object.values(p.pins)){ a.x += dx; a.z += dz; for(const k of ['0','1']) if(a['x'+k]!=null){ a['x'+k] += dx; a['z'+k] += dz; } } }
  }
  // The nearest place to the one wanted where a man can be at all.
  function room(x,z){
    for(let i=0;i<4;i++){ const p = out(x,z,.75); if(!p) break; x += p[0]*1.02; z += p[1]*1.02; }
    return [x,z];
  }
  function place(man,yaw,flat){
    const m = man.mesh;
    clearOf(man,yaw,flat,man.f.dt||1/60);
    m.position.set(man.x,ground(man.x,man.z)-(flat?.105:REGISTRY.sink),man.z);
    m.quaternion.setFromAxisAngle(up,yaw);
    if(flat){
      // Along the snow, over the length of the body.
      const s = Math.sin(yaw)*.7, c = Math.cos(yaw)*.7, h = (x,z)=>ground(man.x+x,man.z+z);
      const a = h(s,c), b = h(-s,-c), l = h(c,-s), r = h(-c,s);
      face.setFromUnitVectors(up,v.set((b-a)*s-(l-r)*c,.98,(b-a)*c+(l-r)*s).normalize());
      m.quaternion.premultiply(face);
      m.position.y += Math.max(0,Math.min(.05,(a+b)/2-.105-m.position.y));
    }
  }
  function fire(man,t){
    const f = man.f, rifle = man.mesh.userData.rig.rifle;
    rifle.updateWorldMatrix(true,false);
    const from = new T.Vector3(0,.016,.42).applyMatrix4(rifle.matrixWorld);
    const spread = (f.gun==='machine'?.0085:.0065)*(1+f.kick*.5)*(f.sure?.1:1);
    // Where the barrel points, and nowhere else.
    const way = new T.Vector3(0,0,1).transformDirection(rifle.matrixWorld);
    way.x += (rng()+rng()-1)*spread; way.y += (rng()+rng()-1)*spread*.8; way.z += (rng()+rng()-1)*spread;
    way.normalize();
    guns.shoot(f.gun,from,way,f.side,f.sure && f.mark?{lit:false}:undefined);
    say(f.gun,from);
    f.kick = 1; f.rounds--; f.burst--; f.shotAt = t;
    f.wait = f.gun==='machine' ? .082 : .092;
    if(seen.distanceToSquared(from)<260){
      const m = rifle.matrixWorld.elements;
      guns.eject(v.set(.03,.02,-.04).applyMatrix4(rifle.matrixWorld),new T.Vector3(m[0],m[1],m[2]).normalize(),up);
    }
    if(f.burst<=0) f.wait = f.gun==='machine' ? .25+.6*rng() : .18+.75*rng()**1.5;
    if(f.rounds<=0){ f.load = .001; f.wait = .3; }
  }
  function rocket(man,t){
    const f = man.f, tube = man.mesh.userData.rig.launcher;
    tube.updateWorldMatrix(true,false);
    const from = new T.Vector3(0,0,.55).applyMatrix4(tube.matrixWorld), back = new T.Vector3(0,0,-.6).applyMatrix4(tube.matrixWorld);
    const way = new T.Vector3(0,0,1).transformDirection(tube.matrixWorld);
    guns.shoot('rocket',from,way.normalize(),f.side,{lit:true});
    guns.flash(back,way.clone().negate(),2.6);
    for(let i=0;i<16;i++){ const s=4+13*rng(); guns.kick(v.copy(back).addScaledVector(way,-s*.18).setY(ground(back.x-way.x*s*.18,back.z-way.z*s*.18)),.9); }
    say('launch',from);
    f.launch = 0; f.kick = 2.6; f.after = 1.1; f.flinch = .7; f.shotAt = t;
  }
  // An empty tube, or one its man can no longer hold, falls where he stands.
  const loose = [];
  function shed(man,push=0){
    const {rig} = man.mesh.userData, o = rig.launcher; if(!o) return;
    man.f.tube = null; man.f.launch = 0; rig.launcher = null;
    man.mesh.parent.attach(o);
    const s = man.f.look-Math.PI/2; loose.push({o,vx:Math.sin(s)*(1.1+push),vy:.6+push,vz:Math.cos(s)*(1.1+push),spin:1.5+2*rng(),yaw:man.f.look+.5+rng()});
  }
  function settle(dt){
    for(let i=loose.length-1;i>=0;i--){
      const l = loose[i], p = l.o.position; l.vy -= 9.8*dt; p.x += l.vx*dt; p.y += l.vy*dt; p.z += l.vz*dt;
      const low = ground(p.x,p.z)-.02;
      if(p.y>low){ l.o.rotateX(l.spin*dt); continue; }
      if(!l.down){ l.down = 1e-3; l.from = l.o.quaternion.clone(); const s = Math.sin(l.yaw)*.45, c = Math.cos(l.yaw)*.45;
        l.to = new T.Quaternion().setFromUnitVectors(new T.Vector3(0,0,1),new T.Vector3(2*s,ground(p.x+s,p.z+c)-ground(p.x-s,p.z-c),2*c).normalize()); guns.kick(p.clone().setY(low),.5); }
      l.vx *= Math.exp(-9*dt); l.vz *= Math.exp(-9*dt); l.vy = 0; p.y = low; l.down = Math.min(1,l.down+dt/.16);
      l.o.quaternion.slerpQuaternions(l.from,l.to,l.down); if(l.down>=1) loose.splice(i,1);
    }
  }
  // Round hulls, rocks and each other.
  function steer(man,dx,dz,dt){
    const f = man.f, s = f.path ??= {x:man.x,z:man.z,t:0,aside:0,way:1};
    // No nearer after a second and a half: some steps to one side, then to the other.
    if((s.t+=dt)>1.5){ if(Math.hypot(man.x-s.x,man.z-s.z)<.35*f.pace && !f.crawling){ s.aside = 1.6; s.way = -s.way; } s.x = man.x; s.z = man.z; s.t = 0; }
    if((s.aside-=dt)>0) [dx,dz] = [.35*dx-dz*s.way,.35*dz+dx*s.way];
    let x = dx, z = dz;
    for(const b of blocks()){
      const px = b.x-man.x, pz = b.z-man.z, d = Math.hypot(px,pz), near = b.r+.55;
      if(d>near+2.4 || px*dx+pz*dz<-.3*d) continue;
      const w = Math.min(1.8,(near+2.4-d)/2.4), side = (px*dz-pz*dx)>0 ? 1 : -1;
      x += (-pz/d)*side*w*1.3-(d<near?px/d*1.6:0); z += (px/d)*side*w*1.3-(d<near?pz/d*1.6:0);
    }
    for(const o of men()) if(o!==man && !o.mountedOn){
      const px = man.x-(o.alive?o.x:o.mesh.position.x), pz = man.z-(o.alive?o.z:o.mesh.position.z), d = Math.hypot(px,pz);
      if(d<1.25 && d>.01){ x += px/d*(1.25-d)*1.7; z += pz/d*(1.25-d)*1.7; }
    }
    const l = Math.hypot(x,z)||1;
    return [x/l,z/l];
  }
  // Out of the way sideways, over the shoulder.
  function dodge(man,side){
    const f = man.f;
    if(f.stance==='prone' || f.stance==='roll' || f.blend<1 || f.launch || f.hurt || f.script) return;
    f.roll = {u:0,side,clip:side>0?'roll_left':'roll_right'}; change(man,'roll'); say('fall',man.mesh.position); f.goal = null;
  }
  // Struck to death on his feet: what his legs still do before they give.
  function dying(man,dt,t){
    const f = man.f, d = f.dying, u = Math.min(1,(d.age+=dt)/d.long);
    f.flinch = Math.max(f.flinch*Math.exp(-3*dt),.8-u*.5); f.v *= Math.exp(-3*dt); f.kick = 0;
    const s = d.speed*(1-u*.7)*dt; man.x += d.x*s; man.z += d.z*s;
    if(d.kind==='knees'){ if(u>.10) towards(man,'kneeling'); f.lowNow = .35+.5*u; } else { if(f.stance!=='kneeling') towards(man,'stand'); f.lowNow = .15+.75*u*u; }
    f.slump = u*u*(d.kind==='knees'?1:.55); f.look = wrap(f.look+d.spin*dt*(1-u));
    f.errand = {kind:'wound',age:0,long:9,w:smooth(d.age/.3),at:d.at}; carry(f,'hand'); f.held = Math.min(1,f.held+dt/.3);
    place(man,f.look,false); pose(man,dt,t,[0,-.3,1]);
    return d.age>=d.long;
  }
  // `free` is false while the fight has not begun: they lie and watch.
  function update(man,dt,t,free=true){
    const f = man.f, h = man.habit;
    f.fear = Math.max(0,f.fear-dt*.75);
    f.kick *= Math.exp(-17*dt); f.flinch *= Math.exp(-3.4*dt);
    f.tired += ((f.v>2.2?1:.25)-f.tired)*Math.min(1,dt*(f.v>2.2?.25:.06));
    f.dt = dt;
    if(f.after>0 && (f.after-=dt)<=0) shed(man);
    // Rifle let down on its sling, the tube off his back and on to his shoulder; only then does he aim it.
    if(f.launch && t>f.launch-7){ f.rest = 'kneeling'; if(t>f.launch-5) f.goal = null; }
    if(f.launch && !f.tube && t>f.launch-4.6 && f.stance==='kneeling' && f.blend>=1 && !f.load && f.held>=1) f.tube = {u:0,since:t};
    if(f.tube){
      f.goal = null; f.errand = null; f.down = 0; f.duckTo = 0; if(f.hold==='sling' && f.held>=1) f.tube.u += dt*h.quick;
      if(f.launch && t>f.launch+7 || !f.launch && !(f.after>0)){ f.tube = null; f.launch = 0; }
    }
    if(f.held<1) f.held = Math.min(1,f.held+dt/.34*h.quick);
    f.lowNow += ((f.low||0)-f.lowNow)*Math.min(1,dt*5);
    if(f.script && f.script.next(dt).done) f.script = null;

    if(f.roll){
      const r = f.roll, was = r.u; r.u = Math.min(1,r.u+dt/.78);
      const go = 1.75*(smooth(r.u)-smooth(was));
      man.x += Math.cos(f.look)*r.side*go; man.z -= Math.sin(f.look)*r.side*go;
      place(man,f.look,false); carry(f,'port');
      pose(man,dt,t,[0,0,1]);
      if(r.u>.35 && r.u<.65) traces.furrow(man,f.look+Math.PI/2);
      if(r.u>=1){ f.roll = null; change(man,'kneeling'); }
      return;
    }
    if(f.goal && f.goal!==f.checked) f.checked = f.goal = room(f.goal[0],f.goal[1]);
    const g = f.goal, dx = g?g[0]-man.x:0, dz = g?g[1]-man.z:0, far = Math.hypot(dx,dz);
    if(g && far>(f.v>0?.22:.45)){
      const how = f.crawling ? 'crawl' : 'go';
      const [sx,sz] = steer(man,dx/far,dz/far,dt), heading = Math.atan2(sx,sz), off = wrap(heading-f.look);
      // Backwards only where he was told to draw back, and only while it lies behind him.
      const backs = f.back && how==='crawl' && RANK[f.stance]===2 && Math.abs(off)>2.4;
      // No nearer for some seconds: here will have to do.
      if(f.toward!==g || far<f.least-.12){ f.toward = g; f.least = far; f.vain = 0; } else if(!f.piv && (f.vain+=dt)>4){ f.goal = null; f.crawling = f.side_ = f.back = false; f.v = 0; return; }
      if(f.side_){
        // A step or two sideways with the rifle up.
        towards(man,'stand'); f.lowNow += ((f.low||.5)-f.lowNow)*Math.min(1,dt*4);
        if(f.stance==='stand' && f.blend>.5){ f.v += Math.max(-4*dt,Math.min(3*dt,Math.min(1.15,far*2.6)-f.v)); const step = Math.min(far,f.v*dt); man.x += dx/far*step; man.z += dz/far*step; }
        if(far<.10){ f.goal = null; f.side_ = false; }
      } else if(f.v<.7 && Math.abs(off)>(f.turning?.45:1.05) && how==='go'){
        // Turns first, foot by foot, then goes.
        f.turning = true; towards(man,'stand'); if(RANK[f.stance]<2) face_(man,heading,dt); f.v *= Math.exp(-5*dt); f.lowNow = Math.max(f.lowNow,.35);
      } else if(how==='crawl' && RANK[f.stance]===2 && f.stance!=='sit' && !backs && (f.piv || Math.abs(off)>.6)){
        f.v *= Math.exp(-6*dt); if(towards(man,'pivot') && f.blend>.4) pivot(man,heading,dt);
      } else if(backs && towards(man,'crawl')){
        // Straight back on elbows and knees, his face to the enemy.
        f.v += (.46*h.quick*(f.hurt?.5:1)-f.v)*Math.min(1,dt*3);
        const turn = Math.max(-.3,Math.min(.3,wrap(heading+Math.PI-f.look)*2)); f.tv += (turn-f.tv)*Math.min(1,dt*6); f.look = wrap(f.look+f.tv*dt);
        const step = Math.min(far,f.v*dt); man.x += sx*step; man.z += sz*step; f.phase -= step/.92;
      } else if(towards(man,how) && f.blend>.45){
        f.turning = false;
        const top = how==='crawl' ? (f.hurt?.28:.75)*h.quick : f.pace*(.93+.14*h.calm);
        const wish = Math.min(top*Math.max(.35,Math.cos(Math.min(1.4,Math.abs(off)))),Math.sqrt(2*3.0*far)+.15);
        f.v += Math.max(-5*dt,Math.min((how==='crawl'?1.4:3.6)*dt,wish-f.v));
        const most = how==='crawl'?.05+.6*f.v:Math.max(1.6,4.2-.35*f.v), turn = Math.max(-most,Math.min(most,off*4));
        f.tv += Math.max(-16*dt,Math.min(16*dt,turn-f.tv)); f.look = wrap(f.look+f.tv*dt);
        const step = Math.min(far,f.v*Math.max(.2,Math.cos(off))*dt);
        man.x += Math.sin(f.look)*step; man.z += Math.cos(f.look)*step;
        f.gait = REGISTRY.strideAt(Math.max(.35,f.v));
        f.phase += how==='crawl' ? step/.92 : step/f.gait.metres;
        f.bank = (f.bank||0)+(Math.max(-1,Math.min(1,off))*f.v*.05-(f.bank||0))*Math.min(1,dt*5);
      } else f.v *= Math.exp(-6*dt);
      const flat = RANK[f.stance]===2;
      place(man,f.look,flat);
      if(!flat && f.bank && f.stance==='go') man.mesh.rotateZ(-f.bank);
      if(flat) traces.furrow(man,f.look);
      const slow = f.pace<2;
      carry(f,f.stance==='crawl' || f.stance==='pivot' ? 'drag' : f.side_ ? 'aim' : f.carry || (slow ? 'ready' : 'port'));
      watch(man,dt,slow?1:.45);
      pose(man,dt,t,aimFor(man,f.stance));
      return;
    }
    f.v *= Math.exp(-9*dt); f.bank = 0;
    if(g){ f.goal = null; f.crawling = f.back = false; }
    // Whom he shoots at, and where that one seems to be.
    if(f.script) f.foe = null;
    else if(free && (!f.foe || !f.foe.alive || (f.turn-=dt)<=0)){
      const last = f.foe, next = pick(man); f.foe = next; f.turn = f.order?.alive ? .8 : 1.3+1.6*rng();
      // The first burst goes wide; he sees where it strikes and corrects.
      f.wide = next===last ? Math.max(.22,(f.wide??1)*.62) : next?.ghost ? 1.3 : 1.0;
      const m = f.order?.alive ? .06 : f.wide; f.miss = [(rng()+rng()-1)*m,(rng()+rng()-.85)*m*.7,(rng()+rng()-1)*m];
    }
    const foe = f.foe, fight = foe || f.mark;
    if(f.mark) to.copy(f.mark);
    else if(foe) to.copy(foe.mesh.position).add(v.set(f.miss[0],(foe.f?(foe.limp?.2:BODY[foe.f.stance]??.8):foe.type?1.8:2.3)+f.miss[1],f.miss[2]));
    else to.set(man.x+Math.sin(f.idle??f.look)*60,ground(man.x,man.z)-(f.drop??0),man.z+Math.cos(f.idle??f.look)*60);
    const yaw = f.face!=null ? f.face : Math.atan2(to.x-man.x,to.z-man.z), before = wrap(yaw-f.look);
    let rest = f.rest || f.keep || (man.idleId%3===0 ? 'prone' : 'kneeling');
    // Too far round for a knee: up, round, and down again. On the belly he works
    // himself about with elbows and knees.
    if((rest==='kneeling' || rest==='search') && Math.abs(before)>(f.turning?.25:.9)){ rest = 'stand'; f.turning = true; f.lowNow = Math.max(f.lowNow,.7); } 
    else if(rest==='prone' && RANK[f.stance]===2 && f.stance!=='sit' && (f.piv || Math.abs(before)>.34)){ rest = 'pivot'; f.turning = true; }
    else if(rest==='prone' && RANK[f.stance]<1.5 && Math.abs(before)>.5 && f.fear<1){ rest = 'kneeling'; f.turning = true; }
    else f.turning = false;
    towards(man,rest);
    const flat = RANK[f.stance]===2 && f.stance!=='sit', off = RANK[f.stance]===2 ? before : face_(man,yaw,dt);
    if(RANK[f.stance]===2) f.tv = 0;
    if(f.stance==='pivot'){ if(f.blend>.4) pivot(man,yaw,dt); f.v = 0; traces.furrow(man,f.look); } else f.piv = null;
    place(man,f.look,flat);
    if(f.tube) carry(f,'sling'); else if(f.stance==='prone' || f.stance==='kneeling' || f.stance==='stand')
      carry(f,fight || !free ? 'aim' : f.carry || (f.stance==='prone' ? 'aim' : 'ready'));
    else if(f.stance==='crawl' || f.stance==='pivot') carry(f,'drag'); else if(f.stance==='sit') carry(f,'lap'); else if(f.stance==='search') carry(f,'hand');
    watch(man,dt,fight?0:1);

    if(f.load>0){ f.load += dt/2.3*h.quick; if(f.load>=1){ f.load = 0; f.rounds = f.gun==='machine'?120:30; say('bolt',man.mesh.position); } }
    // Under fire a man gets his head down, and then has to bring it up again.
    if(f.fear>1.15 && f.down<=0){
      f.down = .5+.9*rng(); f.fear = .4; f.flinch = 1;
      const luck = rng();
      if(luck<.16) dodge(man,rng()<.5?-1:1);
      else if(luck<.40 && !f.keep && !f.script && !man.mind){ f.rest = 'prone'; f.up = 3+4*rng(); }
    }
    if(f.up>0 && (f.up-=dt)<=0 && !f.script) f.rest = null;
    f.down -= dt;
    f.duck += ((f.down>0 || f.quiet && f.duckTo && f.stance!=='prone'?1:0)*(f.quiet?.75:1)-f.duck)*Math.min(1,dt*(f.down>0?14:6));
    f.wait -= dt;
    pose(man,dt,t,aimFor(man,f.stance));
    if(!free || !fight || f.quiet || f.blend<1 || f.held<1 || f.duck>.12 || Math.abs(off)>.75) return;
    if(f.tube){ if(f.launch && t>=f.launch && f.tube.u>2.4 && f.miss_<.03) rocket(man,t); return; }
    if(f.launch && t>f.launch-5 || f.hold!=='aim' || f.miss_>(f.sure?.012:.035)) return;
    if(f.after>0 || f.load>0 || (f.mark && !(f.shots>0)) || f.errand?.w>.05) return;
    // Several in one frame where the rate asks for it.
    while(f.wait<=0 && f.load<=0){
      if(f.burst<=0) f.burst = f.mark ? 1 : f.gun==='machine' ? 9+Math.floor(18*rng()) : 2+Math.floor(5*rng());
      fire(man,t);
      if(f.mark && --f.shots<=0) break;
      if(dt<=0) break;
    }
  }
  // The way to the mark, seen from the muzzle; what the last frame was off by is
  // taken out of the next.
  function aimFor(man,stance){
    const f = man.f, {launcher} = man.mesh.userData.rig, up = f.tube?.u>1.7, rifle = up ? launcher : man.mesh.userData.rig.rifle;
    rifle.updateWorldMatrix(true,false);
    v.copy(to).sub(x1.setFromMatrixPosition(rifle.matrixWorld)); const far = v.length(); v.divideScalar(far);
    v.y += .5*9.8*far/(up?46*46*1.5:f.gun==='machine'?470**2:430**2);
    const bore = q2.setFromRotationMatrix(rifle.matrixWorld); x1.set(0,0,1).applyQuaternion(bore);
    f.miss_ = (up || f.hold==='aim') && f.held>=1 ? x1.angleTo(v) : 1;
    face.copy(man.mesh.quaternion).invert(); v.applyQuaternion(face); x1.applyQuaternion(face);
    const w = f.fix ??= new T.Vector3(); if(f.miss_<.25) w.add(v).sub(x1).multiplyScalar(.9).clampLength(0,.2); else w.multiplyScalar(.8);
    v.addScaledVector(w,.6).normalize();
    const flat = RANK[stance]===2, side = flat?.42:.68;
    return [Math.max(-side,Math.min(side,v.x)),Math.max(flat?-.5:-1.2,Math.min(.5,v.y)),flat||v.z<.35?Math.max(.35,v.z):v.z];
  }
  // Where the eyes go, and what the free hand finds to do.
  function watch(man,dt,ease){
    const f = man.f;
    if((f.seeIn-=dt)<=0){ f.seeIn = .7+2.8*rng(); f.see = [(rng()+rng()-1)*1.15*ease,(rng()-.6)*.35*ease]; if(rng()<.12) f.see[0] = Math.sign(f.see[0])*1.35*ease; }
    const quick = Math.min(1,dt*6);
    f.eye[0] += (f.see[0]*(ease>0?1:0)-f.eye[0])*quick; f.eye[1] += (f.see[1]-f.eye[1])*quick;
    // Not while that hand bears him.
    if(f.stance==='pivot'){ if(f.errand && (f.errand.w -= dt*5)<=0) f.errand = null; return; }
    if(f.errand){
      const e = f.errand; e.age += dt;
      e.w = Math.min(1,e.age/.42)*Math.min(1,Math.max(0,(e.long-e.age)/.4));
      if(e.age>=e.long) f.errand = null;
    } else if(!f.script && (f.errandIn-=dt)<=0){
      f.errandIn = 5+9*rng();
      if(f.load>0 || f.duck>.3 || f.launch) return;
      const list = f.v>.5 ? ['point','wave'] : f.stance==='prone' ? ['helmet','goggles'] : ['helmet','goggles','strap','ear','point','wave'];
      if(!f.hurt) f.errand = {kind:list[Math.floor(rng()*list.length)],age:0,long:1.1+1.1*rng(),w:0};
    }
  }
  const spare = [];
  function pose(man,dt,t,aim){
    const f = man.f, c = Math.cos(f.look), s = Math.sin(f.look), h0 = man.mesh.position.y, k = man.habit.tall, flat = RANK[f.stance]===2;
    const fit = REGISTRY.poseFighter(man.mesh,{stance:f.stance,habit:man.habit,id:man.idleId,time:t+f.drift,aim,hold:f.hold,was:f.before,held:f.held,heavy:f.gun==='machine',
      kick:f.kick,duck:f.duck,reload:f.load,flinch:f.flinch,tired:f.tired,low:f.lowNow,look:f.eye,errand:f.errand,tube:f.tube?f.tube.u:null,nudge:f.nudge||0,limp:f.hurt?1:0,slump:f.slump||0,
      gait:f.gait||REGISTRY.strideAt(1),phase:f.phase,speed:f.v,
      pins:f.stance==='pivot'?pinned(man):null,step:f.step,
      floor:flat||f.stance==='dismount'?()=>0:(x,z)=>Math.max(-.28,Math.min(.28,(ground(man.x+(c*x+s*z)*k,man.z+(c*z-s*x)*k)-REGISTRY.sink-h0)/k)),clip:f.roll?.clip,u:f.roll?.u});
    ease(man,dt);
    if(fit.feet && f.stance!=='dismount'){
      // Up from the belly the feet begin where they lay.
      if(f.lay){ f.lay = false; man.mesh.updateMatrixWorld(true); for(const tag of ['L','R']){ const p = man.mesh.userData.rig.bones['foot'+tag].getWorldPosition(x1); f.plant[tag] = {x:p.x,z:p.z,yaw:f.look,pitch:1.1,h:.12,u:1,ex:0,ez:0,on:false}; } }
      fit.legs(plant(man,fit.feet,dt));
    } else { f.lay = true; f.lag = 0; }
    fit.hands();
    keep(man,dt);
    // Near enough to be seen: what the boots leave, and what they sound like.
    if(dt>0 && RANK[f.stance]!==2 && f.stance!=='roll' && f.stance!=='dismount' && traces.tread(man) && f.v>.4) say('step',man.mesh.position);
  }

  // Orders, one after the other. Each runs until it is done.
  const say_ = say;
  const orders = {
    *go(man,x,z,{pace=3.2,low=.3,carry:how=null,near=.25,crawl=false}={}){
      const f = man.f; f.pace = pace; f.low = low; f.carry = how; f.crawling = crawl; f.goal = [x,z]; f.mark = null; f.face = null;
      let time = 0; const limit = 6+Math.hypot(x-man.x,z-man.z)/(crawl?.25:pace)*1.6;
      while(f.goal && Math.hypot(man.x-x,man.z-z)>near && time<limit) time += yield;
      f.goal = null; f.crawling = false;
    },
    *wait(man,long,{stance='kneeling',carry:how='ready',face:yaw=null,low=0}={}){
      const f = man.f; f.rest = stance; f.carry = how; f.face = yaw; f.low = low; f.goal = null;
      let time = 0; while(time<long) time += yield;
    },
    *sign(man,kind,long,at){
      const f = man.f; f.errand = {kind,age:0,long,w:0,at};
      while(f.errand) yield;
    },
    // A dead man on the snow: covered, tried with the boot, gone through.
    *check(man,body,{shots=0,search=3}={}){
      const f = man.f, at = ()=>body.mesh.position, d = Math.hypot(man.x-at().x,man.z-at().z)||1;
      const ux = (man.x-at().x)/d, uz = (man.z-at().z)/d;
      yield* orders.go(man,at().x+ux*4.5,at().z+uz*4.5,{pace:2.4,low:.25});
      yield* orders.go(man,at().x+ux*1.75,at().z+uz*1.75,{pace:.95,low:.3,carry:'aim'});
      const chest = new T.Vector3(); body.limp ? chest.copy(body.limp.p[1]) : chest.copy(at());
      f.rest = 'stand'; f.low = .18; f.mark = chest; f.sure = true; f.shots = 0; f.face = null;
      let time = 0; while(time<1.1) time += yield;
      if(shots){ f.shots = shots; f.wait = 0; time = 0; while(f.shots>0 && time<2) time += yield; time = 0; while(time<.9) time += yield; }
      yield* orders.go(man,at().x+ux*.85,at().z+uz*.85,{pace:.8,low:.15,carry:'aim',near:.15});
      f.rest = 'stand'; f.mark = chest;
      for(time=0;time<.9;){ time += yield; f.nudge = Math.sin(Math.PI*Math.min(1,time/.9))**1.5; }
      f.nudge = 0; f.mark = null; f.sure = false;
      if(search){
        f.rest = 'search'; f.face = Math.atan2(-ux,-uz); time = 0;
        f.errand = {kind:'down',age:0,long:search,w:0,at:[-.05,.22,.62]};
        while(time<search){ time += yield; if(f.errand) f.errand.at = [-.10+.14*Math.sin(time*2.3),.20+.05*Math.sin(time*5.1),.60+.12*Math.sin(time*1.7+1)]; }
      }
      f.rest = 'stand'; f.face = null;
    },
    // Out to his place in the ring, and there he stays.
    *guard(man,x,z,yaw,{stance='kneeling'}={}){
      yield* orders.go(man,x,z,{pace:1.9,low:.12});
      const f = man.f; f.rest = stance; f.carry = stance==='prone'?'aim':'ready'; f.face = yaw; f.drop = 4;
      for(let n=0;;n++){
        let time = 0; const long = 4+6*rng(); while(time<long) time += yield;
        f.face = yaw+(rng()-.5)*.7;
        if(rng()<.5) yield* orders.sign(man,['helmet','goggles','strap','ear'][Math.floor(rng()*4)],1.4+rng());
        if(stance!=='prone' && rng()<.35) f.carry = f.carry==='ready'?'rest':'ready';
      }
    }
  };
  return {enlist,update,shed,settle,out,change,dodge,orders,dying,pose,high:man=>BODY[man.f.stance]??(.95-.3*man.f.lowNow)};
};
