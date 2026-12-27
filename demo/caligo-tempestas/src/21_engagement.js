REGISTRY.ridgeStop = -25;
// Resolve the earliest contact along a frame's travel, not just its endpoint.
REGISTRY.firstContact = function(a,b,units,height){
  const dx=b.x-a.x, dy=b.y-a.y, dz=b.z-a.z;
  const length2=dx*dx+dy*dy+dz*dz;
  if(!length2) return null;
  let t=Infinity, unit=null;
  for(const u of units){
    if(!u.alive || u.mountedOn || u.dismount) continue;
    const p=u.mesh.position;
    const infantry=u.initialPose!=null;
    const small=u.type==='scout';
    const radius=infantry?.74:small?1.4:u.type?2.45:2.05;
    const x=a.x-p.x, y=a.y-p.y-(infantry?.95:small?1.05:1.7), z=a.z-p.z;
    const proj=x*dx+y*dy+z*dz;
    const c=x*x+y*y+z*z-radius*radius;
    const disc=proj*proj-length2*c;
    if(disc<0) continue;
    const entry=c<=0?0:(-proj-Math.sqrt(disc))/length2;
    if(entry>=0 && entry<=1 && entry<t){ t=entry; unit=u; }
  }
  const steps=Math.ceil(Math.sqrt(length2));
  for(let i=0;i<=steps && i/steps<t;i++){
    const f=i/steps;
    if(a.y+dy*f<=height(a.x+dx*f,a.z+dz*f)) return {t:f,unit:null};
  }
  return unit?{t,unit}:null;
};
REGISTRY.nextContact = function(column,current){
  const start=column.indexOf(current);
  for(let i=1;i<=column.length;i++){
    const e=column[(start+i)%column.length];
    if(e.alive) return e;
  }
  return null;
};
