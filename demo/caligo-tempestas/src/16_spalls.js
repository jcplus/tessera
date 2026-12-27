// A shared, closed, uneven snow aggregate. All airborne pieces rotate in 3D.
REGISTRY.snowPieces = function(T,M,count){
  const chip = M.ProfileLoft([[-.76,.41],[-.45,.83],[.03,1],[.42,.89],[.68,.48]]
    .map(([y,w])=>({center:[.14*y,y,-.21*y],radii:[w,w*.78]})),{
      segments:10,profile:(a,i)=>[Math.cos(a)*(1+.14*Math.sin(3*a+i)),Math.sin(a)*(1+.145*Math.cos(4*a+i))]
    });
  const mesh = new T.InstancedMesh(chip,M.MaterialBuilder({color:0xe4efff,roughness:1}),count);
  mesh.name = 'powder_aggregates';
  mesh.frustumCulled = false;
  return mesh;
};

function snowSpray(T,M,snow,terrain,camera){
  const chips = REGISTRY.snowPieces(T,M,2048);
  const local = new T.Object3D(), world = new T.Matrix4();
  const noise = n=>{const v=Math.sin(n*12.9898)*43758.5453;return v-Math.floor(v);};
  let count=0;
  snow.add(chips);
  function place(frame,x,y,z,size,age,seed){
    local.position.set(x,y,z);
    local.rotation.set(age*13+seed,seed*4,age*19);
    local.scale.set(size,size*(.64+.59*noise(seed)),size);
    local.updateMatrix();
    chips.setMatrixAt(count++,frame?world.multiplyMatrices(frame,local.matrix):local.matrix);
  }
  return {
    begin(){count=0;},
    tyre(e,p,index,t,speed){
      if(speed<.04 || camera.position.distanceToSquared(e.mesh.position)>55**2) return;
      for(let j=0;j<10;j++){
        const n = 107*e.laneId+index*11+j+1;
        const phase = t*(1.18+.10*noise(n))+noise(4*n);
        const seed = n+Math.floor(phase)*31;
        if(noise(seed+19)>speed) continue;
        const age = (phase%1)*.78;
        const vy = (1.25+2.58*noise(seed+7))*Math.sqrt(speed);
        const y = age*(vy-4.905*age);
        if(y<=0) continue;
        const x = p.x+Math.sign(p.x)*(.19+age*(1.07+noise(seed+5)))+.27*age*age;
        const z = p.z-.095-age*(1.27+4.1*speed*noise(seed+13));
        place(e.mesh.matrixWorld,x,p.y+y+.044,z,.012+.045*noise(seed+9)**3,age,seed);
      }
    },
    end(squad){
      let id=0;
      for(const unit of squad) for(const leg of Object.values(unit.mesh.userData.rig.limbs)){
        const salt = 733*++id;
        if(leg.previousZ==null || leg.releaseAge==null || leg.releaseAge>.98 || leg.releaseAge<0) continue;
        // Transform from the actual pivot, including heading on turns.
        const origin = local.position.set(leg.hip.position.x+leg.upper.position.x,0,leg.previousZ);
        unit.mesh.localToWorld(origin);
        const x = origin.x, z = origin.z;
        for(let i=0;i<58;i++){
          const seed = salt+i+41*leg.cycle;
          const age = leg.releaseAge-.046-.21*noise(seed);
          if(age<0) continue;
          const y = age*(1.65+1.84*noise(seed+55)-4.905*age);
          if(y<0) continue;
          const dx = (i%2?1:-1)*(.195+age*(.55+.94*noise(seed+1)));
          const dz = (noise(seed+31)-.5)*(.92+age);
          place(null,x+dx,terrain(x+dx,z+dz)+y,z+dz,.009+.057*noise(seed+42)**3,age,seed);
        }
      }
      chips.count=count;
      chips.instanceMatrix.needsUpdate=true;
    }
  };
}
