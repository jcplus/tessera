// The same things for fewer draws. Parts that never move against each other are
// joined by what they are made of; a man becomes one hide on his bones, in three
// grades: whole, coarser, and a figure for the distance.
function gather(T){
  const v = new T.Vector3(), n = new T.Vector3(), nm = new T.Matrix3();
  const out = {position:[],normal:[],uv:[],spot:[],color:[],skinIndex:[],skinWeight:[],index:[]};
  return {out,
    // `hang` gives bones and weights of vertex i; `tone` a colour for all.
    add(geo,matrix,{hang,tone,keep=false}={}){
      const {position:p,normal:q,uv,color} = geo.attributes, base = out.position.length/3, mirrored = matrix.determinant()<0;
      nm.getNormalMatrix(matrix);
      for(let i=0;i<p.count;i++){
        v.fromBufferAttribute(p,i);
        if(keep) out.spot.push(v.x,v.y,v.z);
        v.applyMatrix4(matrix); out.position.push(v.x,v.y,v.z);
        n.fromBufferAttribute(q,i).applyMatrix3(nm).normalize(); out.normal.push(n.x,n.y,n.z);
        out.uv.push(uv?uv.getX(i):0,uv?uv.getY(i):0);
        if(tone) out.color.push(tone.r,tone.g,tone.b);
        else if(color) out.color.push(color.getX(i),color.getY(i),color.getZ(i));
        if(hang){ const h = hang(i); out.skinIndex.push(...h[0]); out.skinWeight.push(...h[1]); }
      }
      const id = geo.index, count = id?id.count:p.count;
      for(let i=0;i<count;i+=3){
        const a = base+(id?id.getX(i):i), b = base+(id?id.getX(i+1):i+1), c = base+(id?id.getX(i+2):i+2);
        out.index.push(a,mirrored?c:b,mirrored?b:c);
      }
    },
    build(data=out){
      const geo = new T.BufferGeometry();
      for(const [k,size] of [['position',3],['normal',3],['uv',2],['spot',3],['color',3],['skinWeight',4]])
        if(data[k].length) geo.setAttribute(k,new T.Float32BufferAttribute(data[k],size));
      if(data.skinIndex.length) geo.setAttribute('skinIndex',new T.Uint16BufferAttribute(data.skinIndex,4));
      geo.setIndex(data.index);
      geo.computeBoundingSphere();
      return geo;
    }
  };
}
// Coarser: all points of a cell that hang on the same bone become one.
function coarsen(data,cell){
  const out = {position:[],normal:[],uv:[],spot:[],color:[],skinIndex:[],skinWeight:[],index:[]};
  const seat = new Map(), to = [], sum = [];
  const count = data.position.length/3;
  for(let i=0;i<count;i++){
    const x = data.position[3*i], y = data.position[3*i+1], z = data.position[3*i+2];
    let lead = 0; for(let k=1;k<4;k++) if(data.skinWeight[4*i+k]>data.skinWeight[4*i+lead]) lead = k;
    const key = Math.floor(x/cell)+','+Math.floor(y/cell)+','+Math.floor(z/cell)+','+data.skinIndex[4*i+lead];
    let s = seat.get(key);
    if(s===undefined){ seat.set(key,s=sum.length); sum.push({n:0,p:[0,0,0],q:[0,0,0],c:[0,0,0],i}); }
    const o = sum[s]; o.n++; to.push(s);
    for(let k=0;k<3;k++){ o.p[k]+=data.position[3*i+k]; o.q[k]+=data.normal[3*i+k]; o.c[k]+=data.color[3*i+k]; }
  }
  for(const {n,p,q,c,i} of sum){
    // Where front and back fell together the sum says nothing: outward, then.
    if(Math.hypot(...q)<.12*n){ q[0] = p[0]/n; q[1] = .2; q[2] = p[2]/n+.05; }
    const l = Math.hypot(...q)||1;
    out.position.push(...p.map(x=>x/n)); out.normal.push(...q.map(x=>x/l)); out.color.push(...c.map(x=>x/n)); out.uv.push(0,0);
    for(let k=0;k<4;k++){ out.skinIndex.push(data.skinIndex[4*i+k]); out.skinWeight.push(data.skinWeight[4*i+k]); }
  }
  const seen = new Set();
  for(let i=0;i<data.index.length;i+=3){
    const [a,b,c] = [to[data.index[i]],to[data.index[i+1]],to[data.index[i+2]]];
    if(a===b||b===c||a===c) continue;
    const key = [a,b,c].sort((x,y)=>x-y).join();
    if(seen.has(key)) continue;
    seen.add(key); out.index.push(a,b,c);
  }
  return out;
}
// Another edition of a material that keeps whatever has been done to its shader.
function edition(mat,tag,change,rewrite){
  const kept = edition.kept ??= new Map(), id = mat.uuid+tag;
  if(kept.has(id)) return kept.get(id);
  const m = mat.clone(), compile = mat.onBeforeCompile, key = mat.customProgramCacheKey();
  change?.(m);
  m.customProgramCacheKey = ()=>key+tag;
  m.onBeforeCompile = function(shader,renderer){ compile.call(this,shader,renderer); rewrite?.(shader); };
  kept.set(id,m);
  return m;
}
REGISTRY.weld = function(T,root,{moving=()=>false,chunk=0,skip=()=>false,fine=/$^/}={}){
  root.updateWorldMatrix(true,true);
  const heaps = new Map(), gone = [], m = new T.Matrix4(), inst = new T.Matrix4(), at = new T.Vector3();
  root.traverse(o=>{
    if(!o.isMesh || o.isSkinnedMesh || o.children.length || !o.visible || skip(o) || moving(o) || !o.geometry.attributes.normal || Array.isArray(o.material) || o.material.transparent) return;
    let up = o.parent; while(up!==root && !moving(up)) up = up.parent;
    if(!o.geometry.boundingSphere) o.geometry.computeBoundingSphere();
    const r = o.geometry.boundingSphere.radius, small = fine.test(o.name), cast = o.castShadow && r>=.2 && !small;
    o.getWorldPosition(at);
    const key = [up.uuid,o.material.uuid,+cast,+o.receiveShadow,+small,chunk?Math.floor(at.x/chunk):0,o.geometry.attributes.color?1:0].join();
    let heap = heaps.get(key);
    if(!heap) heaps.set(key,heap={up,material:o.material,cast,receive:o.receiveShadow,small,grain:0,list:[]});
    heap.list.push(o); heap.grain = Math.max(heap.grain,r);
  });
  let joined = 0;
  for(const {up,material,cast,receive,small,grain,list} of heaps.values()){
    if(list.length<2 && !list[0].isInstancedMesh) { list[0].castShadow = cast; continue; }
    const g = gather(T), back = up.matrixWorld.clone().invert();
    for(const o of list){
      m.multiplyMatrices(back,o.matrixWorld);
      if(o.isInstancedMesh) for(let i=0;i<o.count;i++){ o.getMatrixAt(i,inst); g.add(o.geometry,inst.premultiply(m),{keep:true}); }
      else g.add(o.geometry,m,{keep:true});
      gone.push(o);
    }
    // The weather on it still goes by each part's own measure.
    const mesh = new T.Mesh(g.build(),edition(material,'-weld',null,s=>{
      s.vertexShader = 'attribute vec3 spot;\n'+s.vertexShader.replace('vLocal=position;','vLocal=spot;');
    }));
    mesh.name = small ? 'welded_fine' : 'welded'; mesh.castShadow = cast; mesh.receiveShadow = receive;
    mesh.userData.grain = grain;
    up.add(mesh); joined++;
  }
  for(const o of gone) o.removeFromParent();
  return [gone.length,joined];
};
// Which nodes of a posed machine move: those that differ between two poses, and
// those its rig names.
REGISTRY.movers = function(root,poses){
  const before = new Map(), set = new Set([root]);
  const note = first=>root.traverse(o=>{
    o.updateMatrix(); const now = o.matrix.elements.join();
    if(first) before.set(o,now); else if(before.get(o)!==now) set.add(o);
  });
  poses.forEach((pose,i)=>{ pose(); note(!i); });
  const walk = (x,depth)=>{
    if(!x || typeof x!=='object' || depth>5) return;
    if(x.isObject3D){ set.add(x); return; }
    if(x.isVector3 || ArrayBuffer.isView(x)) return;
    for(const v of Array.isArray(x)?x:Object.values(x)) walk(v,depth+1);
  };
  root.traverse(o=>walk(o.userData,0));
  // All of a track runs, though none of it does so between those two poses.
  return o=>set.has(o) || !!o.parent?.userData.advance;
};
// The same hide without the faces that ran across a cut: what lay beyond it can
// then go where it likes.
REGISTRY.sever = function(T,man,cuts){
  const kept = REGISTRY.sever.kept ??= new Map();
  const below = name=>{ const out = []; man.userData.rig.bones[name].traverse(b=>out.push(b)); return out; };
  man.traverse(o=>{
    if(!o.isSkinnedMesh) return;
    const id = o.geometry.uuid+cuts.join();
    if(!kept.has(id)){
      const part = new Uint8Array(o.skeleton.bones.length); cuts.forEach((c,i)=>{ for(const b of below(c)){ const k = o.skeleton.bones.indexOf(b); if(k>=0) part[k] = i+1; } });
      const {skinIndex:a,skinWeight:b} = o.geometry.attributes, count = a.count, of = new Uint8Array(count), sum = new Float32Array(cuts.length+1);
      for(let i=0;i<count;i++){ sum.fill(0); for(let k=0;k<4;k++) sum[part[a.getComponent(i,k)]] += b.getComponent(i,k); of[i] = sum.indexOf(Math.max(...sum)); }
      const g = o.geometry.clone(), ia = g.attributes.skinIndex.array, wa = g.attributes.skinWeight.array;
      // Each point hangs wholly on its own side.
      for(let i=0;i<count;i++){ let s = 0; for(let k=0;k<4;k++){ if(part[ia[i*4+k]]!==of[i]) wa[i*4+k] = 0; s += wa[i*4+k]; } const n = g.attributes.skinWeight.normalized; for(let k=0;k<4;k++) wa[i*4+k] = n ? Math.round(wa[i*4+k]/s*(wa.BYTES_PER_ELEMENT===1?255:65535)) : wa[i*4+k]/s; }
      const ix = o.geometry.index.array, left = [];
      for(let i=0;i<ix.length;i+=3) if(of[ix[i]]===of[ix[i+1]] && of[ix[i]]===of[ix[i+2]]) left.push(ix[i],ix[i+1],ix[i+2]);
      g.setIndex(new T.BufferAttribute(ix.constructor.from(left),1)); kept.set(id,g);
    }
    o.geometry = kept.get(id);
  });
};
REGISTRY.knit = function(T,man,key){
  const kits = REGISTRY.knit.kits ??= new Map(), rig = man.userData.rig;
  const cloth = man.getObjectByName('soldier_parka'), {bones,boneInverses} = cloth.skeleton;
  const mag = rig.mag = rig.rifle.getObjectByName('rifle_mag');
  const frames = [...bones,rig.rifle,mag], one = new T.Matrix4();
  const parts = [];
  man.traverse(o=>{ if(o.isMesh && !o.userData.apart) parts.push(o); });
  if(!kits.has(key)){
    const bind = boneInverses.map(m=>m.clone().invert()), groups = new Map(), all = gather(T);
    for(const o of parts){
      let hang, m = new T.Matrix4(); const geo = o.geometry;
      if(o.isSkinnedMesh){
        const {skinIndex:a,skinWeight:b} = geo.attributes;
        hang = i=>[[a.getX(i),a.getY(i),a.getZ(i),a.getW(i)],[b.getX(i),b.getY(i),b.getZ(i),b.getW(i)]];
      } else {
        // Up to the bone it is fixed to.
        let up = o; const chain = [];
        while(!frames.includes(up)){ up.updateMatrix(); chain.push(up.matrix); up = up.parent; }
        const k = frames.indexOf(up);
        if(k<bones.length) m.copy(bind[k]);
        for(const c of chain.reverse()) m.multiply(c);
        hang = ()=>[[k,0,0,0],[1,0,0,0]];
      }
      if(!groups.has(o.material)) groups.set(o.material,gather(T));
      groups.get(o.material).add(geo,m,{hang});
      all.add(geo,m,{hang,tone:o.material.color});
    }
    const small = coarsen(all.out,.034), far = coarsen(all.out,.075);
    kits.set(key,{near:[...groups.values()].map(g=>g.build()),mid:all.build(small),far:all.build(far)});
  }
  const kit = kits.get(key), mats = [...new Set(parts.map(o=>o.material))];
  const plain = edition(cloth.material,'-figure'+key,m=>{ m.color.setScalar(1); m.vertexColors = true; },shader=>{
    // On a triangle smaller than a pixel the colour is read beside it, and may be less than black.
    shader.fragmentShader = shader.fragmentShader.replace('#include <color_fragment>','diffuseColor.rgb*=clamp(vColor.rgb,0.,1.);');
  });
  const skeleton = new T.Skeleton(frames,[...boneInverses,one,one]);
  const round = new T.Sphere(new T.Vector3(0,.7,0),2.1);
  // Blood shows where he was hit: each man brings his own spots to the shared cloth.
  const clean = Array.from({length:5},()=>new T.Vector4(0,-9,0,0));
  man.userData.stains = clean; man.userData.rest = Object.fromEntries(bones.map((b,i)=>[b.name,new T.Vector3().setFromMatrixPosition(one.copy(boneInverses[i]).invert())])); one.identity();
  const stained = mat=>{
    const m = edition(mat,'-stained',m=>{ m.userData.stains = {value:clean}; },shader=>{
      shader.uniforms.stains = m.userData.stains;
      shader.vertexShader = 'varying vec3 restAt;\n'+shader.vertexShader.replace('#include <begin_vertex>','#include <begin_vertex>\n restAt=position;');
      shader.fragmentShader = 'varying vec3 restAt; uniform vec4 stains[5];\n'+shader.fragmentShader.replace('#include <emissivemap_fragment>',`
        #include <emissivemap_fragment>
        for(int i=0;i<5;i++) if(stains[i].w>0.){
          vec3 off=restAt-stains[i].xyz; off.y*=off.y<0.?.62:1.25;
          float ragged=.35*sin(restAt.x*61.+restAt.y*37.)*sin(restAt.y*53.-restAt.z*47.)+.2*sin(restAt.y*131.+restAt.x*97.);
          float wet=1.-smoothstep(.55,1.,length(off)/stains[i].w+.32*ragged);
          diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.085,.006,.005),wet*.93); roughnessFactor=mix(roughnessFactor,.34,wet*.8);
        }`);
    });
    return m;
  };
  const hide = (geo,mat0,name)=>{
    const mat = stained(mat0), mesh = new T.SkinnedMesh(geo,mat);
    mesh.onBeforeRender = (r,s,c,g,used)=>{ if(used.userData.stains && used.userData.stains.value!==man.userData.stains){ used.userData.stains.value = man.userData.stains; used.uniformsNeedUpdate = true; } };
    mesh.name = name; mesh.castShadow = mesh.receiveShadow = true; mesh.boundingSphere = round;
    man.add(mesh); mesh.bind(skeleton,one);
    return mesh;
  };
  const grades = [kit.near.map((g,i)=>hide(g,mats[i],'soldier_whole')),[hide(kit.mid,plain,'soldier_coarse')],[hide(kit.far,plain,'soldier_figure')]];
  for(const o of parts) o.removeFromParent();
  // `tall`: how many pixels a metre is where he stands.
  man.userData.grade = tall=>{
    const g = tall>150 ? 0 : tall>42 ? 1 : 2;
    if(rig.mag) rig.mag.scale.setScalar(rig.mag.visible?1:1e-4);
    rig.rifle.scale.setScalar(rig.rifle.visible?1:1e-4);
    if(g===man.userData.shown) return;
    man.userData.shown = g;
    grades.forEach((list,i)=>list.forEach(o=>{o.visible = i===g;}));
  };
  man.userData.grade(100);
  return kit;
};
