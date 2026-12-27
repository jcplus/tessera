// Half-length includes projecting fittings and clearance for a swept barrel.
const envelope = {scout:2,ifv:4.4,cmdapc:4.3,ammotruck:4.8,truck:4.8,supertank:7.5};
REGISTRY.advanceColumn = function(column,dt,slow) {
  // Work from the head of the column. Stopped hulls and wrecks both reserve space.
  for (const e of column) {
    if (!e.alive) continue;
    let limit = 165;
    for (const lead of column) {
      if (lead.x<=e.x || Math.abs(lead.zOff-e.zOff)>5) continue;
      limit = Math.min(limit,lead.x-envelope[lead.type]-envelope[e.type]-3);
    }
    const gap    = Math.max(0,limit-e.x);
    const cruise = e.speed*(slow ? .48 : 1);
    // `wish`: what the crew wants; backwards as far as the next hull behind.
    let back = 0;
    if(e.wish<0 || e.curSpeed<0){
      let rear = -400;
      for(const o of column) if(o!==e && o.x<e.x && Math.abs(o.zOff-e.zOff)<=5) rear = Math.max(rear,o.x+envelope[o.type]+envelope[e.type]+2);
      back = Math.max(0,e.x-rear);
    }
    const target = e.wish==null ? Math.min(cruise,Math.sqrt(5*gap),gap*1.6) : e.wish<0 ? Math.max(e.wish,-Math.sqrt(3*back),-back*1.6) : Math.min(e.wish,Math.sqrt(5*gap),gap*1.6);
    const low    = e.wish==null ? 0 : -9;
    const speed  = Math.max(low,e.curSpeed+Math.max(-3.8*dt,Math.min(1.9*dt,target-e.curSpeed)));
    const step   = speed<0 ? Math.max(-back,speed*dt) : gap<.002 ? gap : Math.min(gap,speed*dt);
    e.curSpeed   = speed>=0 && step>=gap || speed<0 && step<=-back ? 0 : speed;
    e.travel    += step;
    e.x         += step;
  }
};

// The fixed cheeks carry a transverse shaft. Only the cradle, seal and tube tilt.
// The ram spans a hull lug and a moving crank, with separate sleeve and sliding rod.
function mountGun(T,M,pivot,half,radius,offset=0) {
  const mat = getMaterials(T,M);
  const base = new T.Group();
  base.name = 'fixed_elevation_fork';
  base.position.copy(pivot.position);
  base.scale.copy(pivot.scale);
  pivot.parent.add(base);
  const side = [-1,1];
  hardware(T,base,'fork_cheeks',loftBox(M,.086,.39,.48,{chamfer:.28,segments:20}),mat.enamel,
    side.map(s=>[s*(half+.049),0,-.093]));
  hardware(T,base,'axle_boss',loftCyl(M,.143,.13,.061,24),mat.rim,
    side.map(s=>[s*(half+.107),0,0,0,0,-s*Math.PI/2]));
  hardware(T,pivot,'trunnion_shaft',loftCyl(M,.073,.073,2*half+.296,24),mat.mechDark,
    [[0,0,0,0,0,Math.PI/2]]);
  hardware(T,pivot,'cradle_seal',annularTube(M,{rOuter:radius+.038,rInner:radius-.005,y0:.203,y1:.394,bevel:.009}),mat.enamel,
    [[offset,0,0,Math.PI/2]]);
  const x = half*.51;
  const lug = new T.Vector3(x,-.221,-.19);
  const end = new T.Vector3(x,-.17,.233);
  hardware(T,base,'ram_heel',loftCyl(M,.061,.061,.125,20),mat.rim,[[...lug,0,0,Math.PI/2]]);
  hardware(T,pivot,'ram_pin',loftCyl(M,.061,.061,.125,20),mat.rim,[[...end,0,0,Math.PI/2]]);
  const ram = new T.Group();
  ram.name = 'elevation_ram';
  ram.position.copy(lug);
  base.add(ram);
  const sleeve = new T.Mesh(loftCyl(M,.047,.047,.24,20,{baseZero:true}),mat.mechDark);
  const rod = new T.Mesh(loftCyl(M,.029,.029,.30,20,{baseZero:true}),mat.rim);
  sleeve.name = 'ram_sleeve';
  rod.name = 'ram_rod';
  ram.add(sleeve,rod);
  const axis = new T.Vector3(0,1,0), diff = new T.Vector3();
  const update = ()=>{
    diff.copy(end).applyQuaternion(pivot.quaternion).sub(lug);
    rod.position.y = diff.length()-.30;
    ram.quaternion.setFromUnitVectors(axis,diff.normalize());
  };
  update();
  return update;
}

