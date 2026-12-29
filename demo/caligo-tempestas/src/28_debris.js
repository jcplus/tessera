// What a blast throws and leaves: burning pieces that draw smoke behind them,
// the skin of pressed air, burnt snow, and turrets lifted off their rings.
// `veil` greys what is far off, `wind` carries the smoke along x, `cold` is the
// smoke itself: in its own shade and in the light. `soft`: it thins out where it meets the ground.
REGISTRY.debris = function(T,scene,ground,field,scorch=()=>{},{veil=.6,wind=-5,cold=[[.10,.10,.105],[.36,.365,.38]],tones=[],soft=false}={}){
  const most=2200, vec=c=>`vec3(${c.map(v=>v.toFixed(4))})`;
  const quad=new T.InstancedBufferGeometry();
  quad.setAttribute('position',new T.Float32BufferAttribute([-1,-1,0,1,-1,0,1,1,0,-1,1,0],3));
  quad.setIndex([0,1,2,0,2,3]);
  const where=new T.InstancedBufferAttribute(new Float32Array(most*4),4), look=new T.InstancedBufferAttribute(new Float32Array(most*4),4);
  where.setUsage(T.DynamicDrawUsage); look.setUsage(T.DynamicDrawUsage);
  quad.setAttribute('where',where); quad.setAttribute('look',look);
  const heat={value:0};
  const smoke=new T.Mesh(quad,new T.ShaderMaterial({
    uniforms:{field:{value:field},heat,veil:{value:veil}},transparent:true,depthWrite:false,
    vertexShader:`attribute vec4 where,look; varying vec2 at; varying vec3 kind; varying float far,over;
      void main(){
        at=position.xy; kind=look.xyz; over=${soft?'(where.y+position.y*where.w*viewMatrix[1][1]-look.w)/(.12+.38*where.w)':'1.'};
        vec4 q=viewMatrix*vec4(where.xyz,1.); far=-q.z;
        q.xy+=position.xy*where.w;
        gl_Position=projectionMatrix*q;
      }`,
    // look: how hot, how thick, which grain.
    fragmentShader:`precision highp sampler3D; uniform sampler3D field; uniform float heat,veil;
      varying vec2 at; varying vec3 kind; varying float far,over;
      void main(){
        float r=dot(at,at); if(r>1.) discard;
        vec4 n=textureLod(field,vec3(at*.05+kind.z,kind.z*3.),0.), m=textureLod(field,vec3(at*.13+n.rg*.03,kind.z*5.),0.);
        float body=smoothstep(0.,.75,1.-r+.75*(n.r-.5)+.5*(m.g-.5));
        float a=body*kind.y*smoothstep(0.,1.,over); if(a<.01) discard;
        float lit=clamp(.5+.38*at.y+.6*(n.b-.5),0.,1.);
        vec3 shade=${vec(cold[0])},sunlit=${vec(cold[1])};${tones.map((t,i)=>`if(kind.z>=${i+1}.){shade=${vec(t[0])};sunlit=${vec(t[1])};}`).join('')}
        vec3 c=mix(shade,sunlit,lit);
        c=mix(c,mix(vec3(1.5,.42,.07),vec3(3.4,2.3,1.1),smoothstep(.45,1.,kind.x)),smoothstep(.12,.6,kind.x+.35*(m.r-.5)));
        c=mix(c,vec3(.57,.59,.63),veil*smoothstep(20.,190.,far)*(1.-kind.x));
        if(heat>.5) c=vec3(.42+kind.x);
        gl_FragColor=vec4(c,a);
      }`}));
  smoke.name='trailing_smoke'; smoke.frustumCulled=false; smoke.renderOrder=5; scene.add(smoke);
  quad.instanceCount=0;
  const puffs=[], chunks=[], fronts=[], thrown=[];
  const rng=makeRng(4711);

  // `more`: which of the tones, how it falls (m/s2), how fast it gives way to the wind, and to what wind.
  function puff(x,y,z,vx,vy,vz,size,grow,life,hot,thick,{tone=0,fall=0,drag=.6,blown=wind}={}){
    if(puffs.length<most) puffs.push({x,y,z,vx,vy,vz,size,grow,life,hot,thick,fall,drag,blown,age:0,seed:tone+.999*rng()});
  }
  function launch(pos,scale,count){
    for(let i=0;i<count;i++){
      const a=rng()*6.283, up=.55+.85*rng(), v=(5+21*rng()**1.6)*Math.sqrt(scale);
      chunks.push({x:pos.x,y:pos.y+1.2,z:pos.z,vx:Math.cos(a)*Math.cos(up)*v,vy:Math.sin(up)*v,vz:Math.sin(a)*Math.cos(up)*v,
        size:(.15+.16*rng()**2)*Math.sqrt(scale),age:0,life:.9+3.1*rng(),step:0});
    }
  }
  const dome=new T.SphereGeometry(1,40,20);
  function front(pos,scale){
    const mesh=new T.Mesh(dome,new T.ShaderMaterial({uniforms:{power:{value:1}},transparent:true,depthWrite:false,side:T.DoubleSide,blending:T.AdditiveBlending,
      vertexShader:'varying vec3 n,v;void main(){vec4 p=modelMatrix*vec4(position,1.);n=normalize(position);v=normalize(cameraPosition-p.xyz);gl_Position=projectionMatrix*viewMatrix*p;}',
      fragmentShader:'uniform float power;varying vec3 n,v;void main(){float e=1.-abs(dot(normalize(n),normalize(v)));gl_FragColor=vec4(vec3(.8,.87,1.)*pow(e,5.)*power,1.);}'}));
    mesh.position.copy(pos); mesh.renderOrder=7; mesh.name='pressure_front';
    scene.add(mesh); fronts.push({mesh,age:0,scale});
  }
  function blast(pos,scale,bare=false){
    launch(pos,scale,Math.min(34,Math.round(5+7*scale)));
    if(scale>1.4) front(pos,scale);
    if(!bare && scale>=1.4) scorch(pos,2.6+2.9*scale);
  }
  // Lifts one part off a vehicle and lets it come down where it will.
  function toss(part,speed,landed){
    scene.attach(part);
    const a=rng()*6.283, side=1.6+1.6*rng();
    thrown.push({part,v:new T.Vector3(Math.cos(a)*side,speed,Math.sin(a)*side),axis:new T.Vector3(rng()-.5,.35*(rng()-.5),rng()-.5).normalize(),
      spin:2.4+2*rng(),age:0,landed});
  }
  const eyeAt=new T.Vector3();
  function update(dt,thermal,camera){
    heat.value=+thermal;
    for(let i=fronts.length-1;i>=0;i--){
      const f=fronts[i], life=.12+.05*f.scale; f.age+=dt;
      if(f.age>life){scene.remove(f.mesh); fronts.splice(i,1); continue;}
      f.mesh.scale.setScalar(2+85*f.age); f.mesh.visible=!thermal;
      f.mesh.material.uniforms.power.value=.24*(1-f.age/life)**1.5;
    }
    for(let i=thrown.length-1;i>=0;i--){
      const o=thrown[i], p=o.part.position; o.age+=dt;
      o.v.y-=9.8*dt; p.addScaledVector(o.v,dt); o.part.rotateOnWorldAxis(o.axis,o.spin*dt);
      if(dt) puff(p.x,p.y,p.z,-1,1,0,.7,1.1,1.5,.9,.5);
      const low=ground(p.x,p.z)+.25;
      if(p.y<low && o.v.y<0){p.y=low; thrown.splice(i,1); o.landed?.(p);}
    }
    for(let i=chunks.length-1;i>=0;i--){
      const c=chunks[i]; c.age+=dt; c.vy-=9.8*dt; c.vx*=1-.12*dt; c.vz*=1-.12*dt;
      c.x+=c.vx*dt; c.y+=c.vy*dt; c.z+=c.vz*dt; c.step+=dt;
      const hot=Math.max(0,1-c.age/c.life);
      // Close enough together to run into one line.
      const gap=Math.min(.05,Math.max(.012,c.size*1.1/Math.hypot(c.vx,c.vy,c.vz)));
      while(c.step>gap){
        c.step-=gap;
        puff(c.x-c.vx*c.step,c.y-c.vy*c.step,c.z-c.vz*c.step,-1.2+c.vx*.06,.5,c.vz*.06,c.size*(.8+.5*rng()),.42,.6+1.2*hot,hot*(.7+.5*rng()),.42*(.25+.75*hot)*(.5+.8*rng()));
      }
      if(c.age>c.life || c.y<ground(c.x,c.z)) chunks.splice(i,1);
    }
    for(let i=puffs.length-1;i>=0;i--){
      const p=puffs[i]; p.age+=dt;
      if(p.age>p.life){puffs[i]=puffs[puffs.length-1]; puffs.pop(); continue;}
      {const k=1-Math.exp(-p.drag*dt); p.vx+=(p.blown-p.vx)*k; if(p.drag>.6){p.vy-=p.vy*k*.6; p.vz-=p.vz*k;}} if(p.fall){p.vy-=p.fall*dt; if(p.y<ground(p.x,p.z)+.1 && p.vy<0){p.vy=0; p.fall=0; p.vx*=.4; p.vz*=.4;}} p.x+=p.vx*dt; p.y+=p.vy*dt; p.z+=p.vz*dt;
      if(soft && (p.low===undefined || ++p.turn%9===0)){p.turn??=(p.seed*97|0)%9; p.low=ground(p.x,p.z);}
      p.away=eyeAt.set(p.x,p.y,p.z).distanceToSquared(camera.position);
    }
    puffs.sort((a,b)=>b.away-a.away);
    // `most_seen`: however many hang in the air, together they hide no more than so many would.
    const thin=Math.min(1,all.most_seen/Math.max(1,puffs.length));
    puffs.forEach((p,i)=>{
      const u=p.age/p.life;
      where.setXYZW(i,p.x,p.y,p.z,p.size+p.grow*Math.sqrt(p.age));
      look.setXYZW(i,Math.max(0,p.hot*(1-p.age*5.5)),p.thick*thin*(1-u)*(1-u*.4),p.seed,p.low||0);
    });
    quad.instanceCount=puffs.length; smoke.visible=puffs.length>0;
    where.needsUpdate=look.needsUpdate=true;
  }
  const all={blast,front,toss,launch,puff,update,puffs,chunks,thrown,fronts,most_seen:Infinity};
  return all;
};
