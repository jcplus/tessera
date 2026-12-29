// Sand on the move close to the eye: grains that fly by, low and fast, as thick as the
// gust that carries them. All in one draw; each finds its place from the clock alone.
REGISTRY.desertWind = function(T, scene, heights, box) {
  const most = 1500, g = new T.InstancedBufferGeometry(), rng = REGISTRY.helpers.makeRng(77), seed = new Float32Array(most * 4).map(() => rng());
  g.setAttribute('position', new T.Float32BufferAttribute([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0], 3)); g.setIndex([0, 1, 2, 0, 2, 3]); g.setAttribute('seed', new T.InstancedBufferAttribute(seed, 4)); g.instanceCount = most;
  const uniforms = {clock: {value: 0}, gust: {value: 1}, high: {value: heights}, box: {value: box}, pixel: {value: .002}};
  const mesh = new T.Mesh(g, new T.ShaderMaterial({uniforms, transparent: true, depthWrite: false, side: T.DoubleSide,
    vertexShader: `attribute vec4 seed;uniform sampler2D high;uniform vec3 box;uniform float clock,gust,pixel;varying vec2 p;varying float k;
      void main(){float fast=8.+7.*seed.w;vec3 wind=vec3(-1.,0.,.25)*fast,size=vec3(26.,1.,26.);vec2 c=cameraPosition.xz;
        vec2 q=mod(seed.xz*size.xz+wind.xz*clock-c,size.xz)-size.xz*.5+c;float low=texture2D(high,(q-box.xy)/box.z).r,y=seed.y*seed.y*seed.y*2.6;
        y+=abs(sin(clock*(3.+4.*seed.w)+seed.x*40.))*.10*(1.-seed.y);vec3 at=vec3(q.x,low+.02+y,q.y);
        vec4 b=viewMatrix*vec4(at,1.),a=viewMatrix*vec4(at-wind*(.010+.008*seed.x)+vec3(0.,.02*sin(clock*9.+seed.x*30.),0.),1.);vec2 w=b.xy-a.xy;float l=length(w);w=l>1e-5?w/l:vec2(1.,0.);
        float r=max(.0016+.0032*seed.x*seed.w,-b.z*pixel*.7);vec4 v=mix(a,b,position.x*.5+.5);v.xy+=vec2(-w.y,w.x)*position.y*r;p=position.xy;
        k=gust*(1.-smoothstep(7.,13.,length(q-c)))*smoothstep(.35,.9,-b.z)*(.35+.65*seed.w)*step(seed.z,.35+.5*gust);gl_Position=projectionMatrix*v;}`,
    fragmentShader: 'varying vec2 p;varying float k;void main(){float a=(1.-p.y*p.y)*(1.-p.x*p.x)*k*.8;if(a<.01)discard;gl_FragColor=vec4(.80,.69,.52,a);}'}));
  mesh.frustumCulled = false; mesh.renderOrder = 5; mesh.name = 'flying_sand'; scene.add(mesh);
  // Gusts come and go: 0.45 between them, 1.5 at their height.
  const gust = t => .45 + 1.05 * Math.max(0, .5 + .5 * Math.sin(t * .23 + 1) + .35 * Math.sin(t * .61) + .15 * Math.sin(t * 1.7)) / 1.35;
  return {mesh, gust, set(t, camera, extra = 0) { uniforms.clock.value = t; uniforms.gust.value = Math.min(1.8, gust(t) + extra); uniforms.pixel.value = Math.tan(camera.fov * Math.PI / 360) / 310; }};
};
