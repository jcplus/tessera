// The pressure front travels faster than the powder it releases. Each sector
// samples the actual snow bed; the mist and the heavier crust then separate.
REGISTRY.blastSnow=function(T,M,scene,ground,field){
  const chunks=REGISTRY.snowPieces(T,M,2048);
  const transform=new T.Object3D();
  const clouds=[], pieces=[];
  const capacity=384;
  const bounds=new T.BoxGeometry(2,2,2);
  const data=new T.InstancedBufferAttribute(new Float32Array(capacity*4),4);
  bounds.setAttribute('plume',data);
  const uniforms={tex:{value:field},gust:{value:new T.Vector4()},thermal:{value:0}};
  const mat=new T.ShaderMaterial({
    uniforms,side:T.BackSide,transparent:true,depthWrite:false,
    vertexShader:`
      attribute vec4 plume;
      varying vec4 pulse;
      varying vec3 exitPoint,centre,radii;
      void main(){
        pulse=plume;
        centre=instanceMatrix[3].xyz;
        radii=vec3(instanceMatrix[0].x,instanceMatrix[1].y,instanceMatrix[2].z);
        exitPoint=centre+radii*position;
        gl_Position=projectionMatrix*viewMatrix*vec4(exitPoint,1.);
      }`,
    fragmentShader:`
      precision highp sampler3D;
      uniform sampler3D tex;
      uniform mat4 projectionMatrix;
      uniform vec4 gust;
      uniform float thermal;
      varying vec4 pulse;
      varying vec3 exitPoint,centre,radii;
      void main(){
        vec3 ray=normalize(exitPoint-cameraPosition);
        vec3 v=ray/radii, o=(cameraPosition-centre)/radii;
        float vv=dot(v,v);
        float mid=-dot(o,v)/vv;
        vec3 closest=o+mid*v;
        float disc=1.-dot(closest,closest);
        if(disc<=0.) discard;
        float span=sqrt(disc/vv);
        float lo=max(0.,mid-span);
        float ds=(mid+span-lo)/9.;
        if(ds<=0.) discard;
        float depth=0.,lit=0.;
        float age=pulse.x;
        vec3 drift=vec3(age*(1.5+.16*gust.x),-age*1.2,pulse.z);
        for(int i=0;i<9;i++){
          vec3 p=o+v*(lo+(float(i)+.5)*ds);
          vec3 st=p*2.35+drift;
          vec4 n=textureLod(tex,st/64.+pulse.z,0.);
          vec3 curl=vec3(p.y,-p.x,p.z*.3)*(.85+.46*gust.y);
          vec4 f=textureLod(tex,(st*3.4+n.gbr*1.9+curl+drift)/64.+pulse.z,0.);
          float rho=smoothstep(.05,.8,1.-dot(p,p)+1.28*(n.r-.5)+.83*(f.b-.5));
          depth+=rho;
          lit+=rho*(.42*n.b+.3*f.g+.28*p.y);
        }
        float alpha=1.-exp(-depth*.146*pulse.y*sqrt(disc));
        if(alpha<.009) discard;
        vec3 tint=mix(vec3(.69,.74,.82),vec3(1.),smoothstep(-.15,.85,lit/max(.01,depth)));
        tint+=pulse.w*vec3(.27,.105,-.02);
        vec4 clip=projectionMatrix*viewMatrix*vec4(cameraPosition+ray*(lo+ds*.35),1.);
        gl_FragDepth=.5+.5*clip.z/clip.w;
        gl_FragColor=vec4(mix(tint,vec3(.39),thermal),alpha*(1.-.72*thermal));
      }`
  });
  const mist=new T.InstancedMesh(bounds,mat,capacity);
  mist.name='radial_powder_volume';
  mist.renderOrder=6;
  mist.frustumCulled=false;
  // Composite the far arc before the fire, not as a white stripe across it.
  const back=new T.InstancedMesh(bounds.clone(),mat,capacity);
  const rearData=back.geometry.getAttribute('plume');
  back.name='radial_powder_far';
  back.renderOrder=1;
  back.frustumCulled=false;
  back.count=mist.count=chunks.count=0;
  scene.add(back,mist,chunks);
  let seq=0;
  function release(pos,scale,vented=false){
    const y=ground(pos.x,pos.z);
    const energy=(vented?1.62:1)*scale*Math.max(0,1-Math.max(0,pos.y-y-1)/(3.5*scale));
    if(energy<.38) return;
    const rng=makeRng(927+seq++*271);
    const sectors=Math.ceil(14+10*energy);
    const phase=rng()*6.28;
    for(let i=0;i<sectors;i++){
      const a=phase+6.283*(i+rng()*.76)/sectors;
      const x=Math.cos(a), z=Math.sin(a);
      const kick=.72+.53*rng();
      const start=(.65+rng()*1.65)*energy;
      const born=start/(24+7*energy);
      const reach=energy*(3.8+2.6*rng())*kick;
      const speed=energy*3.2*kick;
      if(clouds.length<capacity) clouds.push({
        ox:pos.x,oz:pos.z,x,z,age:-born,start,reach,energy,
        life:1.34+rng()*1.18,seed:rng(),lift:(.18+.76*rng())*kick*(vented?1.75:1)
      });
      for(let j=0;j<5+energy*2 && pieces.length<chunks.instanceMatrix.count;j++){
        const angle=a+.26*(rng()-.5);
        const s=start*(.6+rng()*.85);
        const px=pos.x+Math.cos(angle)*s,pz=pos.z+Math.sin(angle)*s;
        const r=(.029+.156*rng()**3)*Math.sqrt(energy*.63);
        const v=speed*(.53+1.31*rng());
        pieces.push({x:px,z:pz,y:ground(px,pz)+r*.42,r,age:-s/(24+7*energy),
          vx:Math.cos(angle)*v,vz:Math.sin(angle)*v,vy:(1.5+energy*(.66+3.5*rng()**2))*kick,
          spin:rng()*18+4,settled:0,bounced:false});
      }
    }
  }
  function update(dt,gust,thermal,camera){
    uniforms.gust.value.copy(gust);
    uniforms.thermal.value=+thermal;
    transform.rotation.set(0,0,0);
    back.count=mist.count=chunks.count=0;
    for(let i=clouds.length-1;i>=0;i--){
      const c=clouds[i], t=c.age+=dt;
      if(t<0) continue;
      if(t>c.life){clouds.splice(i,1);continue;}
      const u=t/c.life, roll=1-Math.exp(-2.4*t);
      const r=c.start+c.reach*roll;
      const x=c.ox+c.x*r-2.5*t*t, z=c.oz+c.z*r+.3*t*gust.y;
      const w=c.energy*(.4+1.35*roll);
      const h=c.energy*(.19+c.lift*roll*(1.62-u));
      transform.position.set(x,ground(x,z)+h*.47,z);
      transform.scale.set(w*(1+.51*t),h,w);
      transform.updateMatrix();
      const eye=camera.position;
      const dx=eye.x-c.ox,dz=eye.z-c.oz;
      const side=(dx*(x-c.ox)+dz*(z-c.oz))/Math.max(.01,Math.hypot(dx,dz));
      const front=T.MathUtils.smoothstep(side,-w*.8,w*.8);
      const density=Math.min(1,t*12)*(1-u*u)*.63;
      const flash=Math.exp(-4*t);
      if(front>0){
        mist.setMatrixAt(mist.count,transform.matrix);
        data.setXYZW(mist.count++,t,density*front,c.seed,flash);
      }
      if(front<1){
        back.setMatrixAt(back.count,transform.matrix);
        rearData.setXYZW(back.count++,t,density*(1-front),c.seed,flash);
      }
    }
    if(mist.count){mist.instanceMatrix.needsUpdate=true;data.needsUpdate=true;}
    if(back.count){back.instanceMatrix.needsUpdate=true;rearData.needsUpdate=true;}
    for(let i=pieces.length-1;i>=0;i--){
      const p=pieces[i];
      p.age+=dt;
      if(p.age<0) continue;
      const h=Math.min(dt,p.age);
      if(p.settled>0){
        p.settled+=h;
        if(p.settled>.86){pieces.splice(i,1);continue;}
      }else if(h>0){
        p.vx+=(-5-p.vx)*h*.44;
        p.vz*=1-.43*h;
        p.vy-=13*h;
        p.x+=p.vx*h;p.y+=p.vy*h;p.z+=p.vz*h;
        const floor=ground(p.x,p.z)+p.r*.34;
        if(p.y<floor && p.vy<0){
          p.y=floor;
          if(!p.bounced && p.vy<-3){
            p.vy*=-.23; p.vx*=.31; p.vz*=.31; p.bounced=true;
          }else p.settled=.001;
        }
      }
      const angle=p.spin*(p.age-p.settled);
      const r=p.r*Math.min(1,(.86-p.settled)*2.5);
      transform.position.set(p.x,p.y,p.z);
      transform.rotation.set(angle,p.spin,angle*.73);
      transform.scale.set(1.23*r,r,r*.87);
      transform.updateMatrix();
      chunks.setMatrixAt(chunks.count++,transform.matrix);
    }
    if(chunks.count) chunks.instanceMatrix.needsUpdate=true;
  }
  return {release,update,mist,back,chunks};
};