// Lens origins also drive the participating snow and headlamp pools.
const lighting = {
  ifv:[1.24,1.615,3.505,.039], scout:[.42,.86,1.36,.068],
  cmdapc:[1.08,1.13,3.87,.081], supertank:[1.58,1.29,4.13,.082],
  truck:[.945,1.56,4.06,.10], ammotruck:[.945,1.56,4.06,.10]
};
function lampSeats(T,M,root,type) {
  const [x,y,z,r] = lighting[type], mat = getMaterials(T,M);
  const pair = [-x,x].map(s=>[s,y,z,Math.PI/2]);
  hardware(T,root,'headlamp_bezels',annularTube(M,{rOuter:r+.022,rInner:r-.003,y0:-.152,y1:.018,bevel:.004}),mat.mechDark,pair);
  if(type==='cmdapc'||type==='supertank') hardware(T,root,'sealed_beams',loftCyl(M,r,r,.05,20),mat.searchlightBulb,
    pair.map(([s])=>[s,y,z-.024,Math.PI/2]));
}

// Sample the light cone along each camera ray. The cone is a volume bound,
// not a solid emissive surface. Only the nearest pair needs shadow-free spot lights.
// The lamps themselves never leave the scene, they only go dark: a change in their
// number would have every material made anew in the middle of a shot.
function snowLights(T,group,scene,clock,camera,flow) {
  const lamps = new Map();
  const optics = [-1,1].map(()=>{
    const spot = new T.SpotLight(0xffeacd,1.45,14,.45,.8,1.65);
    scene.add(spot,spot.target);
    return spot;
  });
  // Integrate two scales of advected snow density in world space. A shaft is
  // only the integration boundary: wind shears the illuminated folds inside it.
  function shaft(long){
    const range  = long ? 84 : 16;
    const lens   = long ? .272 : .085;
    const spread = long ? .091 : .202;
    const volume = new T.CylinderGeometry(lens+range*spread,lens,range,32);
    volume.rotateX(Math.PI/2);
    volume.translate(0,0,range/2);
    const haze = new T.ShaderMaterial({
      transparent:true,depthWrite:false,side:T.FrontSide,blending:T.AdditiveBlending,
      uniforms:{sec:clock,flow,field:{value:REGISTRY.weatherMap},cone:{value:new T.Vector3(lens,spread,range)}},
      defines:{STEPS:long?14:8,SEARCH:long?1:0},
      vertexShader:`
        varying vec3 p,eye,world;
        void main(){
          p=position;
          eye=-modelViewMatrix[3].xyz*mat3(modelViewMatrix);
          world=(modelMatrix*vec4(p,1.)).xyz;
          gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.);
        }`,
      fragmentShader:`
        varying vec3 p,eye,world;
        uniform float sec;
        uniform vec3 cone;
        uniform sampler2D field;
        uniform vec4 flow;
        ${squallGLSL}
        void main(){
          vec3 ray=normalize(p-eye);
          vec3 dir=normalize(world-cameraPosition);
          float radius=cone.x+cone.y*p.z;
          float ds=min(cone.z,2.*radius/max(.085,length(ray.xy)))/float(STEPS);
          float gust=advection(sec,flow);
          float transmittance=exp(-squallDepth(field,world-cameraPosition,gust,flow));
          float extinction=0.;
          float total=0.;
          for(int i=0;i<STEPS;i++){
            float t=(float(i)+.5)*ds;
            vec3 v=p+ray*t;
            if(v.z<0. || v.z>cone.z) continue;
            float r=cone.x+cone.y*v.z;
            float edge=dot(v.xy,v.xy)/(r*r);
            if(edge>=1.) continue;
            vec3 q=world+dir*t+vec3(gust,0.,-.058*gust);
            vec2 st=vec2(q.x-.31*q.z,q.y+.12*q.z);
            vec4 eddy=texture2D(field,st*vec2(.008,.032)+vec2(.031,-.013)*sec);
            vec2 warp=st+vec2(1.4,.52)*(eddy.rg-.5);
            vec4 folds=texture2D(field,warp*vec2(.022,.155)+vec2(-.013,.071)*sec);
            float density=.12+1.87*smoothstep(.29,.76,.42*eddy.g+.39*folds.r+.19*folds.b);
            density*=.37+1.28*folds.g;
            float snow=squallAt(field,world+dir*t,gust,flow);
            density*=.58+13.*snow;
            extinction+=ds*(.024*density+snow);
            float fade=(1.-smoothstep(.56,1.,v.z/cone.z))*exp(-2.42*v.z/cone.z);
            float core=pow(1.-edge,1.65);
            #if SEARCH == 0
              fade*=smoothstep(-1.26,-.53,v.y-.119*v.z);
            #endif
            total+=density*core*fade*exp(-extinction-v.z*(snow+.05))/(r+.18);
          }
          float forward=pow(max(0.,-ray.z),8.);
          float power=SEARCH==1?.41:.091;
          float alpha=1.-exp(-total*ds*(power+(SEARCH==1?.07:.071)*forward));
          gl_FragColor=vec4(SEARCH==1?vec3(.94,.94,.87):vec3(.92,.837,.69),alpha*transmittance*(SEARCH==1?mix(.84,.38,smoothstep(.55,1.,forward))*mix(1.,.58,smoothstep(2.,20.,p.z)):.53));
        }`
    });
    return new T.Mesh(volume,haze);
  }
  const headlight = shaft(false);
  const search = shaft(true);
  search.name = 'drifting_searchlight';
  search.renderOrder = 4;
  group.add(search);
  const flood = new T.SpotLight(0xfff5d4,315,74,.11,.8,1.48);
  scene.add(flood,flood.target);
  const glow = new T.ShaderMaterial({
    uniforms:{sec:clock,flow,field:{value:REGISTRY.weatherMap}},
    transparent:true,depthWrite:false,blending:T.AdditiveBlending,
    vertexShader:`varying vec2 v;varying float facing;
      uniform float sec;
      uniform vec4 flow;
      uniform sampler2D field;
      ${squallGLSL}
      void main(){
        v=position.xy;
        vec4 c=modelViewMatrix[3];
        facing=smoothstep(-.08,.93,dot(normalize(-c.xyz),modelViewMatrix[2].xyz));
        float tau=squallDepth(field,modelMatrix[3].xyz-cameraPosition,advection(sec,flow),flow);
        facing*=.55*exp(-1.15*tau);
        c.xy+=position.xy*(.53+.23*min(1.,tau));
        gl_Position=projectionMatrix*c;
      }`,
    fragmentShader:`varying vec2 v;varying float facing;
      void main(){float r=length(v);gl_FragColor=vec4(1.,.8,.5,facing*(exp(-5.*r)+.7*exp(-24.*r)));}`
  });
  const halo = new T.PlaneGeometry(2,2);
  return (vehicles,dark=false)=>{
    let nearest=null, distance=Infinity;
    const tank = vehicles.find(e=>e.type==='supertank');
    search.visible = !!tank?.alive && tank.searchlightOn;
    flood.intensity = search.visible && !dark ? 315 : 0;
    if(search.visible){
      const mount = tank.mesh.userData.rig.searchlight;
      mount.localToWorld(search.position.set(0,.28,.363));
      mount.getWorldQuaternion(search.quaternion);
      flood.position.copy(search.position);
      flood.target.position.set(0,0,30).applyQuaternion(search.quaternion).add(search.position);
    }
    for(const e of vehicles) {
      if(!lamps.has(e)){
        const [x,y,z]=lighting[e.type];
        const pair=new T.Group();
        for(const s of [-1,1]){
          const shaft=headlight.clone();
          shaft.position.set(s*x,y,z);
          shaft.rotation.x=.119;
          shaft.renderOrder=4;
          const bloom=new T.Mesh(halo,glow);
          bloom.position.set(s*x,y,z+.036);
          bloom.renderOrder=5;
          pair.add(shaft,bloom);
        }
        lamps.set(e,pair);
        group.add(pair);
      }
      const pair=lamps.get(e);
      pair.visible=e.alive;
      pair.position.copy(e.mesh.position);
      pair.quaternion.copy(e.mesh.quaternion);
      const d=pair.position.distanceToSquared(camera.position);
      if(e.alive && d<distance){ nearest=pair; distance=d; }
    }
    optics.forEach((spot,i)=>{
      spot.intensity=nearest && !dark ? 1.45 : 0;
      if(!nearest) return;
      spot.position.copy(nearest.children[2*i].position).applyQuaternion(nearest.quaternion).add(nearest.position);
      spot.target.position.set(0,-1.4,8).applyQuaternion(nearest.quaternion).add(spot.position);
    });
  };
}

