// Integrate a shallow volume up to the opaque receiver, so the same gust
// crosses the snow, boots and wheels without intersecting camera-facing sheets.
REGISTRY.driftVolume = function(T,scene){
  const field = {value:REGISTRY.weatherMap};
  const clock = {value:0};
  const jets  = Array.from({length:9},()=>new T.Vector4());
  const axles = Array.from({length:9},()=>new T.Vector4());
  const beds  = Array.from({length:9},()=>new T.Vector4());
  const flow  = new T.Vector4();
  const busy  = {value:0};
  const materials = new Set();
  scene.traverse(o=>{
    if(o.isMesh && o.material.isMeshStandardMaterial && !o.material.transparent)
      materials.add(o.material);
  });
  for(const mat of materials){
    const compile = mat.onBeforeCompile;
    const key     = mat.customProgramCacheKey();
    mat.customProgramCacheKey = ()=>key+'-ground-drift';
    mat.onBeforeCompile = function(shader,renderer){
      compile.call(this,shader,renderer);
      Object.assign(shader.uniforms,{gustField:field,gustTime:clock,driftJets:{value:jets},driftAxles:{value:axles},driftBeds:{value:beds},driftFlow:{value:flow},driftBusy:busy});
      shader.fragmentShader = `
        uniform sampler2D gustField;
        uniform float gustTime;
        ${squallGLSL}
        uniform vec4 driftJets[9],driftAxles[9],driftBeds[9],driftFlow; uniform float driftBusy;
        // Ejection at the contact patch, rotating shear layer, then a cold
        // downwind tail. The same advected field drives both wake and snow.
        float wheelWake(vec3 p,vec3 q,vec4 eddy,vec4 fold){
          float sum=0.;
          for(int j=0;j<9;j++){
            vec4 jet=driftJets[j];
            float back=jet.x-p.x;
            if(jet.w<.005 || back < -4.6 || back>23. || abs(p.z-jet.y)>6.) continue;
            vec4 bed=driftBeds[j];
            float side=p.z-jet.y+bed.x*back;
            float across=abs(side)-jet.z;
            float height=max(0.,p.y-bed.y);
            float gust=.76+.48*eddy.g+.18*driftFlow.x;
            float u=max(0.,back+bed.z);
            float wake=1.-smoothstep(4.,15.+6.*gust,back);
            float roll=(q.x*.62+back*.16)*1.83+side*1.71+eddy.b*3.+driftFlow.z;
            float curl=sin(roll);
            float billow=cos(roll);
            float spread=.52+.087*u+.22*eddy.r;
            float centre=.43+.056*u+.19*billow+.16*driftFlow.y;
            float dz=across-centre;
            float y=height-(.39+.55*jet.w+.21*curl+.26*(eddy.g-.5))*(.46+.54*gust);
            // Warp the small-scale texture around the moving vortex core.
            vec2 st=vec2(q.x*.057+side*.019,(height+side*.53)*.115);
            vec4 grain=textureLod(gustField,st+.043*vec2(-y*billow,dz*curl)+.038*fold.rg,0.);
            float broken=.31+1.12*smoothstep(.19,.81,.46*grain.r+.37*grain.g+.17*grain.b);
            vec4 lag=back+driftAxles[j];
            vec4 r=lag-.47*gust;
            vec4 rise=height-.38-.36*lag;
            vec4 spout=max(vec4(0.),1.-1.25*r*r-3.4*rise*rise);
            float eject=dot(spout,spout)*exp(-5.6*(across-.25)*(across-.25));
            float core=exp(-dz*dz/(spread*spread)-y*y/(.218+.041*u));
            float tail=exp(-.37*dz*dz-height*(.87+.31*fold.g))*smoothstep(1.,5.,u);
            // Overlapping axle wakes carry a low continuous drift between bursts.
            float veil=exp(-.86*dz*dz)*smoothstep(-.45,.7,u)*
              (1.-smoothstep(.52,1.32+.32*eddy.r+.21*curl,height));
            sum+=jet.w*wake*veil*(.55+.31*gust);
            sum+=jet.w*broken*(1.46*eject+wake*smoothstep(-.2,1.6,back+bed.z)*
              (1.16*core*(.84+.34*curl)+.39*tail*gust));
          }
          return sum;
        }
        vec3 driftIntegral(vec3 ray){
          float distanceToSurface=length(ray);
          vec3 dir=ray/max(.001,distanceToSurface);
          float dy=abs(dir.y)<.0001?.0001:dir.y;
          vec2 bounds=(vec2(-.45,3.7)-cameraPosition.y)/dy;
          float nearD=max(0.,min(bounds.x,bounds.y));
          float farD=min(min(distanceToSurface,80.),max(bounds.x,bounds.y));
          // The road never leaves this strip, and only over it is there any drift.
          float dz=abs(dir.z)<.0001?.0001:dir.z;
          vec2 strip=(vec2(-119.,-37.)-cameraPosition.z)/dz;
          nearD=max(nearD,min(strip.x,strip.y)); farD=min(farD,max(strip.x,strip.y));
          if(nearD>=farD) return vec3(0.);
          // Short rays stay inside a single wake; retain more samples along the road.
          int steps=driftBusy>.5 ? int(clamp(4.+(farD-nearD)*.4,5.,11.)) : int(clamp(3.+(farD-nearD)*.2,4.,7.));
          float stepD=(farD-nearD)/float(steps);
          float jitter=fract(52.982*fract(dot(gl_FragCoord.xy,vec2(.06711,.00584))));
          vec3 depth=vec3(0.);
          float travel=advection(gustTime,driftFlow);
          for(int i=0;i<steps;i++){
            float d=nearD+stepD*(float(i)+.27+.46*jitter);
            vec3 p=cameraPosition+dir*d;
            float lane=p.z+78.-14.*sin(.011*p.x)-6.*cos(.0055*p.x);
            if(abs(lane)>21.) continue;
            vec3 q=p+vec3(travel,0.,-.058*travel);
            vec4 eddy=textureLod(gustField,q.xz*vec2(.007,.022)+q.y*.014,0.);
            vec2 curl=vec2(q.x*.021+q.z*.012,q.y*.121+q.z*.036);
            vec4 fold=textureLod(gustField,curl+.095*eddy.rg+vec2(.014,-.026)*gustTime,0.);
            float h=max(0.,p.y-.16-.35*(eddy.g-.5));
            float crest=.28+1.46*eddy.r*eddy.g+.34*fold.r;
            float body=smoothstep(.31,.81,.42*eddy.r+.28*eddy.g+.3*fold.g);
            float rho=(.008+.15*body)*exp(-1.5*h/crest);
            // Keep freshly ejected powder brighter than the shadowed ground drift.
            float spray=driftBusy>.5 ? wheelWake(p,q,eddy,fold) : 0.;
            float light=smoothstep(.23,.78,.62*fold.g+.38*eddy.r);
            depth+=vec3(rho,spray,spray*light)*(.22+1.45*fold.b)*(1.-smoothstep(12.,21.,abs(lane)))*(1.-smoothstep(44.,80.,d));
          }
          return depth*stepD;
        }
      `+shader.fragmentShader.replace('#include <fog_fragment>',`
        #include <fog_fragment>
        vec3 sight=-vViewPosition*mat3(viewMatrix);
        vec3 powder=driftIntegral(sight);
        float tau=squallDepth(gustField,sight,advection(gustTime,driftFlow),driftFlow);
        vec3 snowLight=mix(vec3(.429,.467,.539),vec3(.599,.62,.674),smoothstep(.2,1.9,tau));
        gl_FragColor.rgb=mix(gl_FragColor.rgb,snowLight,1.-exp(-powder.x));
        float lit=powder.z/max(.0001,powder.y);
        vec3 fresh=mix(vec3(.686,.716,.772),vec3(.954,.969,1.),lit);
        gl_FragColor.rgb=mix(gl_FragColor.rgb,fresh,1.-exp(-powder.y*(.70+.37*lit)));
        gl_FragColor.rgb=mix(gl_FragColor.rgb,vec3(.573,.587,.632),1.-exp(-tau));
      `);
    };
  }
  return (time,vehicles,wind,moving)=>{
    clock.value = time;
    flow.copy(wind); busy.value = 0;
    vehicles.forEach((e,i)=>{
      const points = e.snowSources;
      const left   = points.filter((_,k)=>e.tracks.length ? k<points.length/2 : !(k%2));
      const yaw    = e.mesh.rotation.y;
      const forward = p=>(p.x-e.x)*Math.sin(yaw)+(p.z-e.z)*Math.cos(yaw);
      const z = left.map(forward).sort((a,b)=>b-a);
      const gauge = Math.abs((left[0].x-e.x)*Math.cos(yaw)-(left[0].z-e.z)*Math.sin(yaw));
      const floor = points.reduce((v,p)=>v+p.y,0)/points.length;
      const power = moving && e.alive ? Math.min(1,e.curSpeed/7.4) : 0;
      if(power>.005) busy.value++;
      jets[i].set(e.x,e.z,gauge,power);
      beds[i].set(Math.cos(yaw),floor,z[0],0);
      axles[i].set(z[0],z[Math.round((z.length-1)/3)],z[Math.round(2*(z.length-1)/3)],z.at(-1));
    });
  };
};
