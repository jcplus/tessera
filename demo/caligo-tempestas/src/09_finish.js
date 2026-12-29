// Pressed armour: narrow radiused shoulders between the measured cross sections.
function armorLoft(M, sections, opts) {
  const rings = [];
  for (let i=0; i<sections.length; ++i) {
    const a = sections[i];
    for (const sign of [-1,0,1]) {
      const b = sections[i+sign];
      if (!b) continue;
      const mix = (u,v) => u.map((x,j)=>x+(v[j]-x)*(sign ? .11 : 0));
      const r   = mix(a.radii,b.radii);
      rings.push({center:mix(a.center,b.center),radii:r.map(x=>x*(sign?1:(sections.length >= 8 ? .9998 : .994)))});
    }
  }
  return M.ProfileLoft(rings,{...opts,segments:64});
}

// Seamless four-channel value noise, sampled in model space to avoid UV seams.
REGISTRY.weather = function(T) {
  if (REGISTRY.weatherMap) return REGISTRY.weatherMap;
  const rng    = makeRng(572);
  const size   = 256;
  const pixels = new Uint8Array(size*size*4);
  for (let c=0;c<4;c++) {
    const n    = 8<<c;
    const grid = Float32Array.from({length:n*n},rng);
    const at   = (x,y)=>grid[(x%n)+n*(y%n)];
    const fade = x=>x*x*(3-2*x);
    for (let j=0;j<size*size;j++) {
      const x = (j%size)*n/size, y = Math.floor(j/size)*n/size;
      const u = Math.floor(x), v = Math.floor(y);
      const a = fade(x-u), b = fade(y-v);
      pixels[4*j+c] = 255*((1-b)*((1-a)*at(u,v)+a*at(u+1,v))+b*((1-a)*at(u,v+1)+a*at(u+1,v+1)));
    }
  }
  const tex = REGISTRY.weatherMap = new T.DataTexture(pixels,size,size);
  tex.wrapS = tex.wrapT = T.RepeatWrapping;
  tex.magFilter = T.LinearFilter;
  tex.minFilter = T.LinearMipMapLinearFilter;
  tex.generateMipmaps = tex.needsUpdate = true;
  return tex;
};
REGISTRY.frost = function(T, surfaces) {
  const tex = REGISTRY.weather(T);
  for (const key of ['parka','canvas','webbing','screeSnow','bore','darkMetal','mechSnow','crateWood','hazardYellow','enamel','skirt','windward','quilt','winterCamo','mechArmor','oliveArmor','coatGrey','gearDark','rim','basalt','rubber','mechDark','gunmetal','chromeRod','poleBlack','poleWhite']) {
    const mat  = surfaces[key];
    const gain = ({rubber:.16,gearDark:.84,coatGrey:.91,basalt:.62,rim:.42})[key] || 1;
    const finish = ({parka:12,canvas:12,webbing:12,enamel:1,skirt:2,windward:3,coatGrey:4,quilt:4,gearDark:5,mechSnow:9,basalt:6,gunmetal:7,darkMetal:7,bore:10,screeSnow:11,chromeRod:7,poleWhite:8,poleBlack:8})[key] || 0;
    mat.customProgramCacheKey = ()=>'rime'+finish;
    mat.onBeforeCompile = shader=>{
      shader.defines.SURFACE = finish;
      shader.uniforms.rime = {value:tex};
      shader.uniforms.cover = {value:gain};
      shader.vertexShader = 'varying vec3 vLocal;\n'+shader.vertexShader.replace('#include <begin_vertex>',
        '#include <begin_vertex>\nvLocal=position;');
      shader.fragmentShader = 'varying vec3 vLocal; uniform sampler2D rime; uniform float cover;\n'+
        shader.fragmentShader.replace('#include <normal_fragment_maps>',`
          #include <normal_fragment_maps>
          vec3 N = normalize(normal*mat3(viewMatrix));
          vec3 axis = abs(cross(dFdx(vLocal),dFdy(vLocal)));
          vec2 p = axis.y>max(axis.x,axis.z) ? vLocal.xz : vec2(axis.x>axis.z ? vLocal.z : vLocal.x,vLocal.y*.95);
          p += .028*texture2D(rime,p).gb;
          vec4 f = texture2D(rime,p*.42);
          vec4 g = texture2D(rime,p*vec2(2.2,2.8));
          float crust = dot(f,vec4(.33,.26,.22,.19)) + dot(g-.5,vec4(.15,.17,.18,.18));
          float deposit = smoothstep(.46,.718,crust+.235*N.y)*cover;
          #if SURFACE >= 1 && SURFACE <= 3
            // Local gravity streaks, coarse wind scallops and fine ice crystals have independent scales.
            vec3 pos = vLocal;
            #ifdef USE_INSTANCING
              // Instance-local deposition remains fixed when wheels or turret rotate.
              pos += .023*sin(17.*pos);
            #endif
            vec3 w = pow(axis,vec3(5.));
            w /= max(0.001,dot(w,vec3(1.)));
            vec4 mass = texture2D(rime,pos.yz*.13)*w.x+
                        texture2D(rime,pos.xz*.13)*w.y+
                        texture2D(rime,pos.xy*.13)*w.z;
            vec2 wall = vec2(pos.x+pos.z,pos.y);
            vec4 drip = texture2D(rime,wall*vec2(1.94,.23)+.012*(f.rb-.5));
            vec4 fleck = texture2D(rime,p*4.8);
            float lumps = dot(mass-.5,vec4(.44,.29,.15,.12));
            float streak = dot(drip-.5,vec4(.25,.24,.22,.18));
            float salt = dot(fleck-.5,vec4(.12,.08,.09,.1));
            float level = lumps*.75+streak*.41+salt*.59+N.y*.285+.24*(g.b-.5);
            #if SURFACE == 2
              level += .04+.29*pos.y+.35*streak+.55*(f.b-.5)+.4*(mass.r-.5);
            #elif SURFACE == 3
              level += .084;
            #else
              level -= .093;
              // Runoff exposes dark green paint below the leading edge.
              level -= .22*smoothstep(2.22,3.46,pos.z)*(1.-smoothstep(.23,.8,N.y));
            #endif
            deposit = smoothstep(-.086,.154,level);
            vec3 paint = diffuseColor.rgb*(.75+.29*f.r+.24*drip.a);
            vec3 crustCol = vec3(.48,.529,.629)*(.97+.38*lumps+.21*salt);
            diffuseColor.rgb = mix(paint,crustCol,deposit*(.85+.15*fleck.b));
            normal = normalize(normal+.092*(fleck.rgb-.5));
            // Cool skylight reflected by ice grains near grazing angles.
            float rim=pow(1.-clamp(dot(normal,normalize(vViewPosition)),0.,1.),3.);
            float ice=deposit*(.56+.44*fleck.a);
            totalEmissiveRadiance+=vec3(.037,.074,.148)*(.08+ice*(.26+.74*rim));
            roughnessFactor=mix(roughnessFactor,.47,ice);

          #elif SURFACE == 9
            diffuseColor.rgb=vec3(.53,.59,.686)*(.84+.21*f.g+.115*g.b);
            normal=normalize(normal+.24*(g.rgb-.5));
          #elif SURFACE == 6
            vec2 section=vec2(vLocal.x+vLocal.z*.68,vLocal.y);
            float bed=section.y+.224*f.r+.052*g.b+.22*section.x;
            float fault=abs(fract(bed*2.3)-.5);
            float crack=1.-smoothstep(.015,.093,fault);
            float strata=.48+.33*sin(bed*35.)+.19*g.g;
            vec4 grain=texture2D(rime,section*3.36);
            float talc=smoothstep(.34,.84,N.y+.39*(f.r-.5)+.26*(g.b-.5)+.74*(1.-smoothstep(.42,1.28,vLocal.y+.21*f.r)));
            vec3 stone=mix(vec3(.033,.043,.059),vec3(.155,.158,.162),strata);
            diffuseColor.rgb=mix(stone*(1.-.32*crack)*(.65+.64*grain.r),vec3(.52,.57,.66)*(.76+.37*f.b),talc);
            normal=normalize(normal+(.3-.22*talc)*(grain.rgb-.5)+.32*crack*(g.gbr-.5));
          #elif SURFACE == 11
            diffuseColor.rgb=vec3(.401,.429,.49)+.033*(f.g-.5)+.019*(g.b-.5);
            normal=normalize(normal+.047*(g.rgb-.5));
          #elif SURFACE == 10
            float crustLine=smoothstep(.37,.93,N.y+.49*(f.r-.5)+.38*(g.b-.5));
            diffuseColor.rgb=vColor.rgb*mix(vec3(.042,.061,.056)*(.62+.78*g.r),vec3(.46,.51,.59),crustLine);
            roughnessFactor=.88+.09*g.g;
            metalnessFactor=.12;
          #elif SURFACE == 7
            float patina=smoothstep(.39,.77,N.y+.54*(g.r-.5)+.31*(f.a-.5));
            diffuseColor.rgb=mix(vec3(.033,.05,.043)*(.57+.75*g.b),vec3(.39,.45,.54),patina*.76);
            roughnessFactor=.82+.14*g.r;
            metalnessFactor=.19-.11*patina;
          #elif SURFACE == 8
            float rimeLine=smoothstep(.56,.85,.43*f.b+.37*g.g+.2*g.r+.32*N.y);
            diffuseColor.rgb=mix(diffuseColor.rgb*(.64+.4*g.r),vec3(.54,.59,.65),rimeLine);
          #elif SURFACE == 12
            // Worn cotton: faded on the raised folds, darker where damp, thread
            // close to, and snow only where it can lie.
            vec4 cloth=texture2D(rime,p*vec2(7.3,8.1));
            vec4 stain=texture2D(rime,vLocal.xy*.9+vLocal.z*.37);
            float worn=.78+.34*stain.r+.22*(g.g-.5)+.16*(cloth.b-.5);
            diffuseColor.rgb*=worn*mix(vec3(.86,.93,1.04),vec3(1.06,1.,.9),stain.g);
            normal=normalize(normal+.10*(cloth.rgb-.5)+.16*(g.gbr-.5));
            float lie=smoothstep(.52,.93,N.y+.62*(f.r-.5)+.5*(g.b-.5)+.3*(cloth.a-.5));
            float dust=.17*smoothstep(.55,.8,cloth.r*.5+f.b*.5+.18*N.y);
            diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.50,.545,.62),max(lie*.93,dust));
            float fuzz=pow(1.-clamp(dot(normal,normalize(vViewPosition)),0.,1.),3.);
            totalEmissiveRadiance+=diffuseColor.rgb*fuzz*.16;
            roughnessFactor=mix(.96,.8,lie);
          #elif SURFACE >= 4
            vec4 yarn = texture2D(rime,p*5.2);
            float dye = dot(f-.5,vec4(.4,.28,.17,.15))+.29*(g.g-.5);
            float dyeMix = smoothstep(-.07,.15,dye);
            float seam = sin(91.*vLocal.y+2.4*sin(p.x*16.)+1.8*g.b);
            float weave = .92+.21*yarn.b+.14*g.r-.25*pow(.5+.5*seam,4.);
            normal=normalize(normal+.09*seam*vec3(.19,1.,.22));
            vec3 wool = mix(vec3(.108,.115,.15),vec3(.223,.224,.255),dyeMix);
            #if SURFACE == 5
              wool *= .49;
            #endif
            diffuseColor.rgb = weave*mix(wool,vec3(.517,.574,.67),clamp(deposit*smoothstep(-.08,.84,N.y+.43*(f.b-.5))+.14*smoothstep(.76,.93,yarn.a),0.,.96));
            totalEmissiveRadiance+=vec3(.004,.005,.009)*(.61+.68*yarn.a);
            normal=normalize(normal+.12*(yarn.rgb-.5));
          #else
            diffuseColor.rgb *= .54+.69*f.r+.23*g.b;
            diffuseColor.rgb = mix(diffuseColor.rgb,vec3(.49,.52,.57)*(.69+.48*g.g),deposit);
          #endif
          #if SURFACE == 0 || SURFACE >= 4
            roughnessFactor = mix(roughnessFactor,.97,deposit);
          #endif
          normal = normalize(normal+.09*(g.rgb-.5));
        `);
    };
  }
};

function hardware(T,parent,name,geo,material,poses) {
  const mesh = new T.InstancedMesh(geo,material,poses.length);
  mesh.name = name;
  poses.forEach(([x,y,z,rx=0,ry=0,rz=0],i)=>{
    const m = new T.Matrix4().makeRotationFromEuler(new T.Euler(rx,ry,rz));
    mesh.setMatrixAt(i,m.setPosition(x,y,z));
  });
  parent.add(mesh);
}
