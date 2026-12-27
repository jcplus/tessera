// Shared optical path for surface contrast, airborne light and lens bloom.
// Large wind fronts cross the road; denser streamers remain close to the floor.
const squallGLSL = `
  float advection(float t,vec4 f){
    return 7.6*t+1.41*sin(1.3*t)+.28*f.x;
  }
  float squallAt(sampler2D field,vec3 p,float travel,vec4 f){
    float lane=p.z+78.-14.*sin(.011*p.x)-6.*cos(.0055*p.x);
    float height=max(0.,p.y-.006*lane*lane);
    vec2 uv=vec2(p.x+travel+.32*p.z,p.z-.058*travel+.87*height);
    vec4 front=textureLod(field,uv*vec2(.0028,.0054)+.007*f.zw,0.);
    float wind=smoothstep(.24,.74,.54*front.r+.32*front.g+.14*front.b);
    float reach=5.+13.*wind+2.*f.y;
    float bank=(1.-smoothstep(.22*reach,reach,height))*(1.-smoothstep(17.,58.,abs(lane)));
    return bank*(.011+.067*wind*wind);
  }
  float squallDepth(sampler2D field,vec3 ray,float travel,vec4 f){
    float dist=length(ray);
    if(dist<=4.) return 0.;
    float extent=min(dist,164.)-4.;
    float tau=0.;
    for(int i=0;i<5;i++){
      float d=4.+(float(i)+.5)*extent/5.;
      vec3 p=cameraPosition+ray*(d/max(dist,.001));
      tau+=squallAt(field,p,travel,f)*smoothstep(4.,32.,d);
    }
    return tau*(extent/5.);
  }
`;