// Spatial suspension response: deterministic on seeks, at rest and in replay.
// Sample the same road profile as the snow mesh, then fit a sprung chassis plane.
REGISTRY.ride = function(e,roadY,time) {
  const root   = e.mesh;
  const wheels = root.userData.rig?.wheels;
  const span   = e.type==='scout' ? .94 : 2.36;
  const width  = e.type==='scout' ? .68 : 1.34;
  const yaw    = root.rotation.y;
  const speed  = Math.min(1,(e.curSpeed||0)/5);
  const base   = roadY(e.x,e.z);
  const sin    = Math.sin(yaw), cos = Math.cos(yaw);
  const sample = (x,z)=>roadY(e.x+sin*z+cos*x,e.z+cos*z-sin*x)-base;
  const contacts = wheels || [{pivot:{position:{x:-width,z:span}}},{pivot:{position:{x:width,z:span}}},
    {pivot:{position:{x:-width,z:-span}}},{pivot:{position:{x:width,z:-span}}}];
  let lift=0, pitch=0, roll=0, zz=0, xx=0;
  // Vertical change of the sprung plane across two road intervals.
  // Reconstruct it spatially so seeking and replay use the same seat impulse.
  const impulse = e.seatImpulse ||= {lift:0,pitch:0,roll:0};
  let heave=0, tip=0, bank=0;
  for(const w of contacts){
    const {x,z} = w.pivot.position;
    w.ground    = sample(x,z);
    const lag   = .48*speed;
    const a     = sample(x,z-lag);
    const b     = sample(x,z-2*lag);
    const c     = sample(x,z-3*lag);
    const d     = sample(x,z-4*lag);
    const y     = .48*w.ground+.37*a+.15*b;
    const shock = y-2*(.48*a+.37*b+.15*c)+.48*b+.37*c+.15*d;
    heave+=shock; tip-=shock*z; bank+=shock*x;
    lift+=y; pitch-=y*z; roll+=y*x; zz+=z*z; xx+=x*x;
  }
  const limit = a=>Math.max(-.115,Math.min(.115,a));
  const motor = speed*Math.sin(49*time+e.travel*.7);
  pitch = limit(pitch/zz)+.0016*motor;
  roll  = limit(roll/xx)+.0012*motor;
  lift  = limit(lift/contacts.length)+.004*motor;
  impulse.lift  = speed*heave/contacts.length;
  impulse.pitch = speed*tip/zz;
  impulse.roll  = speed*bank/xx;
  // The whole hull on its springs after a shot.
  const rock = e.rock; if(rock){ pitch += rock.pitch; roll += rock.roll; root.position.x += Math.sin(yaw)*rock.surge; root.position.z += Math.cos(yaw)*rock.surge; }
  root.position.y = base+lift;
  root.rotation.set(pitch,yaw,roll,'YXZ');
  for(const belt of e.tracks||[]){
    const x = belt.position.x;
    belt.userData.advance(e.travel,localZ=>{
      const z = localZ+belt.position.z;
      return sample(x,z)-lift+pitch*z-roll*x;
    });
  }
  if(!wheels) return;
  const radius = e.type==='ifv' ? .62 : .68;
  for(const [i,w] of wheels.entries()){
    const p = w.pivot.position;
    p.y = radius+limit(w.ground-lift+pitch*p.z-roll*p.x);
    if(i%2===0) continue;
    const a = wheels[i-1].pivot.position;
    const axle = w.axle ||= root.getObjectByName((e.type==='ifv'?'axle_shaft_':'truck_axle_')+(i>>1));
    axle.position.y = (a.y+p.y)*.5;
    axle.rotation.z = Math.PI/2+Math.atan2(p.y-a.y,p.x-a.x);
  }
};

// Lane splines are sampled at the contact point, not shifted with the vehicle.
REGISTRY.wander = (i,x)=>.46*Math.sin(.047*x+2.38*i)+.183*Math.sin(.129*x+.73*i)+.067*Math.sin(.243*x+1.91*i);
REGISTRY.steering = (i,x)=>.46*.047*Math.cos(.047*x+2.38*i)+.183*.129*Math.cos(.129*x+.73*i)+.067*.243*Math.cos(.243*x+1.91*i);
