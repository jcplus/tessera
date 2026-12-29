// The tube in the gunner's sight: what the scene shows is taken down to one
// blue-grey signal, thrown off by every flash, and read out line by line with
// the figures burnt in. 'lens' is a plain camera, 'drone' the warm-and-cold picture
// from high above. Each fills the window, whatever its shape.
REGISTRY.gunsight = function(T, renderer) {
  const sheet = new T.WebGLRenderTarget(4, 4, {type: T.HalfFloatType, samples: 4, colorSpace: T.SRGBColorSpace, minFilter: T.LinearFilter, magFilter: T.LinearFilter,
    generateMipmaps: false, depthTexture: new T.DepthTexture(4, 4, T.FloatType)});
  sheet.isXRRenderTarget = true;
  const plain = () => new T.WebGLRenderTarget(4, 4, {type: T.HalfFloatType, depthBuffer: false, minFilter: T.LinearFilter, magFilter: T.LinearFilter, generateMipmaps: false});
  const smoke = plain(), hazy = plain(), glow = [plain(), plain()], v = value => ({value});
  const flat = new T.OrthographicCamera(-1, 1, 1, -1, 0, 1), stage = new T.Scene(), quad = new T.Mesh(new T.PlaneGeometry(2, 2), null);
  quad.frustumCulled = false; stage.add(quad);
  const step = (uniforms, fragmentShader) => new T.ShaderMaterial({uniforms, depthTest: false, depthWrite: false, toneMapped: false, blending: T.NoBlending,
    vertexShader: 'varying vec2 vAt;void main(){vAt=uv;gl_Position=vec4(position.xy,0.,1.);}', fragmentShader: `varying vec2 vAt;
#define at vAt
      float grain(vec2 p){p=fract(p*vec2(.1031,.1030));p+=dot(p,p.yx+33.33);return fract((p.x+p.y)*p.x);}
      float luma(vec3 c){return dot(c,vec3(.3,.59,.11));}` + fragmentShader});
  const over = step({image: v(smoke.texture)}, 'uniform sampler2D image;void main(){gl_FragColor=texture2D(image,at);}');
  const back_ = step({image: v(hazy.texture)}, 'uniform sampler2D image;void main(){gl_FragColor=texture2D(image,at);}');
  Object.assign(over, {blending: T.CustomBlending, transparent: true, blendEquation: T.AddEquation, blendSrc: T.OneFactor, blendDst: T.OneMinusSrcAlphaFactor});
  // What is too bright runs into its neighbours, most of all up and down the column.
  const spill = step({image: v(null), px: v(new T.Vector2()), first: v(1)}, `uniform sampler2D image;uniform vec2 px;uniform float first;
    void main(){vec3 s=vec3(0.);float w=0.;
      for(int i=-9;i<=9;i++){float k=exp(-float(i*i)*.045);vec3 c=texture2D(image,at+px*float(i)).rgb;s+=k*(first>.5?max(min(c,vec3(4.))-1.02,0.):c);w+=k;}
      gl_FragColor=vec4(s/w,1.);}`);

  const face = document.createElement('canvas'); face.width = 960; face.height = 720;
  const pen = face.getContext('2d'), figures = new T.CanvasTexture(face);
  figures.minFilter = figures.magFilter = T.LinearFilter; figures.generateMipmaps = false; figures.colorSpace = T.NoColorSpace;

  const tube = step({image: v(sheet.texture), bloom: v(glow[0].texture), figures: v(figures), px: v(new T.Vector2()), clock: v(0), gain: v(1), wash: v(0), slide: v(new T.Vector2()), fade: v(1), roughness: v(0), narrow: v(1)}, `
    uniform sampler2D image,bloom,figures;uniform vec2 px,slide;uniform float clock,gain,wash,fade,roughness,narrow;
    float seen(vec2 p){float s=0.;
      // The sensor's own dullness, and how far the picture ran while it was read.
      float off=length(slide)>.004?grain(p*917.+fract(clock)*31.)-.5:0.;
      for(int i=-6;i<=6;i++){float k=(float(i)+off)/6.;s+=luma(min(texture2D(image,p+slide*k*.5+vec2(k*px.x*1.7,0.)).rgb,vec3(3.)));}
      return s/13.;}
    void main(){
      vec2 p=at;
      float line=floor(p.y*243.),field=floor(clock*30.);
      float slip=(grain(vec2(line,field))-.5)*.0011+.0009*sin(p.y*41.+clock*6.);
      slip+=roughness*(grain(vec2(floor(p.y*40.),field))-.5)*.02;
      p.x+=slip*narrow;
      float y=.62*seen(p)+.19*seen(p+vec2(0.,px.y*1.6))+.19*seen(p-vec2(0.,px.y*1.6));
      vec3 b=texture2D(bloom,p).rgb;float flare=luma(b);
      // The column under and over a flash fills up.
      float well=0.;for(int i=0;i<22;i++){float k=(float(i)+.5)/22.;well+=max(0.,luma(texture2D(bloom,vec2(p.x,k)).rgb)-.05);}
      float level=y*gain+flare*1.1+well*.012;
      // The signal is clamped to its own middle while the flash lasts.
      float body=smoothstep(.02,1.,level*.98);
      body=mix(level,body,.55);
      body=mix(body,.45+.13*body,wash*(1.-smoothstep(.55,1.5,level)));
      body+=.03*(p.x-.5)-.02+.035*(p.y-.5);
      // An echo of the picture a little to the right of it.
      body+=.10*(y-seen(p-vec2(.0085*narrow,0.)))*gain;
      float mark=texture2D(figures,p).r,echo=texture2D(figures,p-vec2(.0125*narrow,0.)).r,shadow=texture2D(figures,p-vec2(.0055*narrow,0.)).r;
      body=mix(body,body*.42,clamp(shadow-mark,0.,1.)*.75);
      body=mix(body,1.04,mark*.93);body+=echo*.10*(1.-mark);
      body+=(grain(floor(at*vec2(480./narrow,360.))+fract(clock*7.13)*91.)-.5)*.055;
      body*=1.-.045*(.5+.5*cos(at.y*243.*6.28318));
      body=clamp(body,0.,1.12);
      vec3 dark=vec3(.055,.065,.165),mid=vec3(.345,.45,.68),pale=vec3(.665,.765,.985),white=vec3(.955,.975,1.);
      vec3 c=body<.5?mix(dark,mid,body/.5):body<.8?mix(mid,pale,(body-.5)/.3):mix(pale,white,min(1.,(body-.8)/.25));
      vec2 e=at-.5;c*=1.-.34*dot(e,e);
      gl_FragColor=vec4(c*fade,1.);
    }`);
  // The camera outside, a news crew's of the time. First the air it looks through: sand
  // running low over the ground with the wind, gust after gust, thicker towards the sun;
  // and the dark where things stand close together or on the ground.
  const air = step({image: v(sheet.texture), depth: v(sheet.depthTexture), field: v(null), high: v(null), holes: v(Array.from({length: 20}, () => new T.Vector4())), px: v(new T.Vector2()), back: v(new T.Matrix4()), eye: v(new T.Vector3()), box: v(new T.Vector3()), span: v(new T.Vector2()), sun: v(new T.Vector3(0, 1, 0)), clock: v(0), gust: v(1), shimmer: v(0), waves: v(Array.from({length: 5}, () => new T.Vector4())), force: v(new Float32Array(5))}, `
    uniform sampler2D image,depth,field,high;uniform vec4 holes[20],waves[5];uniform float force[5];uniform vec2 px,span;uniform mat4 back;uniform vec3 eye,sun,box;uniform float clock,gust,shimmer;
    float inverse_(vec2 p){float d=texture2D(depth,p).r;return (span.y-d*(span.y-span.x))/(span.x*span.y);}
    float low(vec2 q){return texture2D(high,(q-box.xy)/box.z).r;}
    void main(){
      // Air over hot ground: it bends what is seen through a long glass.
      vec2 at_=vec2(vAt.x+shimmer*(sin(vAt.y*190.-clock*9.)*.5+sin(vAt.y*83.+vAt.x*31.-clock*5.3)),vAt.y+shimmer*1.6*sin(vAt.x*47.+vAt.y*120.-clock*7.1));
      // The front of a blast: a shell of pressed air that runs outwards and bends what lies behind it.
      float rim=0.;{vec4 g=back*vec4(vAt*2.-1.,.5,1.);vec3 d=normalize(g.xyz/g.w-eye),X=normalize((back*vec4(1.,0.,0.,0.)).xyz),Y=normalize((back*vec4(0.,1.,0.,0.)).xyz);
        for(int i=0;i<5;i++)if(force[i]>.001){vec3 to=waves[i].xyz-eye;float b=dot(to,d);if(b<=0.)continue;vec3 m=d*b-to;float l=length(m),k=(l-waves[i].w)/(.35+.07*waves[i].w),e=force[i]*exp(-k*k)*smoothstep(waves[i].w*.9,waves[i].w*1.3,length(to))*smoothstep(-.3,.3,eye.y+d.y*b-low(eye.xz+d.xz*b));
          at_-=vec2(dot(m,X)*px.x/px.y,dot(m,Y))/max(l,.01)*e*.020;rim+=e*(1.-1.7*smoothstep(-.9,.3,-k));}}
      vec3 c=texture2D(image,at_).rgb*(1.+.15*rim);float z=inverse_(at_),far=1./z;
      if(far<90.){float dark=0.,turn=grain(gl_FragCoord.xy)*3.14;
        for(int i=0;i<6;i++){float a=turn+float(i)*2.4,r=(float(i)+1.)/6.*min(.10,.55*z);vec2 o=vec2(cos(a)*px.x/px.y,sin(a))*r;
          float e=((inverse_(at_+o)+inverse_(at_-o))*.5-z)*far*far;dark+=smoothstep(.02,.22,e)*(1.-smoothstep(.9,1.8,e));}
        c*=1.-.11*dark*(1.-smoothstep(50.,90.,far));}
      vec4 w=back*vec4(at_*2.-1.,texture2D(depth,at_).r*2.-1.,1.);vec3 way=w.xyz/w.w-eye;float len=length(way);way/=len;len=min(len,190.);
      float hollow=0.;for(int i=0;i<20;i++)if(holes[i].z>0.)hollow=max(hollow,1.-smoothstep(.75,1.9,length(eye.xz+way.xz*len-holes[i].xy)/(holes[i].z*(1.+.022*floor(holes[i].w*.1)))));
      float seen=1.,lit=0.,start=grain(gl_FragCoord.xy+fract(clock*7.3)*61.);
      for(int i=0;i<12;i++){float a=(float(i)+start)/12.,b=(float(i)+1.+start)/12.,s=a*a*len,ds=(b*b-a*a)*len;vec3 p=eye+way*s;float h=p.y-low(p.xz);if(h>14.)continue;float lee=smoothstep(-.45,-.06,h);h=max(0.,h);
        vec2 q=p.xz+vec2(10.5,-2.6)*clock;float n=texture2D(field,q*vec2(.006,.021)).g,m=texture2D(field,q*vec2(.017,.09)+vec2(clock*.03,h*.13)).b,big=texture2D(field,p.xz*.0021+vec2(.011,-.003)*clock).r;
        float run=smoothstep(.42,.86,n*.55+m*.6)*exp(-h*2.6)*.34,cloud=exp(-h*.30)*.012*smoothstep(.3,.8,big)*(.5+n);
        // What blows over the ground does not go down into the holes in it.
        float d=lee*(1.-.88*hollow)*(run+cloud)*gust*(.35+1.3*smoothstep(.3,.75,big));seen*=exp(-d*ds);}
      float s=max(0.,dot(way,sun));vec3 sand=mix(vec3(.70,.60,.455),vec3(1.12,.94,.68),pow(s,5.));
      c=mix(sand,c,seen);gl_FragColor=vec4(c,1.);}`);
  // Then what the tube and the tape make of it: some four hundred lines across and far less
  // than that in colour, edges drawn twice, whites that clip and run up and down, noise in both.
  const lens = step({image: v(null), bloom: v(glow[0].texture), figures: v(figures), px: v(new T.Vector2()), clock: v(0), fade: v(1), iris: v(1), slip: v(0), narrow: v(1)}, `
    uniform sampler2D image,bloom,figures;uniform vec2 px;uniform float clock,fade,iris,slip,narrow;
    vec3 yiq(vec3 c){return vec3(dot(c,vec3(.299,.587,.114)),dot(c,vec3(.596,-.274,-.322)),dot(c,vec3(.211,-.523,.312)));}
    vec3 rgb(vec3 y){return vec3(y.x+.956*y.y+.621*y.z,y.x-.272*y.y-.647*y.z,y.x-1.106*y.y+1.703*y.z);}
    void main(){
      float field=floor(clock*30.),line=floor(vAt.y*486.);vec2 p=vec2(vAt.x,(line+.5)/486.);p=mix(p,vAt,.35);
      p.x+=(grain(vec2(line,field))-.5)*.00055+.0006*sin(vAt.y*9.+clock*1.7);
      float foot=smoothstep(.016,.0,vAt.y);p.x+=foot*(.03*sin(vAt.y*260.+field)+.02)+slip*(grain(vec2(floor(vAt.y*36.),field))-.5)*.05;
      // The half picture before this one still stands between its lines.
      float w=narrow/960.;float y=0.,soft=0.;vec2 tint=vec2(0.);
      for(int i=-3;i<=3;i++){float k=exp(-float(i*i)*.30);y+=k*yiq(min(texture2D(image,p+vec2(float(i)*w,0.)).rgb,vec3(1.6))).x;}y/=2.8405;
      for(int i=-4;i<=4;i++){vec2 o=vec2((float(i)*2.6+2.2)*w,0.);vec3 q=yiq(min(texture2D(image,p+o*vec2(-1.,1.)).rgb,vec3(1.3)));tint+=q.yz/9.;soft+=q.x/9.;}
      vec3 b=texture2D(bloom,p).rgb;float well=0.;for(int i=0;i<14;i++)well+=max(0.,luma(texture2D(bloom,vec2(p.x,(float(i)+.5)/14.)).rgb)-.10);
      y+=clamp(y-soft,-.16,.13)*.62;y=y*iris+luma(b)*.75+well*.010;tint=tint*iris+yiq(b).yz*.55;
      // Lifted blacks, a short shoulder, and then nothing but white.
      y=.045+y*.93;y=mix(y,y*y*(3.-2.*y),.24*step(y,1.));y=y<.80?y:.80+.225*(1.-exp(-(y-.80)*3.4));tint*=.90*(1.-smoothstep(.88,1.01,y));
      float n=grain(vec2(floor(vAt.x*520./narrow),line)+fract(clock*7.13)*191.)-.5,n2=grain(vec2(floor(vAt.x*70./narrow),floor(vAt.y*120.))+fract(clock*3.7)*83.)-.5;
      y+=n*(.052-.022*y);tint+=vec2(n2,-n2*.7)*.020;
      float mark=texture2D(figures,vAt).r,edge=max(texture2D(figures,vAt-vec2(.0021*narrow,-.002)).r,texture2D(figures,vAt+vec2(.0014*narrow,.0)).r);
      y=mix(mix(y,.06,edge*.75),.95,mark);tint*=1.-max(mark,edge*.7);
      // The tape lets go for a moment now and then.
      float lost=step(.9993,grain(vec2(floor(vAt.y*243.),field*1.7)))*step(.55,grain(vec2(floor(vAt.x*9.),field+line)));y=mix(y,.92,lost*.6);
      y+=foot*(grain(vec2(floor(vAt.x*160.),field+line))-.5)*.5;
      vec3 c=rgb(vec3(y,tint));c*=vec3(1.02,1.,.965);c+=vec3(-.004,.004,.010)*(1.-y);c*=1.-.035*(.5+.5*cos(vAt.y*486.*6.28318));
      vec2 e=vAt-.5;c*=1.-.30*dot(e,e);gl_FragColor=vec4(max(c,0.)*fade,1.);}`);

  // What is warm is white. A clean picture, a little soft, with the figures laid over it.
  const above = step({image: v(sheet.texture), bloom: v(glow[0].texture), figures: v(figures), px: v(new T.Vector2()), clock: v(0), fade: v(1), roughness: v(0)}, `
    uniform sampler2D image,bloom,figures;uniform vec2 px;uniform float clock,fade,roughness;
    void main(){
      vec2 p=at;p.x+=roughness*(grain(vec2(floor(p.y*60.),floor(clock*30.)))-.5)*.06;
      float y=0.;for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++)y+=luma(min(texture2D(image,p+px*1.1*vec2(float(i),float(j))).rgb,vec3(1.6)));
      y=y/9.+.35*luma(texture2D(bloom,p).rgb);
      y=smoothstep(.03,1.,y*1.05);y+=(grain(gl_FragCoord.xy*.5+fract(clock*3.1)*97.)-.5)*.05;
      y*=1.-.02*cos(at.y*720.);y=mix(y,.35,roughness*.6);
      vec2 e=at-.5;y*=1.-.45*dot(e,e);
      float mark=texture2D(figures,at).r,edge=texture2D(figures,at+px*vec2(-1.5,1.5)).r;
      y=mix(y*(1.-.5*edge),.97,mark*.92);
      gl_FragColor=vec4(vec3(y*.97,y,y*.98)*fade,1.);}`);

  function pass(material, target) { quad.material = material; renderer.setRenderTarget(target); renderer.render(stage, flat); }
  let wide = 0, high = 0, sorted = 0;
  function size(w, h) {
    if (w === wide && h === high) return;
    wide = w; high = h; sheet.setSize(w, h); hazy.setSize(w, h); smoke.setSize(w >> 1, h >> 1); for (const g of glow) g.setSize(w >> 2, h >> 2);
    for (const m of [tube, air, lens, above]) m.uniforms.px.value.set(1 / w, 1 / h);
  }

  // One picture: `look` is 'tube' or 'lens', the rest are the numbers it is read with.
  function draw(scene, camera, fire, look, {clock = 0, gain = 1, wash = 0, slide, fade = 1, roughness = 0, shimmer = 0, share = 1, iris = 1, gust = 1, stamp = null} = {}) {
    const canvas = renderer.domElement, w = canvas.width, h = canvas.height, aspect = w / h;
    if (look === 'tube') size(Math.round(720 * aspect * share) & ~1, Math.round(720 * share) & ~1);
    else size(Math.round((look === 'lens' ? 620 : 760) * aspect * share) & ~1, Math.round((look === 'lens' ? 620 : 760) * share) & ~1);
    if (scene.children.length !== sorted) {
      sorted = scene.children.length;
      scene.traverse(o => { if (o.isLight) o.layers.enableAll(); else if (o.isMesh && o.material.transparent && o.renderOrder >= 4) o.layers.set(2); });
    }
    const burning = fire.active.some(i => i.mesh.visible), apart = burning || look === 'lens', {autoClear} = renderer;
    if (apart) camera.layers.set(0); else camera.layers.enableAll();
    renderer.setRenderTarget(sheet); renderer.render(scene, camera);
    const drawn = {triangles: renderer.info.render.triangles, calls: renderer.info.render.calls};
    renderer.shadowMap.enabled = false; renderer.autoClear = false;
    // The dust in the air lies before the ground; what flies and what smokes comes after, or it
    // would be buried in all the dust between itself and the ground a hundred metres behind.
    if (look === 'lens') {
      const a = air.uniforms; a.back.value.multiplyMatrices(camera.matrixWorld, camera.projectionMatrixInverse); a.eye.value.copy(camera.position); a.span.value.set(camera.near, camera.far); a.clock.value = clock; a.gust.value = gust; a.shimmer.value = shimmer; pass(air, hazy); pass(back_, sheet);
    }
    if (apart) {
      const {background, matrixWorldAutoUpdate} = scene;
      scene.background = null; scene.matrixWorldAutoUpdate = false;
      if (burning) {
      fire.view.depth.value = sheet.depthTexture; fire.view.at.value.set(1 / smoke.width, 1 / smoke.height, camera.near, camera.far);
      camera.layers.set(1); renderer.setRenderTarget(smoke); renderer.setClearColor(0, 0); renderer.clear(true, false, false); renderer.render(scene, camera);
      pass(over, sheet);
      } else renderer.setRenderTarget(sheet);
      camera.layers.set(2); renderer.render(scene, camera); camera.layers.enableAll();
      scene.background = background; scene.matrixWorldAutoUpdate = matrixWorldAutoUpdate;
    }
    const s = spill.uniforms;
    s.image.value = sheet.texture; s.first.value = 1; s.px.value.set(1.6 / glow[1].width, 0); pass(spill, glow[1]);
    s.image.value = glow[1].texture; s.first.value = 0; s.px.value.set(0, 1.6 / glow[0].height); pass(spill, glow[0]);
    const last = {tube, lens, drone: above}[look], u = last.uniforms;
    u.clock.value = clock % 64; u.fade.value = fade;
    figures.needsUpdate = true;
    if (look !== 'lens') u.roughness.value = roughness; else { stamped(stamp); u.image.value = sheet.texture; u.iris.value = iris; u.slip.value = roughness; u.narrow.value = Math.min(1, 4 / 3 / aspect) * 1.12; }
    if (look === 'tube') { u.narrow.value = 4 / 3 / aspect; u.gain.value = gain; u.wash.value = wash; slide ? u.slide.value.copy(slide) : u.slide.value.set(0, 0); }
    const ratio = renderer.getPixelRatio();
    renderer.setRenderTarget(null); renderer.setClearColor(0, 1); renderer.clear(true, true, false);
    renderer.setViewport(0, 0, w / ratio, h / ratio);
    pass(last, null);
    renderer.shadowMap.enabled = true; renderer.autoClear = autoClear;
    return drawn;
  }

  // The figures, on a face 720 high and as wide as the window makes it. They keep
  // their size and their distance from the cross; a window too narrow draws them smaller.
  const X = 478, Y = 415;
  let W = 960;
  function clean() {
    const canvas = renderer.domElement, w = Math.max(240, Math.round(720 * canvas.width / canvas.height));
    if (face.width !== w) { face.width = w; figures.dispose(); }
    pen.setTransform(1, 0, 0, 1, 0, 0); pen.clearRect(0, 0, w, 720); pen.fillStyle = '#fff'; W = w;
  }
  // Puts the 960 wide face about the middle of the window, `y` kept in place.
  function about(y) { const k = Math.min(1, W / 960); pen.setTransform(k, 0, 0, k, W / 2 - 480 * k, y * (1 - k)); }
  const bar = (x, y, w, h) => pen.fillRect(x, y, w, h);
  function type(text, x, y, tall = 34) {
    pen.font = '700 34px "Courier New",Courier,monospace'; pen.lineWidth = 1.5; pen.lineJoin = 'round'; pen.strokeStyle = '#fff';
    // Every sign has the same box, as on any such tube.
    [...text].forEach((c, i) => { pen.save(); pen.translate(x + i * tall, y); pen.scale(tall * .041, tall * .0365); pen.fillText(c, 0, 0); pen.strokeText(c, 0, 0); pen.restore(); });
  }
  function cross(clock, bend) {
    bar(X - 104, Y - 3, 90, 6); bar(X + 12, Y - 3, 98, 6);
    bar(X - 4, Y - 94, 8, 80);
    // The lower stroke comes loose now and then.
    for (let i = 0; i < 27; i++) bar(X - 4 + bend * 7 * Math.sin(i * .55 + Math.floor(clock * 15) * 1.7) * Math.sin(i / 26 * Math.PI), Y + 14 + i * 3, 8, 3.4);
  }
  function road(clock, heading, bend) {
    clean(); about(0);
    // The tape of headings along the top.
    for (let i = -14; i <= 14; i++) {
      const x = 486 + (i + (heading % 1)) * 21.6, long = (i - Math.floor(heading)) % 5 === 0;
      if (x < 186 || x > 792) continue;
      bar(x - 3.5, 8, 7, long ? 34 : 24); if (long) bar(x - 14, 8, 28, 6);
    }
    pen.beginPath(); pen.moveTo(470, 44); pen.lineTo(494, 92); pen.lineTo(446, 92); pen.fill();
    type('V', 4, 114, 40);
    about(Y); cross(clock, bend);
    for (const [x, sx] of [[X - 122, 1], [X + 126, -1]]) for (const [y, sy] of [[Y - 108, 1], [Y + 108, -1]]) {
      bar(Math.min(x, x + sx * 34), Math.min(y, y + sy * 8), 34, 8); bar(Math.min(x, x + sx * 8), Math.min(y, y + sy * 42), 8, 42);
    }
  }
  function berm(clock, range, bend) {
    clean(); about(Y);
    type('100', 52, 268); type('RANGE', 704, 280);
    type('AUTO', 262, 506); type(String(range).padStart(4, '0') + ' MTRS', 534, 508);
    cross(clock, bend);
  }
  // From high above: what it looks at, how far, and a box about each thing it holds.
  function high_(clock, {lines = [], right = [], boxes = []}) {
    clean(); const k = Math.min(1, W / 900); pen.setTransform(k, 0, 0, k, 0, 0); const w = W / k, h = 720 / k, cx = w / 2, cy = h / 2;
    pen.lineWidth = 2; pen.strokeStyle = '#fff';
    for (const s of [-1, 1]) { bar(cx + s * 56 - (s < 0 ? 90 : 0), cy - 1, 90, 2); bar(cx - 1, cy + s * 56 - (s < 0 ? 60 : 0), 2, 60); }
    for (const sx of [-1, 1]) for (const sy of [-1, 1]) { const x = cx + sx * Math.min(330, w * .36), y = cy + sy * 220; bar(Math.min(x, x - sx * 44), y - 1, 44, 2); bar(x - 1, Math.min(y, y - sy * 44), 2, 44); }
    pen.font = '600 19px Menlo,"Courier New",monospace'; pen.textAlign = 'left'; lines.forEach((t, i) => pen.fillText(t, 26, 40 + i * 26));
    pen.textAlign = 'right'; right.forEach((t, i) => pen.fillText(t, w - 26, 40 + i * 26));
    pen.textAlign = 'left'; pen.font = '600 15px Menlo,"Courier New",monospace';
    for (const {x, y, r, name} of boxes) {
      const px = (x * .5 + .5) * w, py = (.5 - y * .5) * h, q = Math.max(13, r * h * .5), e = q * .45;
      for (const sx of [-1, 1]) for (const sy of [-1, 1]) { pen.beginPath(); pen.moveTo(px + sx * q, py + sy * (q - e)); pen.lineTo(px + sx * q, py + sy * q); pen.lineTo(px + sx * (q - e), py + sy * q); pen.stroke(); }
      if (name) pen.fillText(name, px - q, py - q - 7);
    }
    pen.textAlign = 'left';
  }
  // The day and the hour in a corner, as the recorder burns them in.
  function stamped(lines) {
    clean(); if (!lines) return; const k = Math.min(1, W / 760); pen.setTransform(k, 0, 0, k, 0, 0); pen.font = '700 25px "Courier New",Courier,monospace'; pen.lineWidth = 1.3; pen.strokeStyle = '#fff'; pen.textAlign = 'right';
    lines.forEach((t, i) => { const y = 720 / k - 46 - (lines.length - 1 - i) * 29; pen.fillText(t, W / k - 44, y); pen.strokeText(t, W / k - 44, y); }); pen.textAlign = 'left';
  }
  // Every step of it made ready beforehand, without holding up the page.
  async function ready() { for (const m of [over, back_, spill, tube, air, lens, above]) { quad.material = m; await renderer.compileAsync(stage, flat); } }
  return {draw, ready, road, berm, above: high_, sheet, face, air: air.uniforms};
};
