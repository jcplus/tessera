REGISTRY.valley = function(T,M) {
  const {field,size} = REGISTRY.basin;
  const clamp = v=>Math.max(0,Math.min(1,v));
  const bell  = v=>Math.exp(-v*v);
  const smooth = t=>clamp(t)**2*(3-2*clamp(t));
  const roadZ = x=>-78+Math.sin(x*.011)*14+Math.cos(x*.0055)*6;
  const bridgeX = -252;

  function relief(x,z) {
    const u = clamp(.5+x/720)*(size-1), v = clamp(.5+z/520)*(size-1);
    const i = Math.min(size-2,Math.floor(u)), j = Math.min(size-2,Math.floor(v));
    const a = smooth(u-i), b = smooth(v-j);
    const row = k=>field[k*size+i]*(1-a)+field[k*size+i+1]*a;
    return .01*((1-b)*row(j)+b*row(j+1));
  }

  function lay(x,z) {
    const d = z-roadZ(x), r = Math.abs(d);
    const h = relief(x,z);
    const channel = 3.4*bell((x-bridgeX)/5.4)*(1-smooth((d-12)/8))+
      2.7*bell((d+30)/6)*bell((x-bridgeX)/32);
    const t = smooth((r-10)/26);
    const wave = Math.sin(x*.34+z*.75)+.44*Math.sin(z*2.1-x*.53);
    const bank = (1.12+.16*wave+.17*Math.cos(x*.42))*bell((r-8.4-h*.08)/1.47);
    const reliefDetail = smooth((r-10)/16)*(.115*relief(1.9*x,1.8*z)+.058*wave);
    const ripple = .051*Math.sin(1.33*x+.86*d)+.032*Math.sin(2.57*x-1.48*d)+.018*Math.cos(3.47*x+2.03*d);
    const floor = ripple*(1-smooth((r-5)/3))+reliefDetail+bank+.04*wave*smooth((r-5)/3)-channel;
    if (d<0) {
      const far = smooth((r-32)/104);
      return floor+t*(.41*h+.16*wave)+far*(10+1.72*h+3*Math.sin(x*.054));
    }
    const ridge = smooth((r-14)/52);
    const cut = [-96,-24,34].reduce((v,q)=>v+bell((x-q)/11),0);
    return floor+t*(.51*h+.16*wave)+ridge*(17-2.5*cut+1.5*Math.sin(x*.056))+
      smooth((r-125)/105)*(58+3*h);
  }

  // Where shells went in: a bowl, the lip thrown up round it, and beyond that
  // the ground as it was. Everything that asks for the ground gets it with these.
  const pits = [], PITS = 26, reach = 2.5;
  function dent(x,z){
    let h=0;
    for(const p of pits){
      const dx=x-p.x, dz=z-p.z, rr=dx*dx+dz*dz;
      if(rr>=p.far*p.far) continue;
      const r=Math.sqrt(rr), a=Math.atan2(dz,dx);
      const q=r/p.r*(1+.10*Math.sin(3*a+p.s)+.07*Math.sin(7*a+2.3*p.s)+.045*Math.sin(13*a+4.1*p.s));
      const crumb=.045*Math.sin(x*6.1+p.s)*Math.sin(z*7.3)+.03*Math.sin(x*13.7-z*11.9);
      const bowl=q<1?-p.deep*(1-q*q)**.85*(1+.12*Math.sin(5*a+p.s)):0;
      const lip=p.deep*.34*bell((q-1.14)/.25)*(1+.38*Math.sin(9*a+p.s)+.22*Math.sin(17*a));
      h+=(bowl+lip+crumb*bell((q-.7)/.8))*(1-smooth((r/p.far-.66)/.34));
    }
    return h;
  }
  const terrainHeight=(x,z)=>pits.length?lay(x,z)+dent(x,z):lay(x,z);
  const rockBed=(x,z)=>pits.length?bed(x,z)+dent(x,z):bed(x,z);

  // The central tyre lanes get 5 cm transverse spacing rather than 29 cm.
  // Six longitudinal cells are subdivided around the viewing point. The extra
  // rows terminate in triangle fans sewn into the same heightfield, not decals.
  const focusStep = 1.7, nx = 408, stride = nx+1, subdivisions = 42;
  const offsets = [];
  function band(a,b,steps) {
    for(let i=0;i<steps;i++) offsets.push(a+(b-a)*i/steps);
  }
  band(-261,-17,27);
  band(-17,-15,4);
  band(-15,-12.6,24);
  band(-12.6,-2.4,14);
  const first = offsets.length;
  band(-2.4,2.4,93);
  const last = offsets.length;
  band(2.4,3.4,11);
  band(3.4,12,12);
  offsets.push(12,21,29,36,42,46,50,56,58.7,64.7,70,76,87,101,118,140,168,199,230);
  offsets.push(261);
  let recenter = ()=>{};
  function detailGrid(builder) {
    const original = new Uint32Array(builder.indices);
    const base     = builder.positions.length/3;
    const start    = original.length;
    const extra    = (last-first+1)*6*(subdivisions-1);
    for(let k=0;k<extra;k++) {
      builder.vertex(0,0,0,0,0);
      builder.face(0,0,0).face(0,0,0);
    }
    const mesh = builder.build();
    const pos  = mesh.attributes.position, uv = mesh.attributes.uv;
    const index = mesh.index.array;
    let previous = -1;
    recenter = x=>{
      const left=Math.max(0,Math.min(nx-6,Math.round(x/focusStep)+nx/2-3));
      if(left===previous) return;
      previous=left;
      index.set(original);
      let v=base, tail=start;
      function tri(a,b,c){index[tail++]=a;index[tail++]=b;index[tail++]=c;}
      for(let i=left;i<left+6;i++){
        let above=null;
        for(let j=first;j<=last+1;j++){
          const l=j*stride+i, r=l+1, a=l-stride, b=a+1;
          let at=((j-1)*nx+i)*6;
          let row=null;
          if(j<=last) {
            row=[l];
            for(let k=1;k<subdivisions;k++){
              const wx=(i-nx/2+k/subdivisions)*focusStep;
              const z=roadZ(wx)+offsets[j];
              pos.setXYZ(v,wx,lay(wx,z),z);
              uv.setXY(v,wx,offsets[j]);
              row.push(v++);
            }
            row.push(r);
          }
          // Preserve the original winding, including the two transition strips.
          const emit=(aa,bb,cc)=>{
            if(at<((j-1)*nx+i+1)*6){index[at++]=aa;index[at++]=bb;index[at++]=cc;}
            else tri(aa,bb,cc);
          };
          if(!above){
            emit(a,r,b);
            for(let k=0;k<subdivisions;k++) emit(a,row[k],row[k+1]);
          } else if(!row){
            emit(l,r,a);
            for(let k=0;k<subdivisions;k++) emit(above[k],r,above[k+1]);
          } else {
            for(let k=0;k<subdivisions;k++){
              emit(above[k],row[k],above[k+1]);
              emit(above[k+1],row[k],row[k+1]);
            }
          }
          above=row;
        }
      }
      if(tail!==index.length || v!==pos.count) throw Error('Road refinement mismatch');
      for(const attr of [pos,uv]){
        attr.clearUpdateRanges();
        attr.addUpdateRange(base*attr.itemSize,extra*attr.itemSize);
        attr.needsUpdate=true;
      }
      mesh.index.needsUpdate=true;
    };
    recenter(-120);
    mesh.computeVertexNormals();
    return mesh;
  }

  // Interpolate the same diagonals as the coarse valley mesh outside the wheel lanes.
  function bed(x,z) {
    const left = focusStep*Math.floor(x/focusStep), right = left+focusStep;
    const u = (x-left)/focusStep;
    const d = z-(1-u)*roadZ(left)-u*roadZ(right);
    const j = offsets.findIndex(h=>h>=d);
    if(j<1) return lay(x,z);
    const lo = offsets[j-1], hi = offsets[j];
    const v = (d-lo)/(hi-lo);
    const height = (s,h)=>lay(s,roadZ(s)+h);
    return u+v<1 ? (1-u-v)*height(left,lo)+u*height(right,lo)+v*height(left,hi)
      : (u+v-1)*height(right,hi)+(1-u)*height(left,hi)+(1-v)*height(right,lo);
  }
  const contact = Array.from({length:9},()=>new T.Vector4(-500,0,1,0));
  const driftTime = {value:0};
  const holes = Array.from({length:PITS},()=>new T.Vector3()), dugOut = {value:0};
  // x = leading contact, y = half gauge, z = tread width, w = lug spacing.
  const footprints = {ifv:[2.28,1.36,.45,.162],scout:[1.32,.68,.36,.19],
    cmdapc:[3.1,1.30,.64,.24],supertank:[3.8,1.58,.82,.29],
    truck:[2.88,1.30,.45,.178],ammotruck:[2.88,1.30,.45,.178]};
  const tread = contact.map(()=>new T.Vector4(-500,1,.45,.2));
  const lamps = contact.map(()=>new T.Vector4());
  const burns = Array.from({length:22},()=>new T.Vector3());
  let burnt = 0;
  // Soot on the snow itself, so that it follows every rut and crest.
  const scorch = (pos,radius)=>burns[burnt++%burns.length].set(pos.x,pos.z,radius);
  function imprint(column,thermal,camera) {
    if(camera){
      const ray=camera.getWorldDirection(new T.Vector3());
      const range=Math.min(26,camera.position.y/Math.max(.09,-ray.y));
      recenter(camera.position.x+ray.x*range);
    }
    column.forEach((e,i)=>{
      const [front,gauge,width,pitch] = footprints[e.type];
      const [lateral,,nose] = lighting[e.type];
      contact[i].set(e.x,e.z-roadZ(e.x),e.type==='scout' ? .49 : 1,1);
      const spacing = e.tracks?.[0]?.userData.runningGear.pitch || pitch;
      tread[i].set(e.x+front,gauge,width,spacing);
      lamps[i].set(lateral,nose,e.alive && !thermal ? 1 : 0,e.x-front);
    });
  }
  // Sew three 12 cm pressure grids into the ridge. No overlay or duplicate surface.
  function ground() {
    const builder  = new M.MeshBuilder();
    const boundary = [];
    const nz=offsets.length-1;
    for (let j=0;j<=nz;j++) {
      const d=offsets[j];
      for (let i=0;i<=nx;i++) {
        const x = (i-nx/2)*focusStep;
        const z = roadZ(x)+d;
        const k = builder.vertex(x,lay(x,z),z,x,d);
        if (i&&j) builder.face(k-stride-1,k-1,k-stride).face(k-stride,k-1,k);
        if (i && (!j || j===nz)) boundary.push([k-1,k]);
        if (j && (!i || i===nx)) boundary.push([k-stride,k]);
      }
    }
    const mat = new T.MeshStandardMaterial({roughness:.97});
    mat.onBeforeCompile = shader=>{
      shader.uniforms.contact = {value:contact};
      shader.uniforms.tread = {value:tread};
      shader.uniforms.lamps = {value:lamps};
      shader.uniforms.burns = {value:burns};
      shader.uniforms.holes = {value:holes};
      shader.uniforms.dugOut = dugOut;
      shader.uniforms.driftTime = driftTime;
      shader.uniforms.drift = {value:REGISTRY.weatherMap};
      const uniforms = 'varying vec3 dirt; varying float crustHeight; varying vec2 grade; varying vec2 lane; uniform vec4 contact[9],tread[9],lamps[9];\n';
      // Shared signed cross section: flat compacted bed, steep sidewall,
      // narrow crest and a long outer slope. Only tread recesses collect dirt.
      const section = `
        vec4 snowPress(vec2 point,float filterWidth) {
          if(point.y>4. || point.y < -16.) return vec4(0.);
          float bed=0.,bank=0.,stamp=0.,depth=0.;
          for(int i=0;i<9;i++){
            vec4 t=tread[i];
            float behind=t.x-point.x;
            if(behind<-.18) continue;
            float id=float(i);
            float meander=.46*(sin(.047*point.x+2.38*id)-sin(.047*contact[i].x+2.38*id))
                         +.183*(sin(.129*point.x+.73*id)-sin(.129*contact[i].x+.73*id))
                         +.067*(sin(.243*point.x+1.91*id)-sin(.243*contact[i].x+1.91*id));
            float crossTrack=abs(point.y-contact[i].y-meander)-t.y;
            if(abs(crossTrack)>t.z*.5+.49) continue;
            float clod=.5+.32*sin(point.x*8.2+point.y*6.3+id)+.18*cos(14.*point.x-9.*point.y);
            float offset=point.x+1.71*point.y+3.3*id;
            float patchiness=.52*sin(offset*1.51)+.29*sin(offset*3.35+point.y)+.19*cos(offset*.77);
            float wave=sin(4.8*point.x+8.*t.y+point.y*3.1)+.54*sin(12.5*point.x+4.*point.y)+.71*(clod-.5);
            float edge=abs(crossTrack)-t.z*.5+.032*patchiness+.018*wave+.009*sin(14.*point.x+point.y*16.);
            float hit=smoothstep(-.1,.23,behind);
            float cut=(1.-smoothstep(-.068,.064,edge))*hit;
            float berm=smoothstep(-.021,.134,edge)*(1.-smoothstep(.11,.43+.082*patchiness+.026*wave,edge));
            float chunks=.79+.26*clod+.095*wave+.075*sin(15.*point.x+13.*point.y+wave);
            bank=max(bank,hit*berm*chunks*(.92+.35*patchiness));
            bed=max(bed,cut);
            depth=max(depth,cut*(.201+.057*t.z+.014*wave));
            float across=crossTrack/t.z;
            float phase=point.x/t.w+(t.z>.5 || i<2 ? .065*sign(across) : 1.05*abs(across)-.14*sign(across));
            float lug=1.-smoothstep(.105,.29,abs(fract(phase)-.5));
            if(t.z<.5 && i>=2) lug*=smoothstep(.006,.062,abs(across));
            float clear=1.-smoothstep(.24,.74,filterWidth/t.w);
            float relief=mix(.32,lug,clear)*(.54+.46*smoothstep(-.7,.53,patchiness+.42*(clod-.5)));
            stamp=mix(stamp,relief*smoothstep(.74,1.,cut),cut);
          }
          bank*=1.-smoothstep(.04,.86,bed);
          return vec4(.186*bank-depth-.026*stamp,bed,bank,stamp);
        }
      `;
      shader.vertexShader = uniforms+'attribute vec3 dug;\n'+section+shader.vertexShader.replace('#include <begin_vertex>',`
        #include <begin_vertex>
        lane=uv; dirt=dug;
        vec4 profile=snowPress(lane,0.);
        transformed.y+=profile.x;
        crustHeight=profile.x;
        grade=vec2(0.);
        if(profile.y+profile.z>0.){
          vec2 h=vec2(.024,0.);
          grade.x=(snowPress(lane+h,0.).x-snowPress(lane-h,0.).x)/.048;
          grade.y=(snowPress(lane+h.yx,0.).x-snowPress(lane-h.yx,0.).x)/.048;
        }
      `);
      shader.fragmentShader = uniforms+section+'uniform vec3 burns[22],holes['+PITS+']; uniform int dugOut; uniform float driftTime; uniform sampler2D drift;\n'+shader.fragmentShader.replace('#include <normal_fragment_maps>',`
        #include <normal_fragment_maps>
        vec4 driftA=texture2D(drift,lane*vec2(.006,.014));
        vec4 driftB=texture2D(drift,lane*vec2(.041,.058)+.19*driftA.rb);
        vec4 driftC=texture2D(drift,lane*1.32);
        float d=abs(lane.y+.14*(driftA.b-.5)+.035*driftB.a);
        float path=1.-smoothstep(5.7,7.9,d);
        vec4 press=snowPress(lane,fwidth(lane.x));
        float tracks=press.y,ridge=press.z,groove=press.w,pool=0.;
        for(int i=0;i<9;i++){
          vec2 q=lane-contact[i].xy;
          float dist=q.x-lamps[i].y;
          float spread=.32+.196*max(0.,dist);
          float across=(abs(q.y)-lamps[i].x)/spread;
          pool+=lamps[i].z*exp(-across*across)*smoothstep(.3,3.4,dist)*(1.-smoothstep(3.,15.,dist));
        }
        float n=dot(driftA-.5,vec4(.08,.055,.045,.05))+dot(driftB-.5,vec4(.044,.046,.027,.018));
        vec3 snow=mix(vec3(.401,.429,.49),vec3(.465,.487,.537),path)+.57*n+.025*(driftC.g-.5);
        float filled=smoothstep(.28,.79,.69*driftB.b+.31*driftC.g);
        vec2 wallUV=lane+crustHeight*vec2(.17,.62);
        vec4 granules=texture2D(drift,wallUV*4.6);
        vec4 crumbs=texture2D(drift,wallUV*1.82+.04*driftC.rg);
        float floorOnly=smoothstep(.95,.999,tracks)*(1.-smoothstep(.25,.86,length(grade)))*smoothstep(.174,.214,-crustHeight);
        float grime=.082*floorOnly*groove*(.52+.57*granules.a)*(1.-.28*filled);
        snow*=1.-floorOnly*(.062+.034*driftB.g+.071*groove);
        snow=mix(snow,vec3(.186,.123,.073),grime);
        snow+=.029*tracks*(1.-floorOnly);
        snow+=.047*(granules.b-.5)+.029*(granules.a-.5);
        snow=mix(snow,vec3(.569,.61,.698)*(.94+.11*driftB.r),smoothstep(.04,.65,ridge));
        vec4 spindriftLight=texture2D(drift,lane*.021+vec2(.16,-.009)*driftTime);
        totalEmissiveRadiance+=vec3(.015,.014,.012)*pool*(.43+.67*spindriftLight.r);
        roughnessFactor=mix(roughnessFactor,.985,clamp(tracks+ridge,0.,1.));
        snow+=(.049*tracks+.087*ridge)*(granules.g+crumbs.a-1.);
        snow+=.085*ridge*(crumbs.g-.5);
        snow+=.06*ridge*(granules.r-.5);
        float slope=.154*cos(lane.x*.011)-.033*sin(lane.x*.0055);
        vec3 surface=normalize(mat3(viewMatrix)*vec3(slope*grade.y-grade.x,1.,-grade.y));
        vec2 grad=vec2(dFdx(groove),dFdy(groove));
        float pressed=smoothstep(.001,.22,tracks+ridge);
        normal=normalize(mix(normal,surface,pressed)+vec3(grad*.29*floorOnly,0.)+(.068+.204*pressed)*(granules.rgb-.5));
        vec4 spindrift=texture2D(drift,lane*vec2(.009,.033)+vec2(.072,-.013)*driftTime);
        snow+=.018*(spindrift.g-.5)+.012*(spindrift.b-.5);
        float up=mix(normalize(normal*mat3(viewMatrix)).y,1.,pressed);
        vec4 scree=texture2D(drift,lane*.245+.069*driftB.rg);
        float veins=abs(fract(lane.y*.7+.76*scree.r+driftA.b)-.5);
        vec3 shale=mix(vec3(.045,.056,.069),vec3(.205,.217,.236),scree.b)*(.62+.57*smoothstep(.013,.105,veins));
        diffuseColor.rgb=mix(shale,snow,smoothstep(.54,.86,up+n+.15*(scree.g-.5)));
        vec2 place=vec2(lane.x,lane.y-78.+14.*sin(.011*lane.x)+6.*cos(.0055*lane.x));
        float soot=0.;
        for(int i=0;i<22;i++){
          vec2 q=place-burns[i].xy; float reach=burns[i].z;
          if(reach<=0. || dot(q,q)>reach*reach*1.7) continue;
          float r=length(q)/reach; vec2 w=q/max(.001,length(q));
          // Thrown outwards: it lies in rays, thick in the middle, in flecks at the rim.
          float ray=texture2D(drift,w*.17+burns[i].xy*.013).g;
          soot=max(soot,smoothstep(1.08,.12,r+.85*(ray-.5)*r+.75*(driftB.g-.5)+.55*(driftC.r-.5)*r));
        }
        // The old ground is gone where a shell went in; the bowl has its own.
        if(dirt.z<.5) for(int i=0;i<dugOut;i++){ vec2 q=place-holes[i].xy; if(dot(q,q)<holes[i].z) discard; }
        diffuseColor.rgb=mix(diffuseColor.rgb,mix(vec3(.05,.047,.047),vec3(.17,.16,.16),driftC.b),.88*soot);
        normal=normalize(normal+.12*(driftC.rgb-.5)+.11*(driftB.rgb-.5));
        if(dirt.x>.004){
          // Frozen earth, black where it is fresh, with broken crust in it.
          vec4 c1=texture2D(drift,place*.29), c2=texture2D(drift,place*1.35+c1.rg*.1), c3=texture2D(drift,place*5.1);
          float bare=smoothstep(.34,.60,dirt.x+.62*(c1.g-.5)+.46*(c2.r-.5)+.20*(c3.g-.5));
          vec3 earth=mix(vec3(.013,.010,.0085),vec3(.066,.050,.040),clamp(.9*c2.b+.7*(c3.r-.5),0.,1.));
          earth=mix(earth,vec3(.40,.43,.49),.8*smoothstep(.62,.70,c2.a+.5*(c1.b-.5))*(1.-.6*dirt.y));
          earth*=1.-.50*dirt.y;
          diffuseColor.rgb=mix(diffuseColor.rgb,earth,bare);
          normal=normalize(normal+bare*(.80*(c2.rgb-.5)+.26*(c3.rgb-.5)));
        }
      `);
    };
    const mesh = new T.Mesh(detailGrid(builder),mat);
    mesh.geometry.setAttribute('dug',new T.BufferAttribute(new Uint8Array(mesh.geometry.attributes.position.count*4),4,true));
    crust=mat;
    mesh.name = 'wind_scoured_valley';
    mesh.receiveShadow = true;
    mesh.userData.openEdges = {boundary,reason:'Height field perimeter beyond playable valley'};
    return mesh;
  }
  // The bowls share the material of the snow, so that they take the same light,
  // the same tracks and the same soot. Room for all of them is made beforehand.
  const RINGS=30, ROUND=72;
  let bowl=null, crust=null;
  function bowls(mat=crust){
    const each=(RINGS+1)*ROUND, geo=new T.BufferGeometry(), index=[];
    for(const [name,size,kind] of [['position',3,Float32Array],['normal',3,Float32Array],['uv',2,Float32Array],['dug',3,Float32Array]])
      geo.setAttribute(name,new T.BufferAttribute(new kind(each*PITS*size),size));
    for(let p=0;p<PITS;p++) for(let i=0;i<RINGS;i++) for(let k=0;k<ROUND;k++){
      const a=p*each+i*ROUND+k, b=p*each+i*ROUND+(k+1)%ROUND; index.push(a,b,a+ROUND,b,b+ROUND,a+ROUND);
    }
    geo.setIndex(index); geo.setDrawRange(0,0);
    bowl=new T.Mesh(geo,mat); bowl.name='shell_craters'; bowl.receiveShadow=true; bowl.frustumCulled=false;
    return bowl;
  }
  function crater(x,z,r){
    if(pits.length>=PITS) return null;
    const p={x,z,r,far:r*reach,deep:r*.50,s:(x*12.9+z*7.7)%6.28}, slot=pits.length, each=(RINGS+1)*ROUND, geo=bowl.geometry, e=.12;
    // The slope of the hillside is read across a wider step than the bowl's own.
    pits.push(p);
    const {position,normal,uv,dug}=geo.attributes;
    for(let i=0;i<=RINGS;i++) for(let k=0;k<ROUND;k++){
      const v=slot*each+i*ROUND+k, a=6.283185*k/ROUND, u=i/RINGS, l=p.far*(u<.6?u/.6*.55:.55+(u-.6)/.4*.45), px=x+Math.cos(a)*l, pz=z+Math.sin(a)*l, d=dent(px,pz);
      position.setXYZ(v,px,bed(px,pz)+d-(i===RINGS?.03:0),pz);
      const gx=(bed(px+1.2,pz)-bed(px-1.2,pz))/2.4+(dent(px+e,pz)-dent(px-e,pz))/(2*e), gz=(bed(px,pz+1.2)-bed(px,pz-1.2))/2.4+(dent(px,pz+e)-dent(px,pz-e))/(2*e), n=Math.hypot(gx,1,gz);
      normal.setXYZ(v,-gx/n,1/n,-gz/n);
      uv.setXY(v,px,pz-roadZ(px));
      const q=l/r;
      dug.setXYZ(v,q<1.15?1:Math.max(0,1-(q-1.15)/1.15),clamp(-d/p.deep),1);
    }
    for(const t of [position,normal,uv,dug]){ t.addUpdateRange(slot*each*t.itemSize,each*t.itemSize); t.needsUpdate=true; }
    geo.setDrawRange(0,pits.length*RINGS*ROUND*6);
    holes[slot].set(x,z,(p.far*.965)**2); dugOut.value=pits.length;
    return p;
  }
  return {terrainHeight,rockBed,pits,crater,bowls,tread,roadZ,bridgeX,ground,contact,driftTime,imprint,scorch,recenter:x=>recenter(x)};
};
