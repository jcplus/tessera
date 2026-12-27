// Everything that leaves a barrel, at some two thirds of its true speed so that
// the eye can follow. A round is a point with a speed; what is seen
// of it is the stretch it covers while the shutter is open. Most carry no light
// and are known only by the snow they kick up.
//   speed m/s, drag 1/s, how many in ten glow, light, width m, flash m
REGISTRY.calibres = {
  rifle:   {speed:430, drag:.45, glow:6, light:16, wide:.013,flash:.42,snow:.55,bounce:.40},
  machine: {speed:470, drag:.40, glow:8, light:19, wide:.016,flash:.62,snow:.75,bounce:.46},
  heavy:   {speed:510, drag:.35, glow:9, light:24, wide:.021, flash:.95,snow:1.1,bounce:.42},
  cannon:  {speed:560, drag:.22, glow:10,light:34, wide:.042, flash:1.9,snow:2.3,bounce:.10},
  main:    {speed:980, drag:.08, glow:10,light:44, wide:.10,  flash:4.0,snow:4,  bounce:0},
  rocket:  {speed:46,  drag:0,   glow:10,light:30, wide:.16, flash:1.6,snow:3,  bounce:0}
};
REGISTRY.gunfire = function(T,M,scene,ground,field,smoke) {
  const rng = makeRng(90210), KIND = REGISTRY.calibres;
  const rounds = [], puffs = [], flashes = [], brass = [];
  const v = new T.Vector3(), w = new T.Vector3(), eye = new T.Vector3();

  function cards(most,attributes,material,order,name) {
    const g = new T.InstancedBufferGeometry(), at = {};
    g.setAttribute('position',new T.Float32BufferAttribute([-1,-1,0,1,-1,0,1,1,0,-1,1,0],3));
    g.setIndex([0,1,2,0,2,3]);
    for(const [key,size] of Object.entries(attributes)){
      at[key] = new T.InstancedBufferAttribute(new Float32Array(most*size),size);
      at[key].setUsage(T.DynamicDrawUsage);
      g.setAttribute(key,at[key]);
    }
    const mesh = new T.Mesh(g,material);
    mesh.name = name; mesh.frustumCulled = false; mesh.renderOrder = order;
    g.instanceCount = 0;
    scene.add(mesh);
    return {mesh,at,most,show(n){g.instanceCount=n;for(const a of Object.values(at)) a.needsUpdate=true;}};
  }
  const uniforms = {field:{value:field},heat:{value:0},pixel:{value:.001}};
  const additive = {uniforms,transparent:true,depthWrite:false,blending:T.AdditiveBlending,side:T.DoubleSide};

  // A streak from tail to head. Never thinner than a pixel: it dims instead.
  const lines = cards(700,{head:3,tail:3,tint:4},new T.ShaderMaterial({...additive,
    vertexShader:`attribute vec3 head,tail; attribute vec4 tint; uniform float pixel; varying vec2 at; varying vec3 col; varying float slim;
      void main(){
        vec4 a=viewMatrix*vec4(tail,1.),b=viewMatrix*vec4(head,1.);
        // Cut at the eye, so that one passing overhead does not fold over.
        if(a.z>-.4 && b.z<-.4) a=mix(b,a,(-.4-b.z)/(a.z-b.z));
        if(b.z>-.4 && a.z<-.4) b=mix(a,b,(-.4-a.z)/(b.z-a.z));
        float t=position.x*.5+.5; vec4 p=mix(a,b,t);
        vec2 along=b.xy/-b.z-a.xy/-a.z; float l=length(along);
        along=l>1e-5?along/l:vec2(0.,1.);
        float least=-p.z*pixel*1.7, wide=max(tint.w,least);
        slim=min(1.,.35+.65*tint.w/least);
        p.xy+=vec2(-along.y,along.x)*position.y*wide*2.2+along*(position.x)*wide*1.4;
        at=vec2(t,position.y); col=tint.rgb;
        gl_Position=(a.z>-.35&&b.z>-.35)?vec4(2.,2.,2.,1.):projectionMatrix*p;
      }`,
    fragmentShader:`uniform float heat; varying vec2 at; varying vec3 col; varying float slim;
      void main(){
        float across=exp(-5.5*at.y*at.y)-.004, core=exp(-34.*at.y*at.y);
        // Brightest at the burning base, a long dying smear behind it.
        float run=(.10*at.x+.90*pow(at.x,5.))*smoothstep(1.02,.95,at.x);
        vec3 c=col*across*.30+(col*.55+vec3(dot(col,vec3(.30))))*core;
        if(heat>.5) c=vec3(dot(c,vec3(.2)));
        gl_FragColor=vec4(max(c,0.)*run*slim,1.);
      }`}),7,'tracer_streaks');

  // Burning gas at the muzzle: a jet along the barrel and a ragged star before it.
  const fires = cards(160,{at0:3,way:3,form:3},new T.ShaderMaterial({...additive,
    vertexShader:`attribute vec3 at0,way,form; varying vec2 at; varying vec3 shape; varying float along;
      void main(){
        vec4 p=viewMatrix*vec4(at0+way*form.x*.42,1.); vec3 d=(viewMatrix*vec4(way,0.)).xyz;
        float side=length(d.xy); vec2 e=side>.02?d.xy/side:vec2(1.,0.); along=side;
        at=position.xy; shape=form;
        vec2 q=position.xy*form.x*vec2(mix(.62,1.,side),.62);
        p.xy+=e*q.x+vec2(-e.y,e.x)*q.y;
        p.z+=form.x*.25;
        gl_Position=projectionMatrix*p;
      }`,
    fragmentShader:`precision highp sampler3D; uniform sampler3D field; uniform float heat; varying vec2 at; varying vec3 shape; varying float along;
      void main(){
        vec4 n=textureLod(field,vec3(at*.11+shape.y,shape.y*3.),0.);
        vec2 p=at; float r=length(p);
        float jet=mix(r,length(vec2((p.x+.1)*.95,p.y*mix(2.6,1.2,smoothstep(-.8,.9,p.x)))),along);
        float a=atan(p.y,p.x), star=.16*pow(abs(cos(a*2.5+shape.y*6.3)),6.);
        float f=smoothstep(.86+star,.05,jet+.85*(n.r-.5)+.4*(n.g-.5));
        f*=smoothstep(1.,.8,r);
        vec3 c=mix(vec3(2.6,.62,.10),vec3(9.,6.2,3.1),smoothstep(.25,.9,f))*f*shape.z;
        gl_FragColor=vec4(heat>.5?vec3(dot(c,vec3(.25))):c,1.);
      }`}),8,'muzzle_flashes');

  // Snow and dust thrown up by what comes down.
  const spray = cards(2600,{where:4,look:4},new T.ShaderMaterial({uniforms,transparent:true,depthWrite:false,
    vertexShader:`attribute vec4 where,look; varying vec2 at; varying vec4 kind;
      void main(){
        at=position.xy; kind=look; vec4 q=viewMatrix*vec4(where.xyz,1.);
        float c=cos(look.z*6.3),s=sin(look.z*6.3);
        q.xy+=mat2(c,s,-s,c)*position.xy*where.w; gl_Position=projectionMatrix*q;
      }`,
    // look: how thick, how dark, which grain, how old.
    fragmentShader:`precision highp sampler3D; uniform sampler3D field; uniform float heat; varying vec2 at; varying vec4 kind;
      void main(){
        float r=dot(at,at); if(r>1.) discard;
        vec4 n=textureLod(field,vec3(at*.07+kind.z*7.,kind.z*3.),0.),m=textureLod(field,vec3(at*.21+kind.z,kind.z*9.),0.);
        float body=smoothstep(.05+.35*kind.w,.8+.2*kind.w,1.-r+.95*(n.r-.5)+.9*(m.g-.5));
        float a=body*kind.x; if(a<.012) discard;
        vec3 c=mix(vec3(.60,.63,.69),vec3(.93,.95,.99),clamp(.55+.8*(n.b-.5)+.25*(m.r-.5),0.,1.));
        c=mix(c,vec3(.13,.125,.12),kind.y);
        gl_FragColor=vec4(heat>.5?vec3(.36+.2*kind.y):c,a);
      }`}),6,'struck_snow');

  const shell = new T.InstancedMesh(M.ProfileLoft([[-.5,.40],[-.42,.5],[.18,.47],[.3,.3],[.5,.29]]
    .map(([y,r])=>({center:[0,y,0],radii:[r*.24,r*.24]})),{segments:9}),
    new T.MeshStandardMaterial({color:0xb98a3e,metalness:.9,roughness:.32}),220);
  shell.name = 'spent_brass'; shell.frustumCulled = false; shell.count = 0;
  scene.add(shell);
  const holder = new T.Object3D();

  // One lamp for whichever flash the camera is nearest to.
  const lamp = new T.PointLight(0xffa04a,0,46,1.7);
  scene.add(lamp);

  function puff(x,y,z,vx,vy,vz,size,grow,life,thick,dark=0,fall=7){
    if(puffs.length<spray.most-(thick<.4?400:0)) puffs.push({x,y,z,vx,vy,vz,size,grow,life,thick,dark,fall,age:0,seed:rng()});
  }
  // A narrow spurt straight up and a low skirt around it.
  function kick(p,size,dark=0){
    const n = Math.round(4+4*size);
    for(let i=0;i<n;i++){
      const up = rng(), a = rng()*6.283, side = (.35+.9*rng())*(1.15-up)*size**.5;
      puff(p.x,p.y+.04,p.z,Math.cos(a)*side,(1.6+7.4*up)*size**.55,Math.sin(a)*side,
        (.07+.09*rng())*size**.8,(.42+.5*(1-up))*size**.8,.45+.75*rng()*size**.4,.62+.3*rng(),dark*rng());
    }
    for(let i=0;i<n/2;i++){
      const a = rng()*6.283, s = (1.2+1.6*rng())*size**.6;
      puff(p.x,p.y+.06,p.z,Math.cos(a)*s,.5,Math.sin(a)*s,.14*size,.8*size**.7,.6+.7*rng(),.34,dark*.5,1);
    }
  }
  function flash(pos,way,size,power=1){
    flashes.push({x:pos.x,y:pos.y,z:pos.z,dx:way.x,dy:way.y,dz:way.z,size:size*(.75+.5*rng()),power,age:0,life:.028+.012*size,seed:rng()});
    const near = power*size*size*90/(1+eye.distanceToSquared(pos)*.0025);
    if(near>lamp.intensity){ lamp.intensity = Math.min(900,near); lamp.position.copy(pos).addScaledVector(way,size*.5); }
  }

  // way must be of length one. `side` is 0 for the ridge, 1 for the column.
  function shoot(kind,pos,way,side,more={}){
    const k = KIND[kind];
    const lit = more.lit ?? rng()*10<k.glow;
    if(rounds.length<900) rounds.push({kind,side,lit,x:pos.x,y:pos.y,z:pos.z,vx:way.x*k.speed,vy:way.y*k.speed,vz:way.z*k.speed,
      from:[pos.x,pos.y,pos.z],age:0,life:kind==='rocket'?5:2.6,hops:0,power:1,...more});
    flash(pos,way,k.flash*(more.flash??1));
    if(kind==='cannon' || kind==='main'){
      const big = kind==='main';
      for(let i=0;i<(big?26:4);i++){
        const s = (big?26:9)*rng(), a = rng()*6.283, r = (big?3.4:.8)*rng();
        smoke(pos.x+way.x*.3,pos.y+way.y*.3,pos.z+way.z*.3,way.x*s+Math.cos(a)*r,way.y*s+Math.sin(a)*r,way.z*s+Math.sin(a+1)*r,
          big?.5:.16,big?1.9:.75,big?1.6+1.5*rng():.7+.5*rng(),big&&i<9?.85*rng():0,big?.5:.3);
      }
      // The blast sweeps the snow off whatever lies below.
      const low = ground(pos.x,pos.z);
      if(big && pos.y-low<4.5) for(let i=0;i<30;i++){
        const a = rng()*6.283, r = 1+2.5*rng(), s = 5+13*rng(), x = pos.x+Math.cos(a)*r, z = pos.z+Math.sin(a)*r;
        puff(x,ground(x,z)+.1,z,Math.cos(a)*s,.6+1.8*rng(),Math.sin(a)*s,.35,1.5,.6+.8*rng(),.34,0,.8);
      }
    }
  }
  function eject(pos,right,up){
    if(brass.length<shell.instanceMatrix.count) brass.push({p:pos.clone(),v:right.clone().multiplyScalar(2.1+rng()).addScaledVector(up,1.7+rng()),a:rng()*6,s:14+20*rng(),age:0,down:false});
  }

  // Off hard ground and plate some go on, tumbling, slower, upwards.
  function glance(r,at,n,keep){
    v.set(r.vx,r.vy,r.vz);
    const speed = v.length(), into = -v.dot(n)/speed;
    if(!r.lit || r.hops>1 || into>.62 || rng()>keep*(1.35-into)) return false;
    v.addScaledVector(n,(1.25+.5*rng())*into*speed).normalize();
    v.x += (rng()-.5)*.42; v.y += .06+rng()*.34; v.z += (rng()-.5)*.42;
    v.normalize().multiplyScalar(speed*(.16+.2*rng()));
    r.x=at.x+n.x*.15; r.y=at.y+n.y*.15; r.z=at.z+n.z*.15;
    r.from=[r.x,r.y,r.z];
    r.vx=v.x; r.vy=v.y; r.vz=v.z; r.hops++; r.power*=.7; r.life=r.age+.7+1.7*rng();
    return true;
  }

  const here = {x:0,y:0,z:0}, next = {x:0,y:0,z:0}, normal = new T.Vector3();
  // `meet(round, a, b)` answers {t, unit, n} for the first thing in the way, or null.
  // `struck(round, at, contact, bounced)` tells what came of it.
  function update(dt,camera,thermal,meet,struck){
    eye.copy(camera.position);
    uniforms.heat.value = +thermal;
    uniforms.pixel.value = Math.tan(camera.fov*Math.PI/360)/540;
    lamp.intensity *= Math.exp(-38*dt);
    if(lamp.intensity<.5) lamp.intensity = 0;
    let n = 0;
    const {head,tail,tint} = lines.at;
    for(let i=rounds.length-1;i>=0;i--){
      const r = rounds[i], k = KIND[r.kind];
      let left = dt, gone = false;
      r.age += dt;
      if(r.kind==='rocket'){
        // Out of the tube slowly, then the motor; it never flies quite straight.
        const s = Math.hypot(r.vx,r.vy,r.vz), push = r.age>.12 && r.age<.75 ? 260*dt : 0;
        const f = (s+push)/s, wob = 5*Math.min(1,r.age*2)*dt;
        r.vx = r.vx*f+wob*Math.sin(r.age*23); r.vy = r.vy*f+wob*Math.cos(r.age*19)+4*dt; r.vz *= f;
        for(let d=0;d<s*dt;d+=.55) smoke(r.x+r.vx*d/s,r.y+r.vy*d/s,r.z+r.vz*d/s,(rng()-.5)*1.4,.4+rng()*.6,(rng()-.5)*1.4,.24,.70,1.5+1.5*rng(),.42,.46);
      } else {
        const slow = Math.exp(-k.drag*(r.hops?1.6:1)*dt);
        r.vx*=slow; r.vy*=slow; r.vz*=slow;
      }
      r.vy -= 9.8*dt;
      here.x=r.x; here.y=r.y; here.z=r.z;
      next.x=r.x+r.vx*left; next.y=r.y+r.vy*left; next.z=r.z+r.vz*left;
      const hit = dt ? meet(r,here,next) : null;
      if(hit){
        const at = v.set(r.x+(next.x-r.x)*hit.t,r.y+(next.y-r.y)*hit.t,r.z+(next.z-r.z)*hit.t).clone();
        if(!hit.unit){
          normal.set(ground(at.x-.6,at.z)-ground(at.x+.6,at.z),1.2,ground(at.x,at.z-.6)-ground(at.x,at.z+.6)).normalize();
          at.y = ground(at.x,at.z);
          kick(at,k.snow*(.7+.6*rng())*(r.hops?.5:1),r.kind==='cannon'?.5:.08);
        } else normal.copy(hit.n || w.set(-r.vx,-r.vy,-r.vz).normalize());
        r.x=at.x; r.y=at.y; r.z=at.z;
        gone = !glance(r,at,normal,hit.unit?Math.min(.75,k.bounce*2):k.bounce);
        struck(r,at,hit,!gone);
      } else { r.x=next.x; r.y=next.y; r.z=next.z; }
      if(r.age>r.life) gone = true;
      if(r.lit && n<lines.most){
        const s = Math.hypot(r.vx,r.vy,r.vz)||1, fresh = Math.hypot(r.x-r.from[0],r.y-r.from[1],r.z-r.from[2]);
        const long = Math.min(fresh,Math.max(.5,s*(r.kind==='rocket'?.008:r.hops?.045:.034)));
        const fade = Math.min(1,(r.life-r.age)*2.5)*r.power*(r.hops?.65+.35*Math.sin(r.age*71+i):1);
        head.setXYZ(n,r.x,r.y,r.z);
        tail.setXYZ(n,r.x-r.vx/s*long,r.y-r.vy/s*long,r.z-r.vz/s*long);
        const c = k.light*Math.max(0,fade);
        // Red burns on the ridge, green in the column.
        if(r.kind==='main'||r.kind==='rocket') tint.setXYZW(n,c,c*.62,c*.3,k.wide);
        else if(r.side) tint.setXYZW(n,c*.42,c,c*.40,k.wide);
        else tint.setXYZW(n,c,c*.36,c*.12,k.wide);
        n++;
      }
      if(gone){ rounds[i]=rounds[rounds.length-1]; rounds.pop(); }
    }
    lines.show(n);

    n = 0;
    for(let i=flashes.length-1;i>=0;i--){
      const f = flashes[i];
      // Seen at least once, however short.
      if(f.age>f.life){ flashes.splice(i,1); continue; }
      if(n<fires.most){
        const u = f.age/f.life;
        fires.at.at0.setXYZ(n,f.x,f.y,f.z); fires.at.way.setXYZ(n,f.dx,f.dy,f.dz);
        fires.at.form.setXYZ(n++,f.size*(.8+.45*u),f.seed,f.power*(1-u*.75));
      }
      f.age += dt;
    }
    fires.show(n);

    for(let i=puffs.length-1;i>=0;i--){
      const p = puffs[i];
      if((p.age+=dt)>p.life){ puffs[i]=puffs[puffs.length-1]; puffs.pop(); continue; }
      const hold = Math.exp(-2.6*dt);
      p.vx = -3.4+(p.vx+3.4)*hold; p.vz *= hold; p.vy = p.vy*Math.exp(-1.1*dt)-p.fall*dt;
      p.x+=p.vx*dt; p.z+=p.vz*dt; p.y=Math.max(p.y+p.vy*dt,ground(p.x,p.z)+.03);
      p.away = (p.x-eye.x)**2+(p.y-eye.y)**2+(p.z-eye.z)**2;
    }
    puffs.sort((a,b)=>b.away-a.away);
    puffs.forEach((p,i)=>{
      const u = p.age/p.life;
      spray.at.where.setXYZW(i,p.x,p.y,p.z,p.size+p.grow*Math.sqrt(p.age));
      // One right at the lens would be a white sheet.
      spray.at.look.setXYZW(i,p.thick*(1-u)**1.4*Math.min(1,p.away*.6),p.dark,p.seed,u);
    });
    spray.show(puffs.length);

    shell.count = 0;
    for(let i=brass.length-1;i>=0;i--){
      const b = brass[i]; b.age += dt;
      if(b.age>5){ brass.splice(i,1); continue; }
      if(!b.down){
        b.v.y -= 9.8*dt; b.p.addScaledVector(b.v,dt); b.a += b.s*dt;
        const low = ground(b.p.x,b.p.z);
        if(b.p.y<low){ b.p.y = low-.004; b.down = true; }
      }
      holder.position.copy(b.p); holder.rotation.set(b.a,b.s,b.a*.4); holder.scale.setScalar(.05); holder.updateMatrix();
      shell.setMatrixAt(shell.count++,holder.matrix);
    }
    shell.instanceMatrix.needsUpdate = true;
  }
  return {shoot,flash,kick,eject,update,rounds,puffs,flashes,lamp};
};
