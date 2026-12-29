// Smoke and flame worked out by the fire engine (tools/bake-fire.py): each kind
// is a run of boxes of air that every event shares, told apart by its age, its
// size and a grain of its own.
function combustionField(T){
  const n=64, rng=makeRng(75623);
  const cells=new Uint8Array(n*n*n*4);
  for(let i=0;i<cells.length;i++) cells[i]=rng()*256;
  const map=new T.Data3DTexture(cells,n,n,n);
  map.format=T.RGBAFormat;
  map.wrapS=map.wrapT=map.wrapR=T.RepeatWrapping;
  map.minFilter=map.magFilter=T.LinearFilter;
  map.needsUpdate=true;
  return map;
}

// Unpacks one kind. Red: smoke, green: how brightly it burns, blue: the light
// of the fire on the smoke about it, alpha: how much of the sky it sees.
async function fireFrames(T,pack,step){
  const raw=Uint8Array.from(atob(pack.data),c=>c.charCodeAt(0));
  const flat=new Uint8Array(await new Response(new Blob([raw]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer());
  const [nx,ny,nz]=pack.cells, cells=nx*ny*nz, count=pack.times.length;
  const tall=pack.size[1]/ny;
  const out=[];
  const gx=Math.ceil(nx/4),gy=Math.ceil(ny/4),gz=Math.ceil(nz/4);
  const ease=(a,b,x)=>{const t=Math.min(1,Math.max(0,(x-a)/(b-a)));return t*t*(3-2*t);};
  // Heat and flame together, once for each pair of their coarse steps.
  const burn=new Uint8Array(64*64);
  for(let h=0;h<64;h++) for(let f=0;f<64;f++){
    const heat=h/63*pack.heat, flame=f/63;
    burn[h*64+f]=255*Math.min(1,.68*ease(.14,.58,heat)+.66*flame*ease(.05,.3,heat));
  }
  for(let k=0;k<count;k++){
    if(k) for(let part=0;part<3;part++){
      const at=(part*count+k)*cells;
      for(let i=0;i<cells;i++) flat[at+i]+=flat[at-cells+i];
    }
    const data=new Uint8Array(cells*4), glow=new Float32Array(gx*gy*gz);
    const smoke=k*cells, heat=(count+k)*cells, flame=(2*count+k)*cells;
    for(let z=0,i=0;z<nz;z++) for(let y=0;y<ny;y++) for(let x=0;x<nx;x++,i++){
      const e=burn[(flat[heat+i]>>2)*64+(flat[flame+i]>>2)];
      data[i*4]=flat[smoke+i];
      data[i*4+1]=e;
      if(e) glow[((z>>2)*gy+(y>>2))*gx+(x>>2)]+=e/64;
    }
    for(let z=0;z<nz;z++) for(let x=0;x<nx;x++){
      let over=0;
      for(let y=ny-1;y>=0;y--){
        const i=(z*ny+y)*nx+x, r=data[i*4]/255;
        over+=r*r*pack.dark*tall;
        data[i*4+3]=255*Math.exp(-.16*over);
      }
    }
    // Two rounds of spreading over the coarse grid, then back to every cell.
    let a=glow,b=new Float32Array(a.length);
    for(let round=0;round<2;round++) for(const step of [1,gx,gx*gy]){
      for(let i=0;i<a.length;i++) b[i]=.5*a[i]+.25*((a[i-step]||0)+(a[i+step]||0));
      [a,b]=[b,a];
    }
    const at=(x,y,z)=>a[(Math.min(gz-1,z)*gy+Math.min(gy-1,y))*gx+Math.min(gx-1,x)];
    for(let z=0,i=0;z<nz;z++) for(let y=0;y<ny;y++) for(let x=0;x<nx;x++,i++){
      if(!data[i*4]) continue;
      const u=Math.max(0,(x-1.5)/4),v=Math.max(0,(y-1.5)/4),w=Math.max(0,(z-1.5)/4);
      const X=u|0,Y=v|0,Z=w|0,fx=u-X,fy=v-Y,fz=w-Z;
      const row=(j,m)=>at(X,Y+j,Z+m)*(1-fx)+at(X+1,Y+j,Z+m)*fx;
      data[i*4+2]=Math.min(255,2.2*((row(0,0)*(1-fy)+row(1,0)*fy)*(1-fz)+(row(0,1)*(1-fy)+row(1,1)*fy)*fz));
    }
    const map=new T.Data3DTexture(data,nx,ny,nz);
    map.format=T.RGBAFormat;
    map.minFilter=map.magFilter=T.LinearFilter;
    map.needsUpdate=true;
    out.push(map);
    // Leaves the page free to draw in between.
    if(k%3===2) await step(k+1,count);
  }
  return {...pack,maps:out};
}

const burnFragment=`
  precision highp sampler3D;
  uniform sampler2D sceneDepth; uniform vec4 lensAt;
  uniform sampler3D noiseField,previous,current;
  uniform float blendTime,age,seed,thermal,quality,fade,lean,flip,rise,start;
  uniform vec3 origin,low,span,centre,extent;
  uniform float unit,churn,tick;
  uniform vec3 dim,bright,thin,veil;
  varying vec3 exitPoint;
  vec4 grainAt(vec3 p){return textureLod(noiseField,p/64.+seed,0.);}
  vec4 airAt(vec3 c){return mix(textureLod(previous,c,0.),textureLod(current,c,0.),blendTime);}
  void main(){
    vec3 rd=normalize(exitPoint-cameraPosition);
    vec3 rc=centre-cameraPosition;
    vec3 inv=1./(rd+vec3(.000001));
    vec3 a=(rc-extent)*inv,b=(rc+extent)*inv;
    vec3 front=min(a,b),back=max(a,b);
    float entry=max(0.,max(max(front.x,front.y),front.z));
    float endD=min(min(back.x,back.y),back.z);
    // Up to whatever stands in it or behind it.
    float raw=textureLod(sceneDepth,gl_FragCoord.xy*lensAt.xy,0.).r;
    float ahead0=lensAt.z*lensAt.w/(lensAt.w-raw*(lensAt.w-lensAt.z));
    if(raw>0. && raw<1.) endD=min(endD,ahead0/max(.05,-dot(rd,vec3(viewMatrix[0][2],viewMatrix[1][2],viewMatrix[2][2]))));
    if(endD<=entry) discard;
    float ds=(endD-entry)/quality;
    // Another scatter each frame: what is left of the steps reads as grain.
    vec2 dot2=fract(gl_FragCoord.xy*vec2(.4438,.3947)+tick*vec2(.7548,.5698)); dot2+=dot(dot2,dot2.yx+19.19);
    float jitter=fract((dot2.x+dot2.y)*dot2.x*7.13);
    float ds0=ds, d=entry+ds*jitter;
    float first=endD, trans=1.;
    vec3 rgb=vec3(0.);
    vec3 texel=1./span;
    for(int i=0;i<140;i++,d+=ds){
      if(d>endD || trans<.015) break;
      // In the metres and the lee of the box the engine worked in.
      vec3 p=(cameraPosition+rd*d-origin)/unit;
      p.x+=lean*p.y*p.y;
      p.x*=flip;
      vec3 cell=(p-low)*texel;
      if(any(lessThan(cell,vec3(0.))) || any(greaterThan(cell,vec3(1.)))) continue;
      vec3 st=p-vec3(0.,rise,0.);
      vec4 n=grainAt(st*1.05);
      vec4 m=grainAt(st*2.6+1.3*n.gbr);
      // Rolls the size of a lorry, that grow as the cloud does, then smaller ones.
      vec4 big=grainAt(st*.31+vec3(.17,.05,.41));
      vec4 mid=grainAt(st*.62+1.1*big.gbr);
      vec3 push=(big.rgb-.5)*churn*1.5+(mid.gbr-.5)*churn*.95+(n.rgb-.5)*1.25+(m.gbr-.5)*.6;
      // Curls finer than a cell; none where the box ends.
      vec4 air=airAt(cell+push*texel*smoothstep(0.,2.,p.y));
      // Short steps inside, long ones across clear air.
      ds=ds0*(air.g>.2?.3:air.r>.12?.4:1.);
      float pace=ds/unit;
      if(air.r<.012) continue;
      vec4 f=grainAt(st*vec3(6.3,4.4,6.3)+2.*m.rgb);
      float tear=.5*(m.a-.5)+.42*(f.g-.5);
      // Round heads with sharp clefts between them.
      float cleft=1.-abs(2.*mid.a-1.); cleft*=cleft;
      float heads=(.5*cleft+.35*(1.-abs(2.*n.a-1.)))*min(1.,churn*.45);
      air.r=max(0.,air.r-heads*.3*(1.-.5*air.r));
      float rho=max(0.,air.r+tear*(.12+.3*air.r)-.035);
      float edge=min(min(min(cell.x,1.-cell.x),min(cell.z,1.-cell.z)),1.-cell.y);
      rho=40.*rho*rho*smoothstep(0.,.1,edge)*fade;
      // Flame is torn into tongues that run upwards.
      vec4 lick=grainAt(vec3(p.x*2.3,(p.y-6.*age)*1.35,p.z*2.3)+2.6*n.rgb+1.6*mid.gbr);
      float hot=clamp(air.g*1.18-heads*.34+(.62*(lick.r-.5)+.55*tear)*smoothstep(0.,.3,air.g)*(1.-.45*air.g),0.,1.);
      float alpha=1.-exp(-(rho*.62+hot*1.6)*pace);
      if(alpha<.004) continue;
      if(first==endD && alpha>.03) first=d;
      // Thinner towards the light: that side of each billow is lit.
      float ahead=airAt(cell+(push*.8+vec3(.75*flip,1.5,.55))*texel).r;
      float lit=clamp(.5+1.9*(air.r-ahead)+.5*tear,0.,1.);
      float sky=.22+.78*air.a;
      vec3 soot=mix(dim,bright,lit*sky)*(.82+.36*m.b);
      soot=mix(soot,thin,.55*(1.-smoothstep(.04,.3,air.r)));
      // The fire inside shows through what lies about it.
      soot+=vec3(1.7,.62,.14)*air.b*air.b*(.5+.9*(1.-lit))*(.6+.8*m.g)*(1.-.45*air.r);
      vec3 ember=mix(vec3(.42,.06,.012),vec3(1.75,.58,.1),smoothstep(.1,.42,hot));
      ember=mix(ember,vec3(3.1,1.85,.62),smoothstep(.4,.7,hot));
      ember=mix(ember,vec3(4.6,3.7,2.3),smoothstep(.74,1.,hot)*(.45+.55*start));
      vec3 col=mix(soot,ember,smoothstep(.06,.4,hot));
      col+=vec3(3.4,2.7,1.8)*start*start*smoothstep(.1,.6,air.g);
      if(thermal>.5) col=vec3(.42+1.1*hot+.5*air.b+.28*lit);
      rgb+=trans*alpha*col;
      trans*=1.-alpha;
    }
    float opacity=1.-trans;
    if(opacity<.009) discard;
    vec3 body=rgb/opacity;
    // Light gets through blown snow better than the grey of smoke does.
    float haze=thermal>.5?0.:veil.z*smoothstep(veil.x,veil.y,first);
    haze*=1.-.72*smoothstep(.6,1.5,max(body.r,body.g));
    gl_FragColor=vec4(mix(body,vec3(.57,.59,.63),haze),opacity);
  }
`;

// `packs` are the fires it is to know, `veil` how the air between greys them:
// from, to (m) and how much. Each may have tones of its own, and a wind.
REGISTRY.combustion=function(T,scene,step=()=>new Promise(go=>setTimeout(go)),{packs=REGISTRY.fireData,veil=[20,190,.66]}={}){
  const field=combustionField(T);
  // Invisible integration boundary. Only samples inside the density field
  // contribute colour or opacity. Back faces also work inside the plume.
  const view={depth:{value:null},at:{value:new T.Vector4(1,1,.35,950)}};
  const bounds=new T.BoxGeometry(2,2,2);
  const active=[], kinds={};
  // The wind of the valley, which the engine's still air knows nothing of.
  const LEE=.0042;
  const ready=(async()=>{
    for(const [name,pack] of Object.entries(packs)) kinds[name]=await fireFrames(T,pack,(done,count)=>step(name,done,count));
  })();
  let sequence=0;
  const SOOT={dim:[.105,.103,.108],bright:[.33,.335,.352],thin:[.47,.48,.5]};
  function add(point,size,kind,{tone=SOOT,linger=1,drift=0,bare=false,brief=0}={}){
    const dust=kind==='dust', burst=dust||kind==='burst'||kind==='ventBurst';
    const vented=kind==='ventBurst';
    const run=vented?'jet':dust?'dust':burst?'burst':'wreck';
    // Metres here to a metre in the engine. Large fires rise more slowly for
    // their size than small ones, by the square root of it.
    const unit=vented?size*.27:burst?size*.155:.46+.42*size;
    const mesh=new T.Mesh(bounds,null);
    const u={
      previous:{value:field},current:{value:field},blendTime:{value:0},noiseField:{value:field},
      sceneDepth:view.depth,lensAt:view.at,seed:{value:(++sequence*.618034)%1},age:{value:0},thermal:{value:0},quality:{value:48},
      dim:{value:new T.Vector3(...tone.dim)},bright:{value:new T.Vector3(...tone.bright)},thin:{value:new T.Vector3(...tone.thin)},veil:{value:new T.Vector3(...veil)},
      churn:{value:0},tick:{value:0},fade:{value:0},lean:{value:0},rise:{value:0},start:{value:0},flip:{value:burst?(sequence%2?1:-1):-1},unit:{value:unit},
      origin:{value:point.clone()},low:{value:new T.Vector3()},span:{value:new T.Vector3(1,1,1)},
      centre:{value:mesh.position},extent:{value:mesh.scale}
    };
    mesh.material=new T.ShaderMaterial({
      uniforms:u,transparent:true,depthWrite:false,depthTest:false,side:T.BackSide,
      vertexShader:`varying vec3 exitPoint;
        void main(){
          exitPoint=(modelMatrix*vec4(position,1.)).xyz;
          gl_Position=projectionMatrix*viewMatrix*vec4(exitPoint,1.);
        }`,
      fragmentShader:burnFragment
    });
    // Drawn on its own, smaller, once everything solid is there.
    mesh.layers.set(1);
    mesh.name=burst?'detonation_volume':'burning_'+kind;
    mesh.position.copy(point);
    mesh.visible=false;
    mesh.renderOrder=burst?3:2;
    scene.add(mesh);
    // Integrate the diffuse flash through suspended snow along the view ray.
    // Its footprint is in metres, independent of zoom and camera angle.
    const halo=new T.Mesh(bounds,new T.ShaderMaterial({
      uniforms:{hotspot:{value:new T.Vector3()},power:{value:0},width:{value:1}},
      transparent:true,depthWrite:false,side:T.BackSide,blending:T.AdditiveBlending,
      vertexShader:mesh.material.vertexShader,
      fragmentShader:`
        uniform vec3 hotspot;
        uniform float power,width;
        uniform mat4 projectionMatrix;
        varying vec3 exitPoint;
        void main(){
          vec3 ray=normalize(exitPoint-cameraPosition);
          vec3 toLight=hotspot-cameraPosition;
          float along=dot(ray,toLight);
          vec3 closest=(toLight-ray*max(0.,along))/width;
          float r2=dot(closest,closest);
          // Gone before the box is: no edge of it may show.
          float gain=power*(.49*exp(-r2*1.35)+.51*exp(-r2*6.))*pow(max(0.,1.-r2/4.4),2.)*smoothstep(-1.1,.9,along/width);
          vec4 z=projectionMatrix*viewMatrix*vec4(cameraPosition+ray*max(.4,along-width*.86),1.);
          gl_FragDepth=.5+.5*z.z/z.w;
          gl_FragColor=vec4(vec3(1.,.62,.27)*gain,1.);
        }`
    }));
    halo.renderOrder=4;
    scene.add(halo);
    active.push({mesh,u,burst,run,size,unit,halo,vented,drift,bare:bare||dust,clock:Math.sqrt(unit),brief,life:burst?(brief||7.6*linger)*Math.sqrt(unit):Infinity});
  }
  // The fire's own light: it jumps up, then dies with the flames or goes on.
  function lampOf(item,t){
    if(!item.burst) return Math.min(1,t*.8)*(.8+.12*Math.sin(t*13+item.u.seed.value*50)+.08*Math.sin(t*23));
    const e=t/item.clock;
    return (item.vented?.8*Math.exp(-1.1*e)+.2*Math.exp(-9*e):.62*Math.exp(-8*e)+.38*Math.exp(-1.5*e));
  }
  function update(dt,flow,thermal,cam,share=1){
    for(let i=active.length-1;i>=0;i--){
      const item=active[i], {mesh,u,burst,run,size,unit,halo,vented,clock,life}=item;
      const t=u.age.value+=dt;
      if(t>=life){
        scene.remove(mesh,halo); active.splice(i,1); continue;
      }
      const kind=kinds[run], p=u.origin.value;
      if(item.drift) p.x+=item.drift*dt*Math.min(1,t);
      u.thermal.value=+thermal;
      u.tick.value=(u.tick.value+1)%64;
      const e=t/clock;
      if(kind){
        const {times,maps,at,size:span}=kind, last=times[times.length-1];
        let k, f;
        if(burst){
          k=0;
          while(k<times.length-2 && times[k+1]<e) k++;
          f=Math.min(1,Math.max(0,(e-times[k])/(times[k+1]-times[k])));
        }else{
          const whole=(e+u.seed.value*last)%last/last*times.length;
          k=Math.floor(whole)%times.length; f=whole-Math.floor(whole);
        }
        u.previous.value=maps[k];
        u.current.value=maps[burst?k+1:(k+1)%maps.length];
        u.blendTime.value=f;
        // What the last box holds goes on swelling and thins out.
        const over=burst?Math.max(0,e-last):0, grown=unit*(1+.13*over);
        const settle=burst?1:.3+.7*(1-Math.exp(-.5*t));
        u.unit.value=grown*settle;
        u.fade.value=burst?(item.brief?Math.min(1,1.5*(1-e/item.brief)):Math.max(0,1-over/(life/clock-last)))**1.6:Math.min(1,t*1.5);
        u.rise.value=burst?5.5*(1-Math.exp(-.8*e))+.9*e:7*e;
        u.churn.value=burst?Math.min(3.2,.5+1.25*e):1.5;
        u.start.value=burst&&run!=='dust'?Math.exp(-(vented?9:6)*e):0;
        u.lean.value=burst?LEE*Math.min(3.5,e)*(1+.2*flow.x):0;
        u.low.value.fromArray(at); u.span.value.fromArray(span);
        const s=u.unit.value, tall=span[1]*s, blown=u.lean.value*span[1]**2*s;
        const x0=at[0]*s,x1=(at[0]+span[0])*s;
        const lo=(u.flip.value>0?x0:-x1)-blown, hi=u.flip.value>0?x1:-x0;
        mesh.position.set(p.x+(lo+hi)/2,p.y+at[1]*s+tall/2,p.z+(at[2]+span[2]/2)*s);
        mesh.scale.set((hi-lo)/2,tall/2,span[2]*s/2);
        mesh.visible=true;
        const reach=cam.position.distanceTo(mesh.position)/Math.max(mesh.scale.x,mesh.scale.y);
        u.quality.value=(reach>7?42:reach>3?52:64)*(.45+.55*share);
      }
      const lamp=halo.material.uniforms, glow=lampOf(item,t);
      lamp.width.value=burst?size*(vented?3.4:4.4):size*4.2;
      lamp.power.value=burst?glow*(vented?.42:.9):.3*glow;
      halo.position.copy(p);
      halo.position.y+=burst?size*(.3+.5*Math.min(2,e)):1.1;
      lamp.hotspot.value.copy(halo.position);
      halo.scale.setScalar(2.2*lamp.width.value);
      halo.visible=!item.bare && !thermal && lamp.power.value>.012;
    }
  }
  const maps=()=>Object.values(kinds).flatMap(k=>k.maps);
  function clear(){ for(const {mesh,halo} of active) scene.remove(mesh,halo); active.length=0; }
  return {add,update,clear,maps,active,view,field,ready,lampOf};
};

// Folded steel splinters follow the baked rigid-body trajectories.
REGISTRY.fractureShard = function(T,M,variant){
  const face=M.ProfileLoft([.29,.76,1,.92,.63,.26].map((v,i)=>{
    const u=i/5-.5;
    return {center:[.24*u*u*(variant+1),u,.21*u],radii:[.47*v,.24*v]};
  }),{segments:14,profile:(a,i)=>{
    const r=.9+.13*Math.sin(3*a+variant)+.08*Math.sin(6*a+.7*i);
    return [r*Math.cos(a),r*Math.sin(a)];
  }});
  const mat=M.MaterialBuilder({color:0x47433c,roughness:.78,metalness:.54});
  const mesh=new T.Mesh(face,mat);
  mesh.name='fracture_shard_'+variant;
  return mesh;
};
