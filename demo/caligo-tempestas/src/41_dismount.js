// Off a hull and into the fight. A man on the edge leans out with a hand on the
// deck, slides off, lets his legs hang before he drops and goes into his knees
// when the ground comes; one in a hatch or a saddle climbs out to the edge first.
REGISTRY.dismount = function(T,{ground,squads,landed}) {
  const smooth = x=>{x=Math.min(1,Math.max(0,x));return x*x*(3-2*x);}, mix = (a,b,u)=>a+(b-a)*u, span = (u,a,b)=>smooth((u-a)/(b-a));
  const wrap = a=>Math.atan2(Math.sin(a),Math.cos(a)), V = (x,y,z)=>new T.Vector3(x,y,z), HANG = .86;
  // Through places at given times, without stopping at any.
  const along = (u,keys)=>{
    let i = 0; while(i<keys.length-2 && u>keys[i+1][0]) i++;
    const [a,p] = keys[i], [b,q] = keys[i+1], h = b-a, r = Math.min(1,Math.max(0,(u-a)/h));
    const slope = (k,j)=>k===0||k===keys.length-1 ? 0 : (keys[k+1][1][j]-keys[k-1][1][j])/(keys[k+1][0]-keys[k-1][0]);
    return V(...p.map((v,j)=>{ const m = slope(i,j)*h, n = slope(i+1,j)*h; return v+(q[j]-v)*r*r*(3-2*r)+m*r*(1-r)*(1-r)-n*r*r*(1-r); }));
  };
  function begin(man,vehicle,wait,scene){
    const hull = vehicle.mesh, rig = man.mesh.userData.rig, [x,,z,yaw] = man.seatOffset;
    hull.updateWorldMatrix(true,true);
    const back = hull.matrixWorld.clone().invert(), spot = b=>b.getWorldPosition(V()).applyMatrix4(back);
    const d = man.dismount = {vehicle,kind:{seated:'edge',driving:'saddle'}[man.initialPose]||'hatch',side:x<0?-1:1,age:-wait,yaw,stage:'wait',
      seat:back.clone().multiply(man.mesh.matrixWorld),from:spot(rig.pelvisBone),feet:{L:spot(rig.bones.footL),R:spot(rig.bones.footR)}};
    d.deck = d.kind==='saddle' ? .66 : 1.98; d.rim = d.kind==='saddle' ? .72 : 1.36; d.out = d.side*Math.PI/2;
    d.climb = {edge:0,saddle:1.05,hatch:1.75}[d.kind]; d.tall = d.kind==='saddle' ? .72 : .47; d.z = d.kind==='saddle' ? z+.1 : z;
    scene.attach(man.mesh); man.mountedOn = null;
  }
  // One moment of it, all in the hull's own space.
  function onHull(d,t){
    const {side:s,from:p,deck,rim,z} = d, c = d.climb ? Math.min(1,t/d.climb) : 1, g = span(t-d.climb,0,.46), push = Math.min(1,Math.max(0,(t-d.climb-.46)/.28)), k = push*push;
    if(d.kind==='edge'){
      const yaw = mix(d.yaw,d.out,.5*g+.5*push), left = V(-Math.cos(yaw),0,Math.sin(yaw));
      return {push,yaw,at:V(p.x+s*(.12*g+.19*k),p.y+.015*g-.10*k,p.z),lumbar:mix(.10,.58,g)-.22*k,chest:mix(.10,.26,g)-.10*k,hip:.10*g,
        body:{L:[-.12,HANG-mix(.46,.80,k),mix(mix(.47,.33,g),.15,k),.45*k],R:[.12,HANG-mix(.46,.76,k),mix(mix(.45,.36,g),.05,k),.5*k]},
        palm:V(p.x-s*.02,deck+.06,p.z).addScaledVector(left,.31),weight:g};
    }
    // Out: the outer foot goes first, the other after it, then both to the edge.
    const at = along(c,d.kind==='hatch' ? [[0,p.toArray()],[.32,[p.x+s*.12,deck+.10,z]],[.6,[p.x+s*.40,deck+.45,z]],[1,[s*(rim-.16),deck+d.tall,z]]] : [[0,p.toArray()],[.45,[s*.20,deck+.62,z-.04]],[1,[s*(rim-.14),deck+d.tall,z]]]);
    const step = (a,to,from,till,high)=>{ const u = (c-from)/(till-from), e = smooth(u); if(u<=0) return a; const q = a.clone().lerp(to,e); q.y += high*Math.sin(Math.PI*Math.min(1,u)); return q; };
    const first = s>0?'R':'L', other = s>0?'L':'R', on = deck+.085, feet = {};
    if(d.kind==='hatch'){
      feet[first] = step(step(d.feet[first],V(p.x+s*.42,on,z+.06),.16,.42,.22),V(s*rim,on,z-.12),.60,.80,.10);
      feet[other] = step(step(d.feet[other],V(p.x+s*.20,on,z-.10),.40,.62,.24),V(s*(rim-.05),on,z+.13),.78,.98,.10);
    } else {
      feet[first] = step(d.feet[first],V(s*rim,on,z-.12),.08,.42,.10);
      feet[other] = step(d.feet[other],V(s*(rim-.05),on,z+.13),.44,.94,.42);
    }
    at.x += s*(.05*g+.26*k); at.y += -.12*g*(1-push)+.16*k;
    const yaw = mix(d.yaw,d.out,span(c,.42,1));
    return {push,yaw,at,feet,lumbar:mix(.55,.62,g)-.30*k,chest:.25,hip:.12,
      palm:c<.55 ? V(p.x-.42,deck+.06,z+.22) : V(s*(rim-.05),deck+.06,z).addScaledVector(V(-Math.cos(yaw),0,Math.sin(yaw)),.36),weight:c<.55 ? span(c,0,.08)*(1-span(c,.42,.54)) : g*(1-push)};
  }
  const rel = (man,yaw,root,p,k)=>{ const c = Math.cos(yaw), s = Math.sin(yaw), x = p.x-root.x, z = p.z-root.z; return [(c*x-s*z)/k,(p.y-root.y)/k,(s*x+c*z)/k]; };
  function show(man,at,yaw,H,step,dt,t){
    const k = man.mesh.scale.x, root = V(at.x,at.y-H*k,at.z);
    man.x = root.x; man.z = root.z; man.f.look = yaw; man.mesh.position.copy(root); man.mesh.quaternion.setFromAxisAngle(V(0,1,0),yaw);
    if(step.world) step.feet = Object.fromEntries(['L','R'].map(tag=>[tag,[...rel(man,yaw,root,step.world[tag],k),step.pitch?.[tag]||0]]));
    if(step.palm) step.palm = rel(man,yaw,root,step.palm,k);
    man.f.step = {H,...step};
    squads.pose(man,dt,t,[0,0,1]);
    man.f.lastFeet = step.feet;
  }
  function step(man,dt,t){
    const d = man.dismount, f = man.f, hull = d.vehicle.mesh, k = man.mesh.scale.x, m = man.mesh;
    d.age += dt*man.habit.quick**.6; f.held = Math.min(1,f.held+dt/.34);
    if(d.age<=0){
      // Still aboard, and carried along.
      hull.updateWorldMatrix(true,false); m.matrix.multiplyMatrices(hull.matrixWorld,d.seat); m.matrix.decompose(m.position,m.quaternion,m.scale); m.scale.setScalar(k);
      man.x = m.position.x; man.z = m.position.z; return;
    }
    if(d.stage==='wait'){
      d.stage = 'hull'; if(m.userData.rig.lap) m.userData.rig.lap.visible = false;
      f.look = Math.atan2(2*(m.quaternion.x*m.quaternion.z+m.quaternion.w*m.quaternion.y),1-2*(m.quaternion.x**2+m.quaternion.y**2));
      if(man.frame) man.frame.y = m.position.y;
      f.before = f.hold = 'hand'; f.held = 1; squads.change(man,'dismount',.42);
    }
    if(d.stage==='hull'){
      hull.updateWorldMatrix(true,false);
      const w = onHull(d,d.age), way = V(Math.sin(w.yaw),0,Math.cos(w.yaw)).transformDirection(hull.matrixWorld), at = w.at.applyMatrix4(hull.matrixWorld), yaw = Math.atan2(way.x,way.z);
      const world = w.feet && {L:w.feet.L.clone().applyMatrix4(hull.matrixWorld),R:w.feet.R.clone().applyMatrix4(hull.matrixWorld)};
      show(man,at,yaw,HANG,{lumbar:w.lumbar,chest:w.chest,hip:w.hip,feet:w.body,world,palm:w.palm.applyMatrix4(hull.matrixWorld),weight:w.weight,pitch:w.feet&&{L:.5*w.push,R:.5*w.push}},dt,t);
      if(d.was && dt>0) d.v = at.clone().sub(d.was).divideScalar(dt); d.was = at.clone();
      if(w.push>=1){ d.stage = 'air'; d.at = at; d.yaw = yaw; d.v ??= V(way.x,0,way.z); d.v.clampLength(0,4); d.off = f.lastFeet; d.fell = 0; d.lean = w.lumbar; }
      return;
    }
    if(d.stage==='air'){
      d.fell += dt; d.v.y -= 9.8*dt; d.at.addScaledVector(d.v,dt);
      const floor = ground(d.at.x,d.at.z)-REGISTRY.sink, u = smooth(d.fell/.2), bend = smooth(1-(d.at.y-floor-.80*k)/.5);
      const hang = {L:[-.13,HANG-.80+.05*bend,.20,mix(.4,-.05,bend)],R:[.14,HANG-.77+.04*bend,.05,mix(.45,.05,bend)]};
      const feet = Object.fromEntries(['L','R'].map(tag=>[tag,hang[tag].map((v,j)=>mix(d.off[tag][j],v,u))]));
      const low = Math.min(feet.L[1],feet.R[1]);
      if(d.at.y-(HANG-low+.07)*k<=floor){
        // Down. The feet stay where they struck; the rest goes on into them.
        d.stage = 'down'; d.age = 0; const c = Math.cos(d.yaw), s = Math.sin(d.yaw), root = d.at.y-HANG*k;
        d.strike = Object.fromEntries(['L','R'].map(tag=>{ const [x,,z] = feet[tag], X = d.at.x+(c*x+s*z)*k, Z = d.at.z+(c*z-s*x)*k; return [tag,V(X,ground(X,Z)-REGISTRY.sink+.07*k,Z)]; }));
        d.H0 = Math.min(.88,(d.at.y-floor)/k); d.speed = d.v.y/k; d.go = V(d.v.x,0,d.v.z); d.floor = floor; d.start = -dt; landed(man);
      } else { show(man,d.at,d.yaw,HANG,{lumbar:mix(d.lean,.20,u)+.12*bend,chest:.16,hip:.08,feet,spread:Math.sin(Math.PI*Math.min(1,d.fell/.5))},dt,t); return; }
    }
    d.start += dt;
    const s = d.start, w = 15, low = .45, a = d.H0-low, H = low+(a+(d.speed+w*a)*s)*Math.exp(-w*s), on = 1-Math.exp(-s/.10), sunk = 1-(H-low)/Math.max(.1,a);
    const at = V(d.at.x+d.go.x*.10*on,d.floor+H*k,d.at.z+d.go.z*.10*on), way = V(Math.sin(d.yaw),0,Math.cos(d.yaw)), palm = at.clone().addScaledVector(way,.46*k).add(V(-Math.cos(d.yaw),0,Math.sin(d.yaw)).multiplyScalar(.24*k));
    palm.y = ground(palm.x,palm.z)+.03;
    show(man,at,d.yaw,H,{lumbar:.32+.42*sunk,chest:.16+.16*sunk,hip:.08+.22*sunk,world:d.strike,pitch:{L:0,R:.55*sunk},palm,weight:span(s,.06,.20)*(1-span(s,.34,.52))},dt,t);
    if(s>=.50){
      man.dismount = null; f.step = null; f.v = 0; f.lay = false; f.lowNow = 1; f.flinch = .25;
      for(const tag of ['L','R']) f.plant[tag] = {x:d.strike[tag].x,z:d.strike[tag].z,yaw:d.yaw,pitch:tag==='R'?.55:0,h:.07,u:1,ex:0,ez:0,on:false};
      squads.change(man,'kneeling',.40);
    }
  }
  return {begin,step};
};
