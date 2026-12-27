// Snow gives way under boots, knees and bodies. Each of them leaves its depth
// and the rim it pushes up in one map of the ground round the eye; the snow is
// then drawn as deep as the map says: with walls, their shade, and room in the
// hole for the boot that made it.
REGISTRY.traces = function(T,snow,ground,most=16000){
  const geo = new T.InstancedBufferGeometry();
  geo.setAttribute('position',new T.Float32BufferAttribute([-1,-1,0, 1,-1,0, 1,1,0, -1,1,0],3)); geo.setIndex([0,1,2,0,2,3]);
  const put = n=>{const a=new T.InstancedBufferAttribute(new Float32Array(most*4),4);a.setUsage(T.DynamicDrawUsage);geo.setAttribute(n,a);return a;};
  const place = put('place'), form = put('form');
  geo.instanceCount = 0;
  const size = 2048;
  const map = new T.WebGLRenderTarget(size,size,{type:T.HalfFloatType,depthBuffer:false,generateMipmaps:true,minFilter:T.LinearMipmapLinearFilter,magFilter:T.LinearFilter});
  const round = {value:new T.Vector3(1e6,0,36)}, haze = {value:0};
  const stamp = new T.ShaderMaterial({depthTest:false,depthWrite:false,side:T.DoubleSide,transparent:true,blending:T.CustomBlending,
    blendEquation:T.MaxEquation,blendSrc:T.OneFactor,blendDst:T.OneFactor,uniforms:{round,rime:{value:REGISTRY.weatherMap}},
    vertexShader:`
      attribute vec4 place,form; uniform vec3 round; varying vec2 at,ground; varying vec4 what;
      void main(){
        // Room for the rim and for the snow dragged along.
        at=position.xy*(form.xy+vec2(.20,.34)); what=vec4(form.xy,form.z,place.w);
        float c=cos(place.z),s=sin(place.z);
        ground=place.xy+vec2(c*at.x+s*at.y,-s*at.x+c*at.y);
        gl_Position=vec4((ground-round.xy)/(.5*round.z),0.,1.);
      }`,
    fragmentShader:`
      varying vec2 at,ground; varying vec4 what; uniform sampler2D rime;
      void main(){
        vec4 n=texture2D(rime,ground*.83), f=texture2D(rime,ground*3.1+n.rg*.2);
        float rough=.65*(n.g-.5)+.55*(f.r-.5);
        if(what.w>1.5 && what.w<2.5){
          float r=length(at/what.xy)+.9*(n.r-.5)+.5*(f.g-.5);
          gl_FragColor=vec4(0.,0.,(1.-smoothstep(.35,.95,r))*what.z,0.); return;
        }
        if(what.w>2.5 && what.w<3.5){
          // What a leg ploughs on its way from one hole to the next: deep where it
          // left and where it came down, shallow between, never quite straight.
          float u=clamp(at.y/what.y,-1.,1.), ends=u*u, side=abs(at.x+.35*what.x*(n.r-.5)+.012*sin(at.y*9.+ground.x*5.));
          float d=side-what.x+rough*.035, over=max(abs(at.y)-what.y,0.);
          float deep=what.z*(.052+.060*ends)*(1.-smoothstep(-.035,.022,d))*(1.-smoothstep(0.,.08,over))*(.72+.5*f.g);
          float lip=smoothstep(-.01,.025,d)*(1.-smoothstep(.025,.10,d))*(1.-smoothstep(0.,.08,over));
          gl_FragColor=vec4(deep,.026*what.z*lip*(.3+1.4*smoothstep(.35,.75,f.g)),0.,0.); return;
        }
        bool pad=what.w>3.5, body=what.w>.5 && !pad;
        float r=body?.13:pad?.10:.055; vec2 core=max(what.xy-r,0.);
        float d=length(max(abs(at)-core,0.))-r+rough*(body?.13:.032);
        float down=what.z*(body?.115+.05*(n.b-.5):pad?.200+.03*(n.b-.5):.150);
        // Steep where it was pressed, loose at the lip.
        float deep=down*(1.-smoothstep(body?-.10:pad?-.05:-.028,body?.05:pad?.045:.030,d));
        float drag=0.;
        if(!body && !pad){
          // The heel cuts in on its way down, the toe on its way out.
          float back=-at.y-what.y, fore=at.y-what.y, side=abs(at.x)+rough*.03;
          drag=max((1.-smoothstep(.02,.24,back))*step(-.05,back)*.62,(1.-smoothstep(.0,.15,fore))*step(-.05,fore)*.45)*down*(1.-smoothstep(.022,.062,side));
        }
        float lip=smoothstep(-.012,.030,d)*(1.-smoothstep(.030,body?.19:pad?.24:.125,d));
        float clods=.35+1.3*smoothstep(.35,.75,f.g)+.5*(n.g-.5);
        float rim=(body?.050:pad?.075:.036)*what.z*lip*clods*(body?1.:.75+.5*smoothstep(-.1,.18,at.y));
        gl_FragColor=vec4(max(deep,drag),rim,0.,0.);
      }`});
  const stage = new T.Scene(), flat = new T.OrthographicCamera(-1,1,1,-1,0,1), quads = new T.Mesh(geo,stamp);
  quads.frustumCulled = false; stage.add(quads);

  const mat = snow.material, compile = mat.onBeforeCompile, key = mat.customProgramCacheKey();
  mat.customProgramCacheKey = ()=>key+'-trodden';
  mat.onBeforeCompile = function(shader,renderer){
    compile.call(this,shader,renderer);
    Object.assign(shader.uniforms,{trodden:{value:map.texture},troddenAt:round,troddenOff:haze});
    shader.fragmentShader = `
      uniform sampler2D trodden; uniform vec3 troddenAt; uniform float troddenOff; uniform mat4 projectionMatrix;
      float troddenHeight(vec2 g,float lod){
        vec4 t=textureLod(trodden,(g-troddenAt.xy)/troddenAt.z+.5,lod);
        return t.g*(1.-smoothstep(.004,.045,t.r))-t.r;
      }
    `+shader.fragmentShader.replace('#include <emissivemap_fragment>',`
      #include <emissivemap_fragment>
      gl_FragDepth=gl_FragCoord.z;
      {
        vec3 eyeWay=-vViewPosition*mat3(viewMatrix); vec3 here=cameraPosition+eyeWay;
        vec2 cell=(here.xz-troddenAt.xy)/troddenAt.z;
        float away=length(eyeWay), inside=1.-smoothstep(.44,.495,max(abs(cell.x),abs(cell.y)));
        float grain=length(fwidth(here.xz))*.5*2048./troddenAt.z;
        vec4 near=textureLod(trodden,cell+.5,5.5);
        if(inside>0. && near.r+near.g+near.b>1e-5){
          float lod=clamp(log2(max(grain,1.))-.6,0.,5.);
          vec3 way=eyeWay/away, face=normalize(normalize(vNormal)*mat3(viewMatrix));
          vec2 slope=-face.xz/max(.2,face.y);
          float sink=min(way.y-dot(slope,way.xz),-.15);
          vec2 g=here.xz; float hit=0.,run=0.;
          // Down along the line of sight until it meets the trodden snow.
          if(away<34.){
            float last=.05,lastH=0.; bool found=false;
            for(int i=0;i<24;i++){
              float level=.05-.28*float(i+1)/24., h=troddenHeight(here.xz+way.xz*(level/sink),lod);
              if(h>=level){
                float a=last-lastH,b=h-level; run=mix(last,level,clamp(a/max(1e-5,a+b),0.,1.))/sink; found=true; break;
              }
              last=level; lastH=h;
            }
            if(!found) run=-.23/sink;
            run*=1.-smoothstep(24.,34.,away);
            g+=way.xz*run;
          }
          hit=troddenHeight(g,lod);
          vec4 t=textureLod(trodden,(g-troddenAt.xy)/troddenAt.z+.5,lod);
          float e=max(.011,troddenAt.z/2048.*exp2(lod));
          vec2 steep=vec2(troddenHeight(g+vec2(e,0.),lod)-troddenHeight(g-vec2(e,0.),lod),troddenHeight(g+vec2(0.,e),lod)-troddenHeight(g-vec2(0.,e),lod))/(2.*e);
          steep*=inside; steep/=1.+.28*length(steep);
          normal=normalize(normal+mat3(viewMatrix)*vec3(-steep.x,0.,-steep.y)*1.1);
          // Less sky the deeper it is, and the wall towards the light keeps it out.
          vec2 sunward=vec2(.354,.258); float shade=0.;
          for(int i=1;i<=5;i++){ float s=.028*float(i); shade=max(shade,troddenHeight(g+normalize(sunward)*s,lod)-hit-s/.44*.62); }
          float well=smoothstep(.0,.13,-hit), open=1.-.40*well-.34*smoothstep(0.,.035,shade);
          vec4 crumbs=texture2D(drift,g*3.7);
          vec3 trod=diffuseColor.rgb*mix(vec3(1.),vec3(.93,.965,1.03),well)*open*(1.+.16*(crumbs.g-.5)*smoothstep(.0,.02,abs(hit)));
          trod+=.05*smoothstep(.004,.03,hit);
          diffuseColor.rgb=mix(diffuseColor.rgb,trod,inside);
          // Blood: soaked pink at the edge, dark where it stands.
          float wet=inside*(1.-troddenOff)*t.b;
          diffuseColor.rgb*=mix(vec3(1.),vec3(.86,.30,.28),smoothstep(.02,.45,wet));
          diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.145,.008,.007)*(.7+.6*crumbs.r),.94*smoothstep(.30,.85,wet+.3*(crumbs.g-.5)));
          vec4 depthAt=projectionMatrix*viewMatrix*vec4(here+way*run*inside,1.);
          gl_FragDepth=.5+.5*depthAt.z/depthAt.w;
        }
      }
    `);
  };

  let next = 0, stale = true, wait = 0;
  const KIND = {boot:0,body:1,blood:2,drag:3,pad:4};
  function mark(kind,x,z,yaw,wide,long,deep=1){
    const i = next++%most;
    place.setXYZW(i,x,z,yaw,KIND[kind]); form.setXYZW(i,wide,long,deep,0);
    for(const a of [place,form]){ a.addUpdateRange(i*4,4); a.needsUpdate = true; }
    geo.instanceCount = Math.min(next,most); stale = true;
    return i;
  }
  const boot = (x,z,yaw,deep=1)=>mark('boot',x,z,yaw,.066,.158,deep*(.86+.28*Math.abs(Math.sin(x*37.1+z*11.7))));
  const at = new T.Vector3(), way = new T.Vector3();
  // The groove between two holes of the same leg.
  function drag(ax,az,bx,bz,wide,deep){
    const dx = bx-ax, dz = bz-az, long = Math.hypot(dx,dz);
    if(long>.12 && long<4) mark('drag',(ax+bx)/2,(az+bz)/2,Math.atan2(dx,dz),wide,long/2,deep);
  }
  // Where a boot has just come to bear. The man himself stands `SINK` deep. A
  // boot that turns or slides on the spot grinds its hole wider.
  function tread(man){
    const B = man.mesh.userData.rig.bones, was = man.tread ??= {};
    let down = false;
    for(const tag of ['L','R']){
      const f = B['foot'+tag]; f.updateWorldMatrix(true,false);
      f.localToWorld(at.set(0,-.06,.045));
      const high = at.y-ground(at.x,at.z)+SINK, last = was[tag] ??= {up:true,x:1e9,z:0,yaw:0}, far = Math.hypot(at.x-last.x,at.z-last.z);
      if(high>.10) last.up = true;
      if(high>.075) continue;
      way.set(0,0,1).transformDirection(f.matrixWorld); const yaw = Math.atan2(way.x,way.z), turned = Math.abs(Math.atan2(Math.sin(yaw-last.yaw),Math.cos(yaw-last.yaw)));
      if(far>.055 || turned>.22 && last.up){
        boot(at.x,at.z,yaw,far<.16?.9:1);
        // Through the snow, not over it, from where this leg stood before.
        if(far<3.3) drag(last.x,last.z,at.x,at.z,far<.3?.062:.046,last.up?Math.min(1.1,.55+.5/Math.max(.45,far)):1.15);
        down = last.up; last.x = at.x; last.z = at.z; last.yaw = yaw;
      }
      last.up = false;
    }
    return down;
  }
  // The four pads of a walking machine, and what they plough up between.
  function stampPads(unit){
    const was = unit.stamps ??= {};
    for(const [tag,leg] of Object.entries(unit.mesh.userData.rig.limbs)){
      leg.foot.getWorldPosition(at);
      const last = was[tag] ??= {x:1e9,z:0,up:true}, far = Math.hypot(at.x-last.x,at.z-last.z), yaw = unit.mesh.rotation.y;
      if(leg.load<.5){ last.up = true; continue; }
      if(far>(last.up?.07:.05)){
        mark('pad',at.x,at.z,yaw,.33,.43,1);
        if(far<2.4) drag(last.x,last.z,at.x,at.z,.17,last.up?.62:1.4);
        last.x = at.x; last.z = at.z;
      }
      last.up = false;
    }
  }
  // Where a body has lain or dragged itself.
  function furrow(man,yaw,long=.62){
    const {x,z} = man.mesh.position, w = man.furrow ??= {x:1e9,z:0,yaw:0};
    if(Math.hypot(x-w.x,z-w.z)<.22 && Math.abs(Math.atan2(Math.sin(yaw-w.yaw),Math.cos(yaw-w.yaw)))<.16) return;
    w.x = x; w.z = z; w.yaw = yaw; mark('body',x,z,yaw,.25,long,.85);
    // Knees, elbows and toes dig in on either side of the trough.
    const B = man.mesh.userData.rig.bones, was = man.digs ??= {};
    for(const [name,wide] of [['forearmL',.05],['forearmR',.05],['shinL',.07],['shinR',.07],['footL',.05],['footR',.05]]){
      B[name].getWorldPosition(at); const last = was[name];
      if(at.y-ground(at.x,at.z)<.2){ if(last && Math.hypot(at.x-last[0],at.z-last[1])<.9) drag(last[0],last[1],at.x,at.z,wide,1.25); was[name] = [at.x,at.z]; }
      else was[name] = null;
    }
  }
  const eye = new T.Vector3();
  function update(renderer,camera,thermal){
    haze.value = +thermal;
    // The map lies where the picture is, and is as wide as the picture needs.
    camera.getWorldDirection(eye);
    const over = camera.position.y-ground(camera.position.x,camera.position.z), long = Math.min(over>9?90:13,Math.max(5,over/Math.max(.10,-eye.y)));
    const span = over>40?150:over>9?84:36, cell = span/size*64, flatWay = Math.hypot(eye.x,eye.z)||1;
    const f = Math.min(long,span*.42)/1, x = Math.round((camera.position.x+eye.x/flatWay*f)/cell)*cell, z = Math.round((camera.position.z+eye.z/flatWay*f)/cell)*cell;
    const moved = span!==round.value.z || Math.hypot(x-round.value.x,z-round.value.y)>span*.09;
    if(!moved && (!stale || wait++<2)) return;
    if(moved) round.value.set(x,z,span);
    stale = false; wait = 0;
    const {autoClear} = renderer, old = renderer.getRenderTarget(), shadows = renderer.shadowMap.enabled;
    renderer.shadowMap.enabled = false; renderer.autoClear = false;
    renderer.setRenderTarget(map); renderer.setClearColor(0,0); renderer.clear(true,false,false); renderer.render(stage,flat);
    renderer.setRenderTarget(old); renderer.autoClear = autoClear; renderer.shadowMap.enabled = shadows;
  }
  return {mark,boot,drag,tread,stamp:stampPads,furrow,update,map,get count(){return next;},clear(){next=0;geo.instanceCount=0;stale=true;}};
};
// How deep a man stands in this snow.
const SINK = REGISTRY.sink = .125;
