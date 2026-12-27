// A pressed shell with a pinched waist, folded perimeter and sloped crown.
function panel(M,w,h,d,segments=24,sweep=0){
  const rings = [[-.5,.76,.82],[-.43,.94,.95],[-.31,1,1],[.08,1,.96],
    [.23,.95,.91],[.31,.97,.92],[.435,.86,.81],[.5,.65,.72]];
  return M.ProfileLoft(rings.map(([y,u,v])=>({
    center:[0,y*h,sweep*(y+.5)],radii:[u*w/2,v*d/2]
  })),{segments,profile:rectProfile(.27)});
}

// Sculpt a closed, wind-loaded cap; the skirt sits just inside the supporting face.
function snowLoad(T,M,parent,w,d,h,x,y,z,seed=1,segments=24){
  const rings = [[-.13,.88],[.04,1],[.32,.98],[.57,.84],[.8,.6],[.93,.36],[1,.14]];
  const geo = M.ProfileLoft(rings.map(([v,k])=>({
    center:[-.063*w*v,h*v,-.087*d*v],radii:[w*.5*k,d*.5*k]
  })),{segments,profile:(a,i)=>{
    const k = 1+.048*Math.sin(5*a+seed)+.031*Math.cos(11*a+i*.5);
    return rectProfile(.28)(a).map(v=>k*v);
  }});
  const p = geo.attributes.position;
  for(let i=0;i<p.count;i++){
    const u = p.getX(i)/w, v = p.getZ(i)/d;
    p.setY(i,p.getY(i)+h*(.081*Math.sin(19*u+seed+4*v)+.047*Math.sin(31*v-12*u)));
  }
  geo.computeVertexNormals();
  const cap = new T.Mesh(geo,getMaterials(T,M).mechSnow);
  cap.name = 'snow_load_'+seed;
  cap.position.set(x,y,z);
  parent.add(cap);
  return cap;
}

// Extrude along the long axis so end bevels do not fold into the side flanges.
function railSection(M,w,h,d){
  const rings = [[-.5,.65],[-.48,.87],[-.42,1],[-.32,1],[.32,1],[.42,1],[.48,.87],[.5,.65]];
  return M.ProfileLoft(rings.map(([s,k])=>({center:[0,s*d,0],radii:[k*w/2,k*h/2]})),
    {segments:20,profile:rectProfile(.18)});
}

// A turned tube with a refracted lip and a dark inner wall, no cap over the bore.
function openTube(T,M,r0,r1,bore,length,n=24){
  const b = new M.MeshBuilder(), color = [];
  const lip = Math.min(.006,(r1-bore)*.27);
  const profile = [[bore,0,.045],[r0-lip,0,.38],[r0,lip,.72],
    [r1,length-lip,.8],[r1-lip,length,1],[bore+lip,length,.92],
    [bore,length-lip,.31],[bore,length-3*lip,.035]];
  for(const [i,[r,y,k]] of profile.entries()){
    for(let j=0;j<n;j++){
      const a = j*2*Math.PI/n;
      b.vertex(r*Math.cos(a),y,r*Math.sin(a),j/n,i/profile.length);
      color.push(k,k,k);
    }
  }
  for(let i=0;i<profile.length;i++) for(let j=0;j<n;j++){
    const u = i*n, v = (i+1)%profile.length*n, next = (j+1)%n;
    b.face(u+j,v+j,u+next).face(u+next,v+j,v+next);
  }
  const geo = b.build();
  geo.setAttribute('color',new T.Float32BufferAttribute(color,3));
  geo.userData.bore = bore;
  return geo;
}

// Batch closed fittings in their shared joint space, preserving the articulated hierarchy.
function fittings(T,M,parent,name,material,parts){
  const b = new M.MeshBuilder();
  const v = new T.Vector3();
  for(const [geo,x,y,z,rx=0,ry=0,rz=0] of parts){
    const base = b.positions.length/3;
    const rot  = new T.Euler(rx,ry,rz);
    const {position,uv} = geo.attributes;
    for(let i=0;i<position.count;i++){
      v.fromBufferAttribute(position,i).applyEuler(rot);
      b.vertex(v.x+x,v.y+y,v.z+z,uv.getX(i),uv.getY(i));
    }
    for(const idx of geo.index.array) b.indices.push(base+idx);
  }
  const mesh = new T.Mesh(b.build(),material);
  mesh.name = name;
  parent.add(mesh);
  return mesh;
}
