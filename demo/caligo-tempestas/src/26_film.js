// The picture as a lens and film would take it: corners closed in, light that
// spills over, an eye that adjusts, a curve that holds bright fire, and grain.
REGISTRY.film=function(T,renderer){
  // Everything in the scene is mixed as display values, so the sheet keeps them
  // as they are, only without the ceiling; the steps below work in light.
  const sheet=new T.WebGLRenderTarget(4,4,{type:T.HalfFloatType,samples:4,colorSpace:T.SRGBColorSpace,
    minFilter:T.LinearFilter,magFilter:T.LinearFilter,generateMipmaps:false,depthTexture:new T.DepthTexture(4,4,T.UnsignedIntType)});
  sheet.isXRRenderTarget=true;
  const plain=(type=T.HalfFloatType)=>new T.WebGLRenderTarget(4,4,{type,depthBuffer:false,minFilter:T.LinearFilter,magFilter:T.LinearFilter,generateMipmaps:false});
  const corners=plain(), calm=plain(), chain=Array.from({length:6},()=>plain()), eyes=[plain(),plain()];
  const flat=new T.OrthographicCamera(-1,1,1,-1,0,1), stage=new T.Scene();
  const quad=new T.Mesh(new T.PlaneGeometry(2,2),null);
  quad.frustumCulled=false; stage.add(quad);
  const HEAD=`
    varying vec2 uv_;
    float ign(vec2 p){return fract(52.9829189*fract(dot(p,vec2(.06711056,.00583715))));}
    vec3 lightOf(vec3 c){c=max(c,0.);return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(.04045,c));}
    vec3 shown(vec3 c){c=max(c,0.);return mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,step(.0031308,c));}
    float luma(vec3 c){return dot(c,vec3(.2126,.7152,.0722));}
  `;
  const step=(uniforms,fragmentShader)=>new T.ShaderMaterial({uniforms,depthTest:false,depthWrite:false,toneMapped:false,blending:T.NoBlending,
    vertexShader:'varying vec2 uv_;void main(){uv_=uv;gl_Position=vec4(position.xy,0.,1.);}',fragmentShader:HEAD+fragmentShader});
  const v=x=>({value:x});

  // The sky a point sees past its neighbours, along three lines through it.
  const close=step({depth:v(sheet.depthTexture),proj:v(new T.Matrix4()),back:v(new T.Matrix4()),px:v(new T.Vector2())},`
    uniform sampler2D depth; uniform mat4 proj,back; uniform vec2 px;
    vec3 placeAt(vec2 u){vec4 p=back*vec4(u*2.-1.,textureLod(depth,u,0.).r*2.-1.,1.);return p.xyz/p.w;}
    void main(){
      float d=textureLod(depth,uv_,0.).r;
      if(d>=1.){gl_FragColor=vec4(1.,1e4,0.,1.);return;}
      vec3 p=placeAt(uv_),v=normalize(-p);
      vec3 l=p-placeAt(uv_-vec2(px.x,0.)),r=placeAt(uv_+vec2(px.x,0.))-p;
      vec3 b=p-placeAt(uv_-vec2(0.,px.y)),t=placeAt(uv_+vec2(0.,px.y))-p;
      vec3 n=normalize(cross(abs(l.z)<abs(r.z)?l:r,abs(b.z)<abs(t.z)?b:t));
      float away=-p.z,r0=clamp(away*.05,.45,2.6),sight=min(r0*proj[1][1]/away*.5,.16);
      p+=n*away*.0012;
      float spin=ign(gl_FragCoord.xy),shift=fract(spin*7.31+.5),sum=0.;
      for(int k=0;k<3;k++){
        float a=(float(k)+spin)*1.0471976; vec2 w=vec2(cos(a),sin(a));
        vec3 wv=vec3(w,0.),side=normalize(cross(wv,v)),along=normalize(wv-v*dot(wv,v));
        vec3 pn=n-side*dot(n,side); float ln=length(pn),cn=clamp(dot(pn,v)/max(ln,1e-4),-1.,1.);
        float at=sign(dot(pn,along))*acos(cn); vec2 h=vec2(-1.);
        for(int s=0;s<2;s++) for(int j=0;j<4;j++){
          float q=(float(j)+shift)/4.;
          vec2 u=uv_+(s==0?-1.:1.)*w*vec2(px.x/px.y,1.)*max(q*q*sight,float(j+1)*1.5*px.y);
          vec3 o=placeAt(u)-p; float len=length(o),fall=clamp(1.5-len/r0*1.5,0.,1.);
          float c=mix(-1.,dot(o,v)/max(len,1e-4),fall);
          if(s==0) h.x=max(h.x,c); else h.y=max(h.y,c);
        }
        vec2 e=vec2(-acos(clamp(h.x,-1.,1.)),acos(clamp(h.y,-1.,1.)));
        e=at+clamp(e-at,vec2(-1.5707963),vec2(1.5707963));
        vec2 arc=.25*(-cos(2.*e-at)+cn+2.*e*sin(at)); sum+=ln*(arc.x+arc.y);
      }
      gl_FragColor=vec4(clamp(sum/3.,0.,1.),away,0.,1.);
    }`);
  const calmer=step({image:v(null),way:v(new T.Vector2())},`
    uniform sampler2D image; uniform vec2 way;
    void main(){
      vec4 c=texture2D(image,uv_); float sum=c.x,w=1.;
      for(int i=-3;i<=3;i++) if(i!=0){
        vec4 q=texture2D(image,uv_+way*float(i));
        float k=exp(-float(i*i)/8.)*exp(-abs(q.y-c.y)/(.04*c.y+.02));
        sum+=q.x*k; w+=k;
      }
      gl_FragColor=vec4(sum/w,c.yzw);
    }`);
  const down=step({image:v(null),px:v(new T.Vector2()),first:v(0)},`
    uniform sampler2D image; uniform vec2 px; uniform float first;
    vec3 at(float x,float y){vec3 c=texture2D(image,uv_+vec2(x,y)*px).rgb;
      // One very bright grain must not flash over the whole picture.
      if(first>.5){c=min(lightOf(c),vec3(24.));c/=1.+.12*luma(c);} return c;}
    void main(){
      vec3 c=.125*at(0.,0.)+.125*(at(-1.,-1.)+at(1.,-1.)+at(-1.,1.)+at(1.,1.))
        +.0625*(at(-2.,0.)+at(2.,0.)+at(0.,-2.)+at(0.,2.))+.03125*(at(-2.,-2.)+at(2.,-2.)+at(-2.,2.)+at(2.,2.));
      gl_FragColor=vec4(c,1.);
    }`);
  const up=step({image:v(null),px:v(new T.Vector2())},`
    uniform sampler2D image; uniform vec2 px;
    vec3 at(float x,float y){return texture2D(image,uv_+vec2(x,y)*px).rgb;}
    void main(){gl_FragColor=vec4((4.*at(0.,0.)+2.*(at(-1.,0.)+at(1.,0.)+at(0.,-1.)+at(0.,1.))+at(-1.,-1.)+at(1.,-1.)+at(-1.,1.)+at(1.,1.))/16.,1.);}`);
  up.blending=T.CustomBlending; up.transparent=true;
  up.blendEquation=T.AddEquation; up.blendSrc=T.OneFactor; up.blendDst=T.OneFactor;
  const adapt=step({image:v(null),last:v(null),rate:v(1)},`
    uniform sampler2D image,last; uniform float rate;
    void main(){
      float sum=0.;
      for(int j=0;j<5;j++) for(int i=0;i<8;i++)
        sum+=log(.004+luma(texture2D(image,(vec2(float(i),float(j))+.5)/vec2(8.,5.)).rgb));
      float now=exp(sum/40.),was=texture2D(last,vec2(.5)).r;
      gl_FragColor=vec4(was>0.?mix(was,now,rate):now,0.,0.,1.);
    }`);
  const finish=step({image:v(sheet.texture),glare:v(chain[0].texture),shade:v(calm.texture),depth:v(sheet.depthTexture),eye:v(null),
      px:v(new T.Vector2()),sec:v(0),thermal:v(0),near:v(1),far:v(1),crisp:v(0)},`
    uniform sampler2D image,glare,shade,depth,eye; uniform vec2 px; uniform float sec,thermal,near,far,crisp;
    float hash(vec2 p){p=fract(p*vec2(443.897,441.423));p+=dot(p,p.yx+19.19);return fract((p.x+p.y)*p.x);}
    void main(){
      vec2 c=uv_-.5; float r2=dot(c,c);
      vec2 split=c*r2*.0042*(1.-thermal);
      vec3 col=vec3(texture2D(image,uv_+split).r,texture2D(image,uv_).g,texture2D(image,uv_-split).b);
      // Drawn smaller than shown: some of the edge is given back.
      if(crisp>0.){
        vec3 a=texture2D(image,uv_+vec2(px.x,0.)).rgb,b=texture2D(image,uv_-vec2(px.x,0.)).rgb,d=texture2D(image,uv_+vec2(0.,px.y)).rgb,e=texture2D(image,uv_-vec2(0.,px.y)).rgb;
        vec3 lo=min(min(a,b),min(d,e)),hi=max(max(a,b),max(d,e));
        col=clamp(col+(col-(a+b+d+e)*.25)*crisp,min(lo,col),max(hi,col));
      }
      col=lightOf(col);
      vec2 s=texture2D(shade,uv_).xy;
      float z=near*far/(far-texture2D(depth,uv_).r*(far-near));
      // Mist, flame and falling snow hang in front of the corners behind them.
      float bright=luma(col);
      float hold=exp(-z*.0125)*(1.-smoothstep(.35,.8,bright))*exp(-abs(s.y-z)/(.1*z+.1));
      float open=mix(1.,s.x,hold*.92);
      col*=mix(vec3(open),vec3(1.),vec3(.0,.03,.08)*(1.-open));
      vec3 spill=texture2D(glare,uv_).rgb/6.;
      col=mix(col,spill,.075+.02*thermal);
      col+=max(spill-.62,0.)*.62;
      float mean=max(.02,texture2D(eye,vec2(.5)).r);
      col*=clamp(pow(.33/mean,.42),.62,1.22);
      // Straight up to the middle, then ever slower towards white.
      vec3 over=max(col-.42,0.);
      col=min(col,vec3(.42))+.58*(1.-exp(-over/.58));
      vec3 k=shown(col);
      float y=luma(k);
      k=mix(k,k*k*(3.-2.*k),.17);
      k=mix(vec3(y),k,mix(1.05,0.,thermal*.6));
      k+=(1.-thermal)*(vec3(-.006,.0,.008)*(1.-y)+vec3(.007,.002,-.006)*y);
      k*=1.-.62*r2*r2-.2*r2;
      k+=(hash(uv_/px*.37+fract(sec*7.13)*vec2(3.1,5.7))-.5)*(.030-.014*y);
      gl_FragColor=vec4(k,1.);
    }`);
  // Fire and smoke are soft and dear: drawn at half the size, then laid over.
  const smoke=plain(), over=step({image:v(smoke.texture)},'uniform sampler2D image; void main(){gl_FragColor=texture2D(image,uv_);}');
  over.blending=T.CustomBlending; over.transparent=true; over.blendEquation=T.AddEquation; over.blendSrc=T.OneFactor; over.blendDst=T.OneMinusSrcAlphaFactor;
  // Layer 1 is fire, layer 2 what hangs in the air before it.
  const sorted=new WeakSet();
  function sort(scene){
    for(const top of scene.children) if(!sorted.has(top)){
      sorted.add(top);
      top.traverse(o=>{ if(o.isLight) o.layers.enableAll(); else if(o.isMesh && o.material.transparent && o.renderOrder>=4) o.layers.set(2); });
    }
  }
  let wide=0,high=0,turn=0,then=0,share=1;
  function pass(material,target){
    quad.material=material;
    renderer.setRenderTarget(target);
    renderer.render(stage,flat);
  }
  function size(w,h){
    if(w===wide && h===high) return;
    wide=w; high=h;
    sheet.setSize(w,h);
    smoke.setSize(w>>1,h>>1);
    corners.setSize(w>>1,h>>1); calm.setSize(w>>1,h>>1);
    chain.forEach((t,i)=>t.setSize(Math.max(2,w>>i+1),Math.max(2,h>>i+1)));
    for(const t of eyes) t.setSize(1,1);
    finish.uniforms.px.value.set(1/w,1/h);
  }
  function draw(scene,camera,thermal=false,fire=null){
    const canvas=renderer.domElement;
    // Never more points than are of use, and fewer when the card falls behind.
    const part=share*Math.min(1,Math.sqrt(1.6e6/(canvas.width*canvas.height)));
    size(Math.round(canvas.width*part),Math.round(canvas.height*part));
    finish.uniforms.crisp.value=part<.98?1.1*(1-part)+.15:0;
    const {autoClear}=renderer, info=renderer.info;
    const burning=!!fire?.active.some(i=>i.mesh.visible);
    sort(scene);
    renderer.setRenderTarget(sheet);
    if(burning) camera.layers.set(0); else camera.layers.enableAll();
    renderer.render(scene,camera);
    const drawn={triangles:info.render.triangles,calls:info.render.calls};
    const shadows=renderer.shadowMap.enabled;
    if(burning){
      const {background,matrixWorldAutoUpdate}=scene;
      scene.background=null; scene.matrixWorldAutoUpdate=false; renderer.shadowMap.enabled=false; renderer.autoClear=false;
      fire.view.depth.value=sheet.depthTexture;
      fire.view.at.value.set(1/smoke.width,1/smoke.height,camera.near,camera.far);
      camera.layers.set(1); renderer.setRenderTarget(smoke); renderer.setClearColor(0,0); renderer.clear(true,false,false); renderer.render(scene,camera);
      pass(over,sheet);
      camera.layers.set(2); renderer.render(scene,camera);
      camera.layers.enableAll();
      scene.background=background; scene.matrixWorldAutoUpdate=matrixWorldAutoUpdate;
    }
    renderer.shadowMap.enabled=false;
    renderer.autoClear=false;
    const u=close.uniforms;
    u.proj.value.copy(camera.projectionMatrix); u.back.value.copy(camera.projectionMatrixInverse);
    u.px.value.set(2/wide,2/high);
    pass(close,corners);
    // Along, across, and the last round into the sheet the picture reads.
    calmer.uniforms.image.value=corners.texture; calmer.uniforms.way.value.set(2/wide,0); pass(calmer,calm);
    calmer.uniforms.image.value=calm.texture; calmer.uniforms.way.value.set(0,2/high); pass(calmer,corners);
    finish.uniforms.shade.value=corners.texture;
    let from=sheet;
    chain.forEach((t,i)=>{
      down.uniforms.image.value=from.texture; down.uniforms.first.value=+!i;
      down.uniforms.px.value.set(1/from.width,1/from.height);
      pass(down,t); from=t;
    });
    const now=performance.now(), dt=Math.min(.2,(now-then)/1000); then=now;
    adapt.uniforms.image.value=chain[4].texture; adapt.uniforms.last.value=eyes[turn].texture;
    adapt.uniforms.rate.value=1-Math.exp(-dt*2.6);
    turn^=1; pass(adapt,eyes[turn]);
    for(let i=chain.length-1;i>0;i--){
      up.uniforms.image.value=chain[i].texture; up.uniforms.px.value.set(1/chain[i].width,1/chain[i].height);
      pass(up,chain[i-1]);
    }
    Object.assign(finish.uniforms.sec,{value:now/1000%64});
    finish.uniforms.eye.value=eyes[turn].texture;
    finish.uniforms.thermal.value=+thermal;
    finish.uniforms.near.value=camera.near; finish.uniforms.far.value=camera.far;
    pass(finish,null);
    renderer.autoClear=autoClear;
    renderer.shadowMap.enabled=shadows;
    return drawn;
  }
  return {draw,sheet,get share(){return share;},set share(x){share=x;}};
};

// What an overcast sky and lit snow throw on metal, ice and cloth from all sides.
REGISTRY.overcast=function(T,renderer){
  const dome=new T.Mesh(new T.SphereGeometry(10,32,24),new T.ShaderMaterial({side:T.BackSide,depthWrite:false,
    vertexShader:'varying vec3 way;void main(){way=position;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}',
    fragmentShader:`varying vec3 way;
      void main(){
        vec3 w=normalize(way);
        // Brightest overhead, a third of that at the edge; a pale patch where the sun stands.
        vec3 sky=vec3(.74,.79,.9)*(1.+2.*max(w.y,0.))/3.;
        sky+=vec3(1.,.95,.86)*.9*pow(max(0.,dot(w,normalize(vec3(63.,178.,46.)))),14.);
        vec3 snow=vec3(.40,.43,.5)*(1.-.25*-min(w.y,0.));
        gl_FragColor=vec4(mix(snow,sky,smoothstep(-.06,.08,w.y)),1.);
      }`}));
  const scene=new T.Scene();
  scene.add(dome);
  const maker=new T.PMREMGenerator(renderer);
  const map=maker.fromScene(scene,.02).texture;
  maker.dispose(); dome.geometry.dispose(); dome.material.dispose();
  return map;
};
