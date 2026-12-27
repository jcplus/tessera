// Three depth bands of wind-driven snow and loose powder stirred up by tyres.
REGISTRY.storm = function(T,scene,camera,M,valley) {
  const clock = {value:0};
  const rng   = makeRng(922);
  const snow  = new T.Group();
  scene.add(snow);

  // Reuse the baked Water-Fusion surface gradients as a periodic gust field.
  // Ping-pong the samples so neither the velocity nor displacement jumps at wrap.
  const frames = REGISTRY.bakedEngines.waterFusion.frames;
  const flow   = {value:new T.Vector4()};
  function sampleFlow(t) {
    const phase = .5*(frames.length-1)*(1-Math.cos(2.41*t+.94*Math.sin(1.29*t)+.61*Math.sin(.71*t)));
    const k     = Math.floor(phase);
    const a     = frames[k], b = frames[Math.min(k+1,frames.length-1)];
    const h     = i=>a[i]+(b[i]-a[i])*(phase-k);
    for(let j=0;j<4;j++) {
      const i = 18+32*j+2*j;
      flow.value.setComponent(j,Math.tanh(32*(h(i+1)-h(i-1))));
    }
  }

  const spray = snowSpray(T,M,snow,valley.terrainHeight,camera);
  const illuminate = snowLights(T,snow,scene,clock,camera,flow);
  // What the shutter saw of the eye's own movement while it stood open.
  const shutter = {open:{value:1/125},tall:{value:700},moved:{value:new T.Vector3()},before:{value:new T.Matrix3()}};
  const eye = {at:new T.Vector3(),turn:new T.Quaternion(),t:null}, turn = new T.Quaternion(), look = new T.Matrix4(), size = new T.Vector2();
  function expose(renderer,view) {
    const t = clock.value, dt = t-eye.t, {open,moved,before,tall} = shutter;
    tall.value = renderer.getDrawingBufferSize(size).y;
    turn.copy(view.quaternion); moved.value.set(0,0,0);
    if(eye.t!=null && dt>1e-4 && dt<.2 && view.position.distanceTo(eye.at)<60*dt && turn.angleTo(eye.turn)<3*dt) {
      const k = Math.min(1,open.value/dt);
      moved.value.subVectors(view.position,eye.at).multiplyScalar(k);
      turn.slerp(eye.turn,k);
    }
    before.value.setFromMatrix4(look.makeRotationFromQuaternion(turn.invert()));
    if(dt!==0) { eye.at.copy(view.position); eye.turn.copy(view.quaternion); eye.t = t; }
  }
  function flakes(count) {
    const geo   = new T.InstancedBufferGeometry();
    const seeds = Float32Array.from({length:count*4},rng);
    geo.setAttribute('seed',new T.InstancedBufferAttribute(seeds,4));
    geo.setAttribute('position',new T.Float32BufferAttribute([-1,-1,0,1,-1,0,1,1,0,-1,1,0],3));
    geo.setIndex([0,1,2,0,2,3]);
    geo.instanceCount = count;
    const mat = new T.ShaderMaterial({
      transparent:true,depthWrite:false,
      uniforms:{sec:clock,flow,...shutter},
      vertexShader:`
        uniform float sec, open, tall;
        uniform vec3 moved;
        uniform mat3 before;
        uniform vec4 flow;
        attribute vec4 seed;
        varying vec2 v;
        varying float alpha, half_;
        // Where a flake has drifted to: along with the wind, each at a pace of
        // its own, tumbling as it goes and rolled over by the gusts.
        vec3 drift(float t){
          float a=t*(2.2+3.*seed.x)+seed.y*41., b=t*(1.3+1.9*seed.z)+seed.x*57.;
          return vec3(-(7.6+3.2*seed.z)*t+1.33*sin(1.5*t)+.17*sin(a)+.3*sin(b),
            -(1.1+1.5*seed.y)*t+.12*cos(a*1.3)+.42*sin(t*1.9+seed.x*57.),
            (.2+.9*seed.x)*t+.17*cos(a)+.34*sin(b*.8+seed.w*9.));
        }
        void main(){
          float span=seed.w<.09?11.:(seed.w<.46?32.:83.);
          vec3 now=drift(sec);
          vec3 p=mod(seed.xyz*span-cameraPosition+now,span)-.5*span;
          // The same flake as the shutter opened, seen from where the eye was then.
          vec3 q=mat3(viewMatrix)*p, was=before*(p-now+drift(sec-open)+moved);
          float d=max(.05,-q.z), e=max(.05,-was.z);
          vec2 trail=was.xy*(d/e)-q.xy; float long_=length(trail);
          if(long_>.25*d){ trail*=.25*d/long_; long_=.25*d; }
          float grain=.003+.0055*seed.y*seed.y*seed.y, close=1.-smoothstep(1.2,6.,d);
          float dot_=2.*d/(projectionMatrix[1][1]*tall), wide=max(grain+.011*close*(.3+seed.y),.7*dot_)*1.5;
          vec2 along=long_>1e-5?trail/long_:vec2(1.,0.);
          half_=.5*long_/wide; v=vec2(position.x*(half_+1.),position.y);
          vec4 at=vec4(q,1.);
          at.xy+=.5*trail+along*v.x*wide+vec2(-along.y,along.x)*v.y*wide;
          // What it smears over it covers the less.
          alpha=(.55+.45*seed.x)*min(1.,pow(1.5*grain/wide,.9)*1.5)*(1.-.45*close)*pow(1./(1.+1.27*half_),.62)
            *smoothstep(.7,2.4,d)*(1.-smoothstep(.36,.5,length(p)/span));
          gl_Position=-q.z<.1?vec4(0.,0.,2.,1.):projectionMatrix*at;
        }`,
      fragmentShader:`
        varying vec2 v;
        varying float alpha, half_;
        void main(){
          float r=length(vec2(max(0.,abs(v.x)-half_),v.y));
          gl_FragColor=vec4(.89,.92,1.,alpha*max(0.,exp(-3.4*r*r)-.033));
        }`
    });
    const mesh = new T.Mesh(geo,mat);
    mesh.frustumCulled = false;
    mesh.renderOrder = 5;
    mesh.onBeforeRender = (renderer,_,view)=>expose(renderer,view);
    snow.add(mesh);
    return mesh;
  }
  flakes(60000);
  const origins = Array.from({length:16},()=>new T.Vector3());
  return (dt,state,vehicles,squad)=>{
    spray.begin();
    clock.value = state.previewTime ?? valley.driftTime.value;
    sampleFlow(clock.value);
    illuminate(vehicles,state.thermal);
    snow.visible = !state.thermal;
    for (const e of vehicles) {
      const speed = e.alive && (!state.paused || state.previewTime!=null) ? Math.min(1,e.curSpeed/7.4) : 0;
      const wheels = e.mesh.userData.rig.wheels;

      let n=0;
      if(wheels){
        for(const w of wheels){
          const origin = origins[n++].copy(w.pivot.position);
          origin.y-=e.type==='ifv'?.62:.68;
        }
      } else for(const pod of e.tracks){
        for(const {wheel} of pod.userData.runningGear.wheels){
          const origin = origins[n++].copy(wheel.position).add(pod.position);
          origin.y-=pod.userData.runningGear.wheelRadius;
        }
      }
      e.mesh.updateWorldMatrix(true,false);
      // World contact samples include pitch, suspension travel and the rut depth.
      e.snowSources ??= Array.from({length:n},()=>new T.Vector3());
      for(let i=0;i<n;i++){
        spray.tyre(e,origins[i],i,clock.value,speed);
        e.snowSources[i].copy(origins[i]).applyMatrix4(e.mesh.matrixWorld);
      }
    }
    spray.end(squad);
    return flow.value;
  };
};
