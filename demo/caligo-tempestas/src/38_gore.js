// What a round or a blast does to a body: drops that fly and fall, a red mist
// that hangs a moment, lumps, wounds that go on running, and the snow that
// takes it all in.
REGISTRY.gore = function(T,scene,ground,traces){
  const rng = makeRng(8128), V = (x=0,y=0,z=0)=>new T.Vector3(x,y,z);
  const drops = [], mists = [], lumps = [], running = [], pools = [], heat = {value:0}, pixel = {value:.001};
  const quad = (most,sizes)=>{
    const g = new T.InstancedBufferGeometry(), at = {};
    g.setAttribute('position',new T.Float32BufferAttribute([-1,-1,0,1,-1,0,1,1,0,-1,1,0],3)); g.setIndex([0,1,2,0,2,3]);
    for(const [k,n] of Object.entries(sizes)){ at[k] = new T.InstancedBufferAttribute(new Float32Array(most*n),n); at[k].setUsage(T.DynamicDrawUsage); g.setAttribute(k,at[k]); }
    g.instanceCount = 0; return {g,at,most};
  };
  const add = (set,material,name,order)=>{ const m = new T.Mesh(set.g,material); m.name = name; m.frustumCulled = false; m.renderOrder = order; scene.add(m); return m; };
  const wet = quad(1600,{head:3,tail:4});
  add(wet,new T.ShaderMaterial({uniforms:{heat,pixel},transparent:true,depthWrite:false,side:T.DoubleSide,
    vertexShader:`attribute vec3 head; attribute vec4 tail; uniform float pixel; varying vec2 at; varying float slim;
      void main(){ vec4 a=viewMatrix*vec4(tail.xyz,1.),b=viewMatrix*vec4(head,1.); vec2 w=b.xy-a.xy; float l=length(w); w=l>1e-4?w/l:vec2(0.,1.);
        float least=-b.z*pixel*1.2, r=max(tail.w,least); slim=min(1.,tail.w/least+.15);
        vec4 p=mix(a,b,position.x*.5+.5); p.xy+=w*position.x*r+vec2(-w.y,w.x)*position.y*r; at=position.xy; gl_Position=projectionMatrix*p; }`,
    fragmentShader:`uniform float heat; varying vec2 at; varying float slim; void main(){ float r=max(abs(at.x)*abs(at.x)*abs(at.x),0.)+at.y*at.y; if(r>1.) discard;
      vec3 c=mix(vec3(.17,.006,.005),vec3(.46,.028,.020),clamp(.5+.6*at.y,0.,1.)); gl_FragColor=vec4(heat>.5?vec3(.8):c,(1.-r*r)*.95*slim); }`}),'blood_drops',6);
  const fog = quad(420,{where:4,look:2});
  add(fog,new T.ShaderMaterial({uniforms:{heat,field:{value:REGISTRY.weatherMap}},transparent:true,depthWrite:false,
    vertexShader:`attribute vec4 where; attribute vec2 look; varying vec2 at; varying vec2 kind; void main(){ at=position.xy; kind=look; vec4 q=viewMatrix*vec4(where.xyz,1.); q.xy+=position.xy*where.w; gl_Position=projectionMatrix*q; }`,
    fragmentShader:`uniform sampler2D field; uniform float heat; varying vec2 at; varying vec2 kind; void main(){ float r=dot(at,at); if(r>1.) discard;
      vec4 n=texture2D(field,at*.19+kind.y), m=texture2D(field,at*.47+kind.y*3.); float a=smoothstep(.15,.95,1.-r+1.1*(n.r-.5)+.7*(m.g-.5))*kind.x; if(a<.01) discard;
      gl_FragColor=vec4(heat>.5?vec3(.62):mix(vec3(.13,.008,.007),vec3(.36,.05,.045),n.g),a); }`}),'blood_mist',6);
  // Lumps: a few uneven shapes in one draw.
  const shape = new T.IcosahedronGeometry(1,2), sp = shape.attributes.position;
  for(let i=0;i<sp.count;i++){ const x=sp.getX(i),y=sp.getY(i),z=sp.getZ(i),k=.72+.34*Math.sin(x*3.1+y*2.3)*Math.sin(z*2.9-y*1.7)+.13*Math.sin(x*9.+z*7.); sp.setXYZ(i,x*k*1.35,y*k*.8,z*k); }
  shape.computeVertexNormals();
  const flesh = new T.MeshStandardMaterial({color:0x4a0b09,roughness:.38,metalness:0});
  const bits = new T.InstancedMesh(shape,flesh,520); bits.count = 0; bits.frustumCulled = false; bits.castShadow = true; bits.name = 'torn_flesh'; scene.add(bits);
  const holder = new T.Object3D();

  function drop(p,v,size){ if(drops.length<wet.most) drops.push({x:p.x,y:p.y,z:p.z,vx:v.x,vy:v.y,vz:v.z,size}); }
  const air = {thin:1};  // how much of the mist shows
  function mist(p,v,size,life,thick){ if(mists.length<fog.most) mists.push({x:p.x,y:p.y,z:p.z,vx:v.x,vy:v.y,vz:v.z,size,life,thick:thick*air.thin,age:0,seed:rng()*7}); }
  const u = V(), w = V();
  // `way`: where the round was going; most leaves with it, some comes back.
  function hit(at,way,power=1){
    for(let i=0;i<24*power;i++){
      const back = rng()<.25, s = (1.2+7*rng()**1.7)*(back?-.45:1)*Math.sqrt(power);
      drop(at,u.set(way.x*s+(rng()-.5)*2.4,way.y*s+(rng()-.25)*2.6,way.z*s+(rng()-.5)*2.4),.005+.014*rng()**2);
    }
    for(let i=0;i<3+2*power;i++) mist(u.copy(at).addScaledVector(way,.1+.25*rng()),w.copy(way).multiplyScalar(.8+1.8*rng()).add({x:(rng()-.5)*.8,y:.2+.5*rng(),z:(rng()-.5)*.8}),.09+.07*rng(),.35+.35*rng(),.62);
  }
  // Torn apart.
  function burst(at,push,scale=1){
    for(let i=0;i<260*scale;i++){
      const a = rng()*6.283, up = rng(), s = (2+13*rng()**1.5)*Math.sqrt(scale);
      drop(u.copy(at).add({x:(rng()-.5)*.5,y:(rng()-.3)*.8,z:(rng()-.5)*.5}),w.set(push.x*.5+Math.cos(a)*s*(1-up*.6),1.5+up*s,push.z*.5+Math.sin(a)*s*(1-up*.6)),.007+.026*rng()**2);
    }
    // The mist is torn out in tongues, thick at the heart and thin where it is flung.
    for(let i=0;i<20*scale;i++){ const a=rng()*6.283, s=rng()**.6*11, up=.3+5*rng(); mist(u.copy(at).add({x:(rng()-.5)*.5,y:(rng()-.4)*.9,z:(rng()-.5)*.5}),w.set(push.x*.5+Math.cos(a)*s,up,push.z*.5+Math.sin(a)*s),.10+.20*rng()**2,.45+.7*rng(),.30+.34*rng()); }
    for(let i=0;i<26*scale && lumps.length<bits.instanceMatrix.count;i++){
      const a = rng()*6.283, s = 2+9*rng();
      lumps.push({p:at.clone().add({x:(rng()-.5)*.4,y:(rng()-.3)*.6,z:(rng()-.5)*.4}),v:V(push.x*.6+Math.cos(a)*s,2.5+7*rng(),push.z*.6+Math.sin(a)*s),size:.018+(.055+.05*Math.min(1,Math.max(0,scale-1)))*rng()**2,a:rng()*6,s:(rng()-.5)*22,down:false,trail:0});
    }
  }
  // Goes on running from a place on a bone, in beats, weaker and weaker.
  function run(bone,at,way,long=2.6,rate=1){ running.push({bone,at:V(...at),way:V(...way).normalize(),long,rate,age:0,due:0}); }
  // Under one who lies: the snow drinks it and it spreads.
  function pool(x,z,size=1){ pools.push({x,z,size,age:0,step:0,yaw:rng()*6}); }
  // A stump: raw at the end of what is left, and at the end of what is gone.
  function stump(bone,size,at=[0,0,0]){ const m = new T.Mesh(shape,flesh); m.scale.set(size,size*.62,size); m.position.set(...at); m.rotation.y = rng()*6; m.castShadow = true; bone.add(m); }
  function stain(man,bone,size,off=[0,0,0]){
    const list = man.mesh.userData.stains; if(!list) return;
    const own = man.mesh.userData.stains = list.map(v=>v.clone()), r = man.mesh.userData.rest[bone]; if(!r) return;
    const k = own.findIndex(v=>v.w===0); own[k<0?Math.floor(rng()*5):k].set(r.x+off[0],r.y+off[1],r.z+off[2],size);
  }
  let marks = 0;
  function update(dt,camera,thermal){
    heat.value = +thermal; pixel.value = Math.tan(camera.fov*Math.PI/360)/540; marks = 0;
    const hold = Math.exp(-1.1*dt); let n = 0;
    for(let i=running.length-1;i>=0;i--){
      const r = running[i]; r.age += dt; if(r.age>r.long){ running.splice(i,1); continue; }
      if(!dt) continue;
      const beat = .35+.65*Math.max(0,Math.sin(r.age*8.2))**2, fade = 1-r.age/r.long;
      r.due += dt*95*r.rate*beat*fade; if(r.due<1) continue;
      r.bone.updateWorldMatrix(true,false); u.copy(r.at).applyMatrix4(r.bone.matrixWorld); w.copy(r.way).transformDirection(r.bone.matrixWorld);
      while(r.due>=1){ r.due--; const s = (.5+2.4*beat*fade)*(.7+.6*rng()); drop(u,V(w.x*s+(rng()-.5)*.5,w.y*s+.35*fade,w.z*s+(rng()-.5)*.5),.004+.009*rng()); }
    }
    for(let i=drops.length-1;i>=0;i--){
      const d = drops[i]; d.vx *= hold; d.vz *= hold; d.vy = d.vy*hold-9.8*dt; d.x += d.vx*dt; d.y += d.vy*dt; d.z += d.vz*dt;
      const low = ground(d.x,d.z);
      if(d.y<low){ if(marks<14 && (d.size>.012 || rng()<.22)){ marks++; const s = d.size*(3.2+4*rng()); traces.mark('blood',d.x,d.z,Math.atan2(d.vx,d.vz),s,s*(1+.12*Math.hypot(d.vx,d.vz)),.9); } drops[i] = drops.at(-1); drops.pop(); continue; }
      wet.at.head.setXYZ(n,d.x,d.y,d.z); wet.at.tail.setXYZW(n++,d.x-d.vx*.012,d.y-d.vy*.012,d.z-d.vz*.012,d.size);
    }
    wet.g.instanceCount = n; if(n) wet.at.head.needsUpdate = wet.at.tail.needsUpdate = true; n = 0;
    for(let i=mists.length-1;i>=0;i--){
      const m = mists[i]; if((m.age+=dt)>m.life){ mists[i] = mists.at(-1); mists.pop(); continue; }
      const k = Math.exp(-3.4*dt); m.vx = -1.6+(m.vx+1.6)*k; m.vz *= k; m.vy = m.vy*k-.9*dt; m.x += m.vx*dt; m.y += m.vy*dt; m.z += m.vz*dt;
      const t = m.age/m.life; fog.at.where.setXYZW(n,m.x,m.y,m.z,m.size*(1+2.4*Math.sqrt(t))); fog.at.look.setXY(n++,m.thick*(1-t)**1.3,m.seed);
    }
    fog.g.instanceCount = n; if(n) fog.at.where.needsUpdate = fog.at.look.needsUpdate = true;
    bits.count = lumps.length;
    lumps.forEach((l,i)=>{
      if(!l.down){
        l.v.y -= 9.8*dt; l.p.addScaledVector(l.v,dt); l.a += l.s*dt;
        if((l.trail+=dt)>.03){ l.trail = 0; drop(l.p,w.copy(l.v).multiplyScalar(.4),.005+.006*rng()); }
        const low = ground(l.p.x,l.p.z);
        if(l.p.y<low){ l.p.y = low-.01; l.down = true; const s = l.size*(1.6+2*rng()); traces.mark('blood',l.p.x,l.p.z,rng()*6,s,s*1.4,1); traces.mark('boot',l.p.x,l.p.z,rng()*6,l.size*1.2,l.size*1.3,.5); }
      }
      holder.position.copy(l.p); holder.rotation.set(l.a,l.a*.6,l.a*.3); holder.scale.setScalar(l.size); holder.updateMatrix(); bits.setMatrixAt(i,holder.matrix);
    });
    if(lumps.length) bits.instanceMatrix.needsUpdate = true;
    for(let i=pools.length-1;i>=0;i--){
      const p = pools[i]; p.age += dt; const want = Math.floor(6*(1-Math.exp(-p.age/7)));
      if(want>p.step){ p.step = want; const s = p.size*(.10+.052*want); traces.mark('blood',p.x+(rng()-.5)*.08*want*.4,p.z+(rng()-.5)*.08*want*.4,p.yaw+want*1.3,s,s*(1.05+.5*rng()),.95); }
      if(p.age>40) pools.splice(i,1);
    }
  }
  return {air,hit,burst,mist,run,pool,stump,stain,update,drops,lumps,mists,still(){ running.length = pools.length = 0; }};
};
