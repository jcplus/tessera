// A shell that buries itself before it goes off: dark jets of earth fan out of
// the snow, clods outrun the dust, a white bank rolls outwards along the ground
// and what was thrown up sifts down for many seconds.
REGISTRY.shellfall = function(T,scene,ground,field,mark=()=>{}){
  const most = 1800, rng = makeRng(6173), puffs = [], clods = [], heat = {value:0};
  const g = new T.InstancedBufferGeometry();
  g.setAttribute('position',new T.Float32BufferAttribute([-1,-1,0,1,-1,0,1,1,0,-1,1,0],3)); g.setIndex([0,1,2,0,2,3]);
  const put = (name,n)=>{ const a = new T.InstancedBufferAttribute(new Float32Array(most*n),n); a.setUsage(T.DynamicDrawUsage); g.setAttribute(name,a); return a; };
  const where = put('where',4), look = put('look',4), lie = put('lie',2);
  g.instanceCount = 0;
  const dust = new T.Mesh(g,new T.ShaderMaterial({uniforms:{field:{value:field},heat},transparent:true,depthWrite:false,
    // look: thickness, how much earth, how much blood, grain. lie: ground, stretch.
    vertexShader:`attribute vec4 where,look; attribute vec2 lie; varying vec2 at; varying vec4 kind; varying float over,far;
      void main(){ at=position.xy; kind=look; vec4 q=viewMatrix*vec4(where.xyz,1.); far=-q.z;
        q.xy+=position.xy*where.w*vec2(1.,lie.y); over=(inverse(viewMatrix)*q).y-lie.x; gl_Position=projectionMatrix*q; }`,
    fragmentShader:`precision highp sampler3D; uniform sampler3D field; uniform float heat; varying vec2 at; varying vec4 kind; varying float over,far;
      void main(){
        float r=dot(at,at); if(r>1.) discard;
        vec4 n=textureLod(field,vec3(at*.045+kind.w,kind.w*3.),0.), m=textureLod(field,vec3(at*.14+n.rg*.035,kind.w*5.),0.);
        float a=smoothstep(.02,.72,1.-r+.95*(n.r-.5)+.75*(m.g-.5))*kind.x;
        // Nothing is cut off by the ground, nor by the eye passing through.
        a*=smoothstep(-.15,.7,over)*smoothstep(.5,3.5,far); if(a<.008) discard;
        float lit=clamp(.46+.36*at.y+.75*(n.b-.5)+.35*(m.r-.5),0.,1.);
        vec3 snow=mix(vec3(.47,.495,.545),vec3(.84,.86,.89),lit), soil=mix(vec3(.045,.036,.030),vec3(.215,.180,.150),lit);
        vec3 c=mix(snow,soil,smoothstep(.18,.82,kind.y+.45*(m.b-.5)));
        c=mix(c,mix(vec3(.10,.008,.007),vec3(.42,.075,.065),lit),kind.z);
        c=mix(c,vec3(.57,.60,.65),.55*smoothstep(25.,190.,far));
        if(heat>.5) c=vec3(.40+.2*kind.y);
        gl_FragColor=vec4(c,a);
      }`}));
  dust.name = 'shell_dust'; dust.frustumCulled = false; dust.renderOrder = 6; scene.add(dust);
  const lump = new T.IcosahedronGeometry(1,1), lp = lump.attributes.position;
  for(let i=0;i<lp.count;i++){ const x=lp.getX(i),y=lp.getY(i),z=lp.getZ(i),k=.74+.30*Math.sin(x*4.1+z*2.7)*Math.cos(y*3.3)+.14*Math.sin(z*8.+x*6.); lp.setXYZ(i,x*k*1.2,y*k*.85,z*k); }
  lump.computeVertexNormals();
  const soil = new T.InstancedMesh(lump,new T.MeshStandardMaterial({color:0xffffff,roughness:.96}),900);
  soil.count = 0; soil.frustumCulled = false; soil.castShadow = true; soil.name = 'thrown_clods';
  const tone = new T.Color(); soil.setColorAt(0,tone); scene.add(soil);
  const holder = new T.Object3D();

  function puff(o){ if(puffs.length<most) puffs.push(Object.assign({age:0,delay:0,drag:1.6,fall:4,grow:1,earth:0,blood:0,tall:1,seed:rng()},o)); }
  function burst(pos,scale,wet=0){
    const y = ground(pos.x,pos.z), k = Math.sqrt(scale);
    // The fan: narrow jets, steep in the middle, leaning out at the edge.
    const jets = Math.round(19+6*scale);
    for(let j=0;j<jets;j++){
      const a = 6.283*(j+rng())/jets, lean = .10+.62*rng()**1.3, v = (17+27*rng()**1.4)*k*(1-.35*lean), white = rng()<.24, red = rng()<wet*.16;
      const n = Math.round(10+4*rng());
      for(let i=0;i<n;i++){
        const u = (i+1)/n, s = v*(.16+.84*u);
        puff({x:pos.x+Math.cos(a)*.5*scale,y:y-.2,z:pos.z+Math.sin(a)*.5*scale,vx:Math.cos(a)*Math.sin(lean)*s*1.2,vy:Math.cos(lean)*s,vz:Math.sin(a)*Math.sin(lean)*s*1.2,
          size:(.20+.40*(1-u))*k,grow:(.55+.75*rng())*k,life:2.0+2.6*rng()*(1.2-.6*u),thick:.92-.30*u,earth:white?.12+.3*rng():1.05-.2*u*rng(),drag:1.75,fall:5.4,tall:1.35,blood:red?.6*(1-.6*u):0});
      }
    }
    // The heart of it stands a moment longer.
    for(let i=0;i<16*scale;i++) puff({x:pos.x+(rng()-.5)*2*scale,y:y+rng()*scale,z:pos.z+(rng()-.5)*2*scale,vx:(rng()-.5)*5,vy:(4+13*rng())*k,vz:(rng()-.5)*5,size:.8*k,grow:1.5*k,life:2.6+2.4*rng(),thick:.62,earth:.35+.6*rng(),drag:1.5,fall:2.6});
    // The bank along the ground, and the powder it leaves hanging.
    const round = Math.round(26+9*scale);
    for(let i=0;i<round;i++){
      const a = 6.283*(i+rng())/round, v = (9+10*rng())*k;
      puff({x:pos.x+Math.cos(a)*scale,y:y+.3,z:pos.z+Math.sin(a)*scale,vx:Math.cos(a)*v,vy:.6+2.1*rng(),vz:Math.sin(a)*v,size:.40*k,grow:(1.15+.8*rng())*k,life:4.5+4.5*rng(),thick:wet?.20:.40,earth:.10*rng(),drag:1.45,fall:.25,delay:.10+.22*rng(),low:true});
    }
    for(let i=0;i<14*scale;i++){ const a = rng()*6.283, r = 3.6*k*Math.sqrt(rng()); puff({x:pos.x+Math.cos(a)*r,y:y+(2+7*rng())*k,z:pos.z+Math.sin(a)*r,vx:Math.cos(a),vy:1.4,vz:Math.sin(a),size:1.3*k,grow:1.15*k,life:6+5*rng(),thick:.26,drag:.8,fall:.75,tall:1.5,delay:.5+.9*rng(),earth:.12*rng()}); }
    for(let i=0;i<58*scale && clods.length<soil.instanceMatrix.count;i++){
      const a = rng()*6.283, lean = .08+.85*rng(), v = (8+19*rng()**1.2)*k, ice = rng()<.38;
      clods.push({x:pos.x+Math.cos(a)*.6,y:y+.2,z:pos.z+Math.sin(a)*.6,vx:Math.cos(a)*Math.sin(lean)*v,vy:Math.cos(lean)*v,vz:Math.sin(a)*Math.sin(lean)*v,
        size:(.035+.20*rng()**3)*k,spin:(rng()-.5)*16,turn:rng()*6,ice,down:0});
    }
  }
  // Blood carried up with the snow round one who stood too near.
  function redden(at,push,scale=1){
    for(let i=0;i<30*scale;i++){ const a = rng()*6.283, s = rng()*4.5; puff({x:at.x+(rng()-.5)*.5,y:at.y+(rng()-.4)*.8,z:at.z+(rng()-.5)*.5,vx:push.x*(.6+rng())+Math.cos(a)*s,vy:2.5+9*rng(),vz:push.z*(.6+rng())+Math.sin(a)*s,
      size:.16+.18*rng(),grow:.42+.35*rng(),life:1.1+1.7*rng(),thick:.62,blood:.8+.2*rng(),earth:0,drag:2.2,fall:5,tall:1.2}); }
  }
  function update(dt,thermal,camera){
    heat.value = +thermal; const eye = camera.position;
    for(let i=puffs.length-1;i>=0;i--){
      const p = puffs[i];
      if(p.delay>0){ p.delay -= dt; p.away = -1; continue; }
      if((p.age+=dt)>p.life){ puffs[i] = puffs.at(-1); puffs.pop(); continue; }
      const k = Math.exp(-p.drag*dt); p.vx = -1.5+(p.vx+1.5)*k; p.vz *= k; p.vy = p.vy*k-p.fall*dt*(p.vy>-2.2?1:0);
      p.x += p.vx*dt; p.y += p.vy*dt; p.z += p.vz*dt; p.base = ground(p.x,p.z);
      if(p.low || p.y<p.base+.2) p.y = Math.max(p.y,p.base+.2);
      p.away = (p.x-eye.x)**2+(p.y-eye.y)**2+(p.z-eye.z)**2;
    }
    puffs.sort((a,b)=>b.away-a.away);
    let n = 0;
    for(const p of puffs){
      if(p.away<0) continue;
      const u = p.age/p.life, size = p.size+p.grow*Math.sqrt(p.age)*1.15;
      where.setXYZW(n,p.x,p.y+size*.35,p.z,size);
      look.setXYZW(n,p.thick*(1-u)**1.25*Math.min(1,p.age*(p.low?7:30)+.1),p.earth*(1-.40*u),p.blood*(1-.35*u),p.seed); lie.setXY(n++,p.base,p.tall);
    }
    g.instanceCount = n; dust.visible = n>0; if(n) where.needsUpdate = look.needsUpdate = lie.needsUpdate = true;
    for(let i=clods.length-1;i>=0;i--){
      const c = clods[i];
      // Most stay where they fell; the oldest make room.
      if(c.down){ if(clods.length>640 && i<clods.length-640){ clods.splice(i,1); } continue; }
      c.vy -= 9.8*dt; c.vx *= 1-.10*dt; c.vz *= 1-.10*dt; c.x += c.vx*dt; c.y += c.vy*dt; c.z += c.vz*dt; c.turn += c.spin*dt;
      const low = ground(c.x,c.z)+c.size*.25;
      if(c.y<low && c.vy<0){ c.y = low; c.down = 1; if(c.size>.05) mark(c.x,c.z,c.size); }
    }
    soil.count = clods.length;
    clods.forEach((c,i)=>{ holder.position.set(c.x,c.y,c.z); holder.rotation.set(c.turn,c.turn*.7,c.turn*.4); holder.scale.setScalar(c.size); holder.updateMatrix(); soil.setMatrixAt(i,holder.matrix);
      if(c.ice) tone.setRGB(.62,.66,.73); else tone.setRGB(.060,.045,.034); soil.setColorAt(i,tone); });
    if(clods.length) soil.instanceMatrix.needsUpdate = soil.instanceColor.needsUpdate = true;
  }
  return {burst,redden,update,puffs,clods,dust,soil};
};
