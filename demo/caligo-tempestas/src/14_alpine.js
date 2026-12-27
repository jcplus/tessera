// Two folded ranges. Resample the Tessera relief at different wavelengths
// along the watershed, joining the lower apron below the valley floor.
REGISTRY.ranges = function(T,M){
  const {size,field} = REGISTRY.basin;
  const b = new M.MeshBuilder(), boundary = [];
  const slices = 384, rows = 36;
  for(let layer=0;layer<2;layer++){
    const start = b.positions.length/3;
    for(let j=0;j<=rows;j++){
      const t = j/rows;
      for(let i=0;i<slices;i++){
        const a = i*Math.PI*2/slices;
        const u = a+layer*.51;
        const fold = Math.sin(17*u+2*t)+.48*Math.sin(37*u-4*t);
        const peak = 39+layer*33+14*Math.cos(7*u)+11*Math.sin(12*u)+8*fold;
        const h = .01*field[(j+31*layer)*size+Math.floor(i*.31)];
        const ridge = Math.max(0,1-Math.abs(t-.59-.048*fold)*2.17);
        const r = 170+layer*84+117*t+6*fold;
        const x = Math.cos(a)*(r+112);
        const z = Math.sin(a)*r-56;
        const y = -17+ridge*(peak+2.3*h)+ridge*ridge*4*Math.sin(89*u+8*t);
        const k = b.vertex(x,y,z,i/slices,t);
        const prev = i?k-1:start+j*slices+slices-1;
        if(!j||j===rows) boundary.push([prev,k]);
        if(j) b.face(prev-slices,k-slices,prev).face(k-slices,k,prev);
      }
    }
  }
  const mat = new T.MeshStandardMaterial({color:0xc6cdd5,roughness:.96,side:T.DoubleSide});
  mat.onBeforeCompile = shader=>{
    shader.uniforms.granite={value:REGISTRY.weatherMap};
    shader.vertexShader='varying vec3 crag;\n'+shader.vertexShader.replace('#include <begin_vertex>','#include <begin_vertex>\ncrag=position;');
    shader.fragmentShader='uniform sampler2D granite; varying vec3 crag;\n'+shader.fragmentShader
      .replace('#include <normal_fragment_maps>',`
        #include <normal_fragment_maps>
        vec4 stone=texture2D(granite,crag.xz*.007+crag.y*.008);
        float ledge=(normal*mat3(viewMatrix)).y+.37*(stone.g-.5)+.31*(stone.a-.5);
        diffuseColor.rgb*=mix(vec3(.19,.22,.27),vec3(.87,.91,.98),smoothstep(.42,.83,ledge));`)
      .replace('#include <fog_fragment>',`
        gl_FragColor.rgb=mix(gl_FragColor.rgb,fogColor,1.-.155*exp(-pow(.0034*vFogDepth,2.)));`);
  };
  const mesh = new T.Mesh(b.build(),mat);
  mesh.name = 'folded_alpine_ranges';
  mesh.userData.openEdges = {boundary,reason:'Buried inner and outer toes of both ranges'};
  return mesh;
};
