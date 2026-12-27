// A shot: when it starts, what it is taken on, how the camera is held, and its
// first and last framing: eye xyz and aim xyz from the subject in road/world
// metres, then the vertical field of view.
//   hand  on somebody's shoulder    long  a long lens on a tripod
//   rig   bolted to the vehicle     air   the drone
//   heat  the drone's other eye
// `stay` leaves the eye where the subject was at the cut, and pans after it.
// `way` puts more places between the two for a craft to fly through.
// `snap` is a zoom made in haste: seconds into the shot, and how much closer.
// The second derivatives of the smoothest curve through some places.
function spline(line) {
  const n = line.length-1, wide = line[0].length, m = line.map(()=>new Array(wide).fill(0));
  for(let j=0;j<wide;j++) {
    const c = [0], d = [0];
    for(let k=1;k<n;k++) { const w = 4-c[k-1]; c[k] = 1/w; d[k] = (6*(line[k-1][j]-2*line[k][j]+line[k+1][j])-d[k-1])/w; }
    for(let k=n-1;k>0;k--) m[k][j] = d[k]-c[k]*m[k+1][j];
  }
  return m;
}
function shotIn(shots,end,t) {
  const i = shots.findLastIndex(shot=>shot.t<=t);
  if(i<0) return null;
  const shot = shots[i], {t:begin,a,b=a,snap} = shot;
  const age = t-begin;
  const f = Math.min(1,age/((shots[i+1]?.t??end)-begin));
  const u = f*f*(3-2*f);
  let values = a.map((v,j)=>v+u*(b[j]-v)), bank = 0;
  if(shot.way) {
    // One smooth line through every place, straight at both ends, so that neither
    // the craft nor its lean ever jerks. The eye below it is a little late.
    const line = [a,...shot.way,b], long = (shots[i+1]?.t??end)-begin, w = age/long, n = line.length-1;
    const bend = shots.bends?.get(shot) ?? spline(line);
    (shots.bends ??= new Map()).set(shot,bend);
    const at = x=>{
      const s = Math.min(1.25,Math.max(-.25,x))*n, k = Math.min(n-1,Math.max(0,Math.floor(s))), r = s-k, q = 1-r;
      if(r<0 || r>1){ const o = r>1; return line[k].map((v,j)=>{ const m = line[k+1][j], d = m-v+(o?bend[k][j]+2*bend[k+1][j]:-2*bend[k][j]-bend[k+1][j])/6; return o ? m+d*(r-1) : v+d*r; }); }
      return line[k].map((v,j)=>q*v+r*line[k+1][j]+((q*q*q-q)*bend[k][j]+(r*r*r-r)*bend[k+1][j])/6);
    };
    values = at(w).slice(0,3).concat(at(w-.16/long).slice(3));
    const h = .7/long, [p,q,m] = [at(w-h),at(w),at(w+h)];
    const vx = (m[0]-p[0])/1.4, vz = (m[2]-p[2])/1.4, ax = (m[0]-2*q[0]+p[0])/.49, az = (m[2]-2*q[2]+p[2])/.49;
    bank = .16*Math.tanh((vx*az-vz*ax)/(Math.hypot(vx,vz)+4)/9.8/.16);
  }
  if(snap) {
    const s = Math.max(0,age-snap[0]);
    // Past the mark, then back to it.
    values[6] /= 1+(snap[1]-1)*(1-Math.exp(-11*s)*(Math.cos(9*s)+1.1*Math.sin(9*s)));
  }
  return {...shot,index:i,age,values,bank};
}
// The march, cut like footage brought home: places and people out of order,
// the camera seldom where it would like to be. `clock` is the second of the
// column's own time at which a shot was taken.
REGISTRY.reel = function(column) {
  const shots = [
    {t:0,   on:'cmdapc',how:'air', clock:2,  a:[-92,64,58, 30,0,0,46],way:[[-58,38,44, 27,1,0,50],[-26,25,34, 25,1,0,53]],b:[6,22,31, 24,1,-2,54]},
    {t:6.6, on:'ifv1',  how:'hand',clock:3,  a:[21,1.5,12, 1,1.5,0,26],b:[21,1.6,12.4, 0,1.5,0,29],stay:true},
    {t:10.6,on:'ifv2',  how:'rig', clock:5,  a:[1.2,2.9,8.2, -1.9,2.2,1.3,19]},
    {t:13,  on:'scout1',how:'hand',clock:2,  a:[5,1.5,5, 0,1.2,0,27],b:[3.6,1.7,5.2, 0,1.2,0,25]},
    {t:16.2,on:'ifv3',  how:'rig', clock:6,  a:[7,.95,4.6, 1.2,.6,1,34]},
    {t:18.6,on:'ifv1',  how:'long',clock:1,  a:[62,5.5,17, 0,1.8,0,11],b:[62,5.5,17, 0,1.8,0,10],stay:true,snap:[2.1,1.45]},
    {t:23.4,on:'ammo',  how:'air', clock:8,  a:[-46,46,-30, 6,0,0,44],way:[[-28,39,-34, 6,0,0,47],[-10,33,-35, 5,0,0,49]],b:[6,29,-34, 4,0,0,50]},
    {t:28.2,on:'ammo',  how:'hand',clock:4,  a:[6.4,2.1,8.4, -.5,1.15,6.2,31],b:[5,2,8.8, -.6,1.15,6.2,31]},
    {t:31.8,on:'tank',  how:'long',clock:9,  a:[34,1.5,5.5, 0,2,0,15],b:[34,1.5,5.5, 0,2.1,0,14],stay:true},
    {t:35.6,on:'tank',  how:'rig', clock:12, a:[8.4,1.1,4.7, 1.8,.75,1.2,33]},
    {t:38,  on:'ifv2',  how:'hand',clock:9,  a:[2.4,2.6,-8.4, -1.7,2.35,-1.3,16],b:[2,2.6,-8.6, -1.7,2.35,-1.3,15],snap:[1.1,1.3]},
    {t:41,  on:'cmdapc',how:'heat',clock:9,  a:[30,60,44, 4,0,0,30],b:[18,58,46, 6,0,0,30],snap:[1.9,1.9]},
    {t:45,  on:'ridge', how:'hand',clock:12.4,a:[13,3.2,12, 0,2.4,0,30],b:[10.5,3,12.5, 0,2.2,0,29]},
    {t:49.2,on:'cmdapc',how:'long',clock:11, a:[27,2.4,15, 0,2.6,0,21],b:[27,2.4,15, 0,2.6,0,20],stay:true},
    {t:52.4,on:'truck2',how:'hand',clock:8,  a:[21,1.6,-12.5, 0,1.7,0,25],stay:true},
    {t:55.6,on:'actual',how:'long',clock:15.6,a:[-8,4,9, 0,2.7,0,20],b:[-7,3.8,9, 0,2.7,0,19]},
    {t:58.8,on:'ifv3',  how:'air', clock:12, a:[22,9,22, 0,1,0,50],way:[[30,30,34, 0,0,0,50],[14,58,56, -4,0,4,50]],b:[-18,86,70, -8,0,10,52]}
  ];
  const duration = 66;
  const shotAt = t => shotIn(shots,duration,t);
  const clock  = t => {const shot=shotAt(Math.min(t,duration-1e-6));return shot.clock+shot.age;};
  // Evaluate the same braking controller for playback and arbitrary seeks.
  // These are transforms only; no rendered frames or reference pixels are stored.
  const sim = column.map(({x,speed,type,zOff})=>({x,speed,type,zOff,travel:0,curSpeed:speed,alive:true}));
  const samples = [];
  function at(seconds) {
    const tick = seconds*20, i = Math.floor(tick);
    while(samples.length<=i+1){
      samples.push(sim.map(e=>[e.x,e.travel,e.curSpeed]));
      REGISTRY.advanceColumn(sim,.05,false);
    }
    return samples[i].map((a,j)=>a.map((v,k)=>v+(samples[i+1][j][k]-v)*(tick-i)));
  }
  // By the column's own time.
  function sample(seconds) {
    at(seconds).forEach(([x,travel,speed],j)=>Object.assign(column[j],{x,travel,curSpeed:speed}));
  }
  const placeAt = (id,seconds)=>at(seconds)[column.findIndex(e=>e.id===id)]?.[0];
  return {duration,shots,shotAt,clock,sample,placeAt};
};
