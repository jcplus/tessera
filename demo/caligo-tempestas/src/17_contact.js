// Local sky visibility in world XZ, shared by the displaced snow, rock skirts
// and bridge. Only light is attenuated: no surface overlay or depth offset.
REGISTRY.contactLight = function(T,valley,ground,environment,bridge){
  const size = 1024, scale = 16, half = size/2;
  const data = new Uint8Array(size*size);
  const map  = new T.DataTexture(data,size,size,T.RedFormat);
  map.minFilter = map.magFilter = T.LinearFilter;
  const centre = new T.Vector2();
  const aim    = new T.Vector3();
  const pos    = new T.Vector3();
  const rocks  = [], markers = [];
  const receivers = new Set([ground.material,bridge.getObjectByName('bridge_deck').material]);
  for(const item of environment.children){
    if(item.name==='basalt_crag_formation'){
      receivers.add(item.getObjectByName('lee_drift').material);
      for(const part of item.children){
        if(!/^crag_(main|sub)/.test(part.name)) continue;
        part.geometry.computeBoundingBox();
        const extent = part.geometry.boundingBox.getSize(new T.Vector3());
        const base   = part.getWorldPosition(new T.Vector3());
        rocks.push([base.x,base.z,extent.z*item.scale.z*.58,extent.x*item.scale.x*.58,
          item.rotation.y+part.rotation.y]);
      }
    } else if(item.userData.roadMarker) markers.push(item.position);
  }
  for(const material of receivers){
    const compile = material.onBeforeCompile;
    const key     = material.customProgramCacheKey();
    material.customProgramCacheKey = ()=>key+'-contact';
    material.onBeforeCompile = function(shader,renderer){
      compile.call(this,shader,renderer);
      shader.uniforms.contactMap = {value:map};
      shader.uniforms.contactXZ  = {value:centre};
      shader.fragmentShader = 'uniform sampler2D contactMap; uniform vec2 contactXZ;\n'+
        shader.fragmentShader.replace('#include <opaque_fragment>',`
          vec2 offsetXZ=(cameraPosition-vViewPosition*mat3(viewMatrix)).xz-contactXZ;
          float obscured=texture2D(contactMap,.5+offsetXZ/64.).r;
          obscured*=1.-smoothstep(25.,31.8,max(abs(offsetXZ.x),abs(offsetXZ.y)));
          outgoingLight*=1.-vec3(.97,.94,.89)*obscured;
          #include <opaque_fragment>
        `);
    };
  }

  // Blend by maximum extinction so coincident supports cannot make black seams.
  function shade(x,z,length,width,yaw,strength,box=false){
    const u = (x-centre.x)*scale+half-.5, v = (z-centre.y)*scale+half-.5;
    const c = Math.cos(yaw), s = Math.sin(yaw);
    const a = 1/(length*scale), b = 1/(width*scale);
    const dx = scale*(Math.abs(length*s)+Math.abs(width*c));
    const dz = scale*(Math.abs(length*c)+Math.abs(width*s));
    const left = Math.max(0,Math.ceil(u-dx)), right = Math.min(size-1,u+dx);
    const top  = Math.max(0,Math.ceil(v-dz)), bottom = Math.min(size-1,v+dz);
    if(left>right || top>bottom) return;
    for(let j=top;j<=bottom;j++) for(let i=left;i<=right;i++){
      const q = ((i-u)*s+(j-v)*c)*a;
      const r = ((i-u)*c-(j-v)*s)*b;
      const d = box ? q*q*q*q+r*r*r*r : q*q+r*r;
      if(d>=1) continue;
      const k = j*size+i;
      data[k] = Math.max(data[k],Math.round(255*strength*(1-d)*(1-d)));
    }
  }
  function placeSoldier(unit){
    const root = unit.mesh, bones = root.userData.rig.bones;
    // Solve vertical registration against the triangulated surface, not its
    // continuous noise function. Use the lower of heel and toe on both feet.
    let rise = -Infinity;
    for(const foot of [bones.footL,bones.footR]){
      foot.updateWorldMatrix(true,false);
      for(const z of [-.055,.145]){
        pos.set(0,-.073,z).applyMatrix4(foot.matrixWorld);
        rise = Math.max(rise,valley.rockBed(pos.x,pos.z)-SINK-pos.y);
      }
    }
    if(!unit.plants) root.position.y+=rise-.018;
    const yaw = root.rotation.y;
    shade(root.position.x,root.position.z,.72,.65,yaw,.4);
    for(const foot of [bones.footL,bones.footR]){
      foot.localToWorld(pos.set(0,-.073,.055));
      const lift = Math.max(0,pos.y-valley.rockBed(pos.x,pos.z));
      const load = Math.exp(-7*lift);
      shade(pos.x,pos.z,.35+lift,.235+lift,yaw,.64*load);
      shade(pos.x,pos.z,.222,.119,yaw,.89*load,true);
    }
  }
  let ready = false;
  return function(camera,column,squad,infantry,paused=false){
    camera.getWorldDirection(aim);
    const distance = Math.min(22,Math.max(3,camera.position.y/Math.max(.12,-aim.y)));
    const cx = Math.round(camera.position.x+aim.x*distance);
    const cz = Math.round(camera.position.z+aim.z*distance);
    if(paused && ready && cx===centre.x && cz===centre.y) return;
    centre.set(cx,cz);
    ready = true;
    data.fill(0);
    for(const rock of rocks) shade(...rock,.76);
    for(const p of markers) shade(p.x,p.z,.37,.37,0,.74);
    for(const unit of infantry) if(unit.alive && !unit.mountedOn) placeSoldier(unit);
    for(const u of squad){
      const body = u.mesh;
      shade(body.position.x,body.position.z,2.68,2.12,body.rotation.y,.31);
      for(const leg of Object.values(body.userData.rig.limbs)){
        leg.foot.getWorldPosition(pos);
        shade(pos.x,pos.z,.84,.58,body.rotation.y,.17+.68*leg.load,true);
      }
    }
    for(const [index,e] of column.entries()){
      const root = e.mesh, yaw = root.rotation.y;
      const wheels = root.userData.rig.wheels;
      const {x,z} = root.position;
      const {y:gauge,z:width} = valley.tread[index];
      const length = valley.tread[index].x-e.x;
      const extent = length+(wheels?1.55:.81);
      shade(x,z,extent+1.05,gauge+width+.95,yaw,.63,true);
      shade(x,z,extent+.32,gauge+width+.32,yaw,.93,true);
      // Keep the bay dark between axles, including the overhang ahead of the front pair.
      for(const side of [-1,1]){
        const dz = length*side;
        shade(x+dz*Math.sin(yaw),z+dz*Math.cos(yaw),
          wheels?2.03:1.13,gauge+width+.15,yaw,.87,true);
      }
      if(wheels){
        for(const w of wheels){
          w.pivot.getWorldPosition(pos);
          shade(pos.x,pos.z,.91,width*1.32,yaw,.78);
          shade(pos.x,pos.z,.51,width*.77,yaw,.96,true);
        }
      } else for(const pod of e.tracks){
        pod.getWorldPosition(pos);
        shade(pos.x,pos.z,length+.58,width*1.26,yaw,.94,true);
        for(const {wheel} of pod.userData.runningGear.wheels){
          wheel.getWorldPosition(pos);
          shade(pos.x,pos.z,.69,width*.86,yaw,.96,true);
        }
      }
    }
    map.needsUpdate = true;
  };
};
