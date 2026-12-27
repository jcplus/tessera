// Random-access events: independently seeded intervals survive film seeks.
function gesture(t,id,channel,span){
  const hash = n=>{const r=Math.sin(78.233*id+33.13*channel+n*12.9898)*43758.5453;return r-Math.floor(r);};
  const time = t+span*hash(-17);
  const k    = Math.floor(time/span);
  const key  = k*11;
  const rise = .29+.36*hash(key+1);
  const hold = .52+1.25*hash(key+2);
  const fall = .45+.46*hash(key+3);
  const age  = time-k*span-(span-rise-hold-fall)*hash(key+4);
  const ease = x=>{x=Math.max(0,Math.min(1,x));return x*x*(3-2*x);};
  const sign = hash(key+5)<.5?-1:1;
  return sign*(.58+.42*hash(key+6))*ease(age/rise)*ease((rise+hold+fall-age)/fall);
}
function idleMotion(t,id,alert=false){
  const seed   = 1.618*id+.39;
  const span   = alert?3.68:5.8;
  const breath = Math.sin(t*(1.69+.27*Math.cos(3.71*seed))+seed*2.8);
  const glance = gesture(t,id,1,span);
  const follow = gesture(t-.24,id,1,span);
  const dip    = gesture(t,id,2,7.3);
  const arm    = gesture(t,id,4,8.1);
  const shift  = .65*gesture(t,id,5,10.7);
  return {breath,shift,glance,follow,dip,arm};
}
REGISTRY.idleMotion = idleMotion;

// Every step an escort has taken between two points of his way, both in metres.
REGISTRY.escortSteps = function(inf,truck,roadZ,from,to){
  const id = inf.idleId, origin = truck.x-truck.travel+inf.escort[0], stride = 2.53+.095*Math.sin(id), out = [];
  const pathX = m=>origin+m+.32*Math.sin(.13*m+id), pathZ = m=>roadZ(pathX(m))+inf.escort[1]+.19*Math.sin(.22*m+1.7*id);
  const heading = m=>Math.atan2(pathX(m+.05)-pathX(m-.05),pathZ(m+.05)-pathZ(m-.05));
  for(const side of [-1,1]){
    const at = n=>(n-(side>0?.5:0)-id*.381+.1225)*stride;
    for(let n=Math.ceil((from-at(0))/stride);at(n)<to;n++){
      const a = at(n), yaw = heading(a);
      out.push([pathX(a)+side*.114*Math.cos(yaw),pathZ(a)-side*.114*Math.sin(yaw),yaw]);
    }
  }
  return out;
};
REGISTRY.escortPose = function(inf,truck,roadZ,slope,ground,t){
  const id = inf.idleId;
  const d  = truck.travel;
  const origin = truck.x-d+inf.escort[0];
  const pathX  = m=>origin+m+.32*Math.sin(.13*m+id);
  const pathZ  = m=>roadZ(pathX(m))+inf.escort[1]+.19*Math.sin(.22*m+1.7*id);
  const x = pathX(d), z = pathZ(d);
  const heading = m=>Math.atan2(pathX(m+.05)-pathX(m-.05),pathZ(m+.05)-pathZ(m-.05));
  const yaw = heading(d), c = Math.cos(yaw), s = Math.sin(yaw);
  const root = inf.mesh;
  inf.x = inf.targetX = x;
  inf.z = inf.targetZ = z;
  root.position.set(x,ground(x,z),z);
  root.rotation.y = yaw;
  const pace = Math.min(1,truck.curSpeed/3);
  inf.plants = null;
  if(pace<=.02){
    REGISTRY.poseInfantry(root,{mode:'aiming',idleTime:t,idleId:id});
    return;
  }

  // Express each step in travelled metres. A support foot has a fixed world
  // anchor even through bends and deceleration, with no frame history to reset.
  const stride = 2.53+.095*Math.sin(id);
  const phase  = d/stride+id*.381;
  const support = .245;
  const feet = {};
  let height = .812-.032*Math.cos((phase-support*.5)*4*Math.PI);
  for(const side of [-1,1]){
    const cycle = phase+(side>0?.5:0);
    const u = cycle-Math.floor(cycle);
    const a = (Math.floor(cycle)-(side>0?.5:0)-id*.381+support*.5)*stride;
    const b = a+stride;
    const swing = Math.max(0,(u-support)/(1-support));
    const w = swing*swing*(3-2*swing);
    const lift = Math.sin(Math.PI*swing)**2;
    const ax = pathX(a)+side*.114*Math.cos(heading(a));
    const az = pathZ(a)-side*.114*Math.sin(heading(a));
    const bx = pathX(b)+side*.114*Math.cos(heading(b));
    const bz = pathZ(b)-side*.114*Math.sin(heading(b));
    const dx = ax+(bx-ax)*w-x, dz = az+(bz-az)*w-z;
    const lx = c*dx-s*dz, lz = s*dx+c*dz;
    const ly = ground(x+dx,z+dz)-root.position.y+.067+lift*(.215+.083*Math.sin(6.283*swing));
    const maxRise = Math.sqrt(Math.max(.01,.824**2-(lx-side*.11)**2-lz*lz));
    height = Math.min(height,ly+.02+maxRise);
    feet[side<0?'L':'R'] = {lx,ly,lz,planted:u<=support,
      yaw:heading(a)+(heading(b)-heading(a))*w-yaw,roll:lift*(.36+.46*Math.sin(6.283*swing))};
  }
  inf.plants = feet;
  REGISTRY.poseInfantry(root,{mode:'running',pace,phase:phase*2*Math.PI,feet,height});
};
