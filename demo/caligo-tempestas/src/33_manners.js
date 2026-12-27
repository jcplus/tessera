// How a man in a fight stands, goes, lies and handles his rifle. Everything is
// solved anew for the moment: legs and back first, then the rifle, then the
// hands to it, then whatever the free hand is about. +x is the hand on the grip.
const GAITS = ['walk','run','run3'];
REGISTRY.strideAt = function(speed){
  const list = GAITS.map(k=>REGISTRY.motionData[k]);
  let i = 0; while(i<1 && speed>list[i+1].pace) i++;
  const u = Math.min(1,Math.max(0,(speed-list[i].pace)/(list[i+1].pace-list[i].pace)));
  const long = k=>list[k].pace*list[k].seconds*.95;
  // A slower step than a walk is a shorter one, not only a rarer.
  return {i,u,metres:(long(i)*(1-u)+long(i+1)*u)*Math.min(1,.45+.55*speed/list[0].pace)};
};
REGISTRY.habits = function(id){
  const r = n=>{const x=Math.sin(id*127.1+n*311.7)*43758.5453;return x-Math.floor(x);};
  return {wide:r(1)*2-1,deep:r(2)*2-1,tilt:r(3)*2-1,elbow:r(4)*2-1,bend:r(5)*2-1,tall:.955+.085*r(6),quick:.85+.3*r(7),calm:r(8)};
};
REGISTRY.poseFighter = function(root,o){
  const rig = root.userData.rig, B = rig.bones, {point,vec,reach} = limbs(root);
  const h = o.habit, t = o.time||0, floor = o.floor||(()=>0), hips = rig.pelvisBone, gun = rig.rifle, tube = rig.launcher;
  const Q = root.quaternion.constructor, still = new Q();
  const mix = (a,b,u)=>a+(b-a)*u, smooth = x=>{x=Math.min(1,Math.max(0,x));return x*x*(3-2*x);};
  const {breath,shift,glance,follow,dip} = REGISTRY.idleMotion(t*h.quick,o.id,false);
  const work = 1+2.2*(o.tired||0), air = breath*work, duck = o.duck||0, kick = o.kick||0, load = o.reload||0, flinch = o.flinch||0;
  for(const b of Object.values(B)) b.rotation.set(0,0,0);
  for(const {name,d,j,side} of rig.digits) B[name].rotation.z = -side*(d===0?.32:j===0?.16:.63);
  hips.position.x = hips.position.z = 0;
  const turnOf = bone=>{const q=new Q();for(let b=bone;b && b!==root;b=b.parent) q.premultiply(b.quaternion);return q;};
  // Where the feet belong is noted first; `legs` then takes them there, or to
  // wherever whoever keeps them on the ground says they are.
  const feet = {};
  const foot = (tag,x,y,z,yaw=0,pitch=0,pole=vec(tag==='L'?-.22:.22,.1,1))=>{ feet[tag] = {x,y,z,yaw,pitch,pole}; };
  const legs = (at=feet)=>{
    // Down until both feet are within reach.
    let short = 0;
    for(const tag of ['L','R']) if(at[tag]){
      const f = at[tag], h = point(B['thigh'+tag]), most = B['shin'+tag].position.length()+B['foot'+tag].position.length()-.004, flatWay = Math.hypot(f.x-h.x,f.z-h.z);
      const y = f.y+floor(f.x,f.z); short = Math.max(short,h.y-y-Math.sqrt(Math.max(.02,most*most-flatWay*flatWay)));
    }
    hips.position.y -= Math.min(.22,Math.max(0,short));
    for(const tag of ['L','R']) if(at[tag]){
      const f = at[tag], b = B['foot'+tag];
      reach(B['thigh'+tag],B['shin'+tag],b,vec(f.x,f.y+floor(f.x,f.z),f.z),f.pole.clone().applyAxisAngle(vec(0,1,0),.6*(f.yaw||0)));
      b.rotateY(f.yaw); if(f.turn) b.quaternion.multiply(f.turn); b.rotateX(f.pitch);
      B[tag+'sole2'].rotation.x = f.pitch>.3 ? -.72*f.pitch : 0;
    }
  };
  const aim = o.aim ? vec(...o.aim).normalize() : vec(0,0,1), rise = Math.asin(Math.max(-1,Math.min(1,aim.y)));
  // His back turns with the rifle as far as it goes; the hips follow later.
  const swing = Math.atan2(aim.x,Math.max(.2,aim.z));
  const {stance} = o, flat = stance==='prone' || stance==='crawl' || stance==='pivot', pins = stance==='pivot' ? o.pins : null;
  // The rocket tube on its way from his back to his shoulder.
  const tubed = tube && o.tube!=null, grasp = tubed ? smooth(o.tube/.6) : 0, lift = tubed ? smooth((o.tube-.55)/1.1) : 0;
  let aiming = tubed ? lift : o.hold==='aim' ? o.held : o.was==='aim' ? 1-o.held : 0;

  if(stance==='go'){
    // Between two of the engine's gaits, in step with each other.
    const {i,u} = o.gait, sum = new Map(), a = REGISTRY.motionData[GAITS[i]], b = REGISTRY.motionData[GAITS[i+1]];
    const sample = (clip,name)=>{
      const n = clip.frames.length, at = ((o.phase%1+1)%1)*n+clip.lands, k = Math.floor(at);
      return new Q().fromArray(clip.frames[k%n].turn[name]).slerp(new Q().fromArray(clip.frames[(k+1)%n].turn[name]),at-k);
    };
    const tall = clip=>{const n=clip.frames.length,at=((o.phase%1+1)%1)*n+clip.lands,k=Math.floor(at);return mix(clip.frames[k%n].y,clip.frames[(k+1)%n].y,at-k);};
    for(const name of Object.keys(a.frames[0].turn)){
      const bone = B[name], q = sample(a,name).slerp(sample(b,name),u);
      let up = bone.parent; while(up && up.isBone && !sum.has(up)) up = up.parent;
      sum.set(bone,q); bone.quaternion.copy(q);
      if(sum.has(up)) bone.quaternion.premultiply(sum.get(up).clone().invert());
    }
    hips.position.y = .92+.94*(mix(tall(a),tall(b),u)-1);
    const low = o.low||0, steps = ['L','R'].map(tag=>[tag,point(B['foot'+tag]),turnOf(B['foot'+tag])]);
    hips.position.y -= .27*low+.03*Math.min(1,o.speed/3); hips.position.x = .02*Math.sin(2*Math.PI*o.phase)*(1-u*.5);
    B.lumbar.rotateX(.10*h.bend+.52*low+.14*flinch); B.chest.rotateX(.16*low+.16*flinch); B.neck.rotateX(-.30*low);
    const ease = Math.min(1,o.speed/1.1);
    for(const [tag,p,q] of steps){
      // The slower he goes the shorter he steps; out of the hole before forward.
      const z = p.z*mix(.35,1,ease), up = Math.max(0,p.y-.09), lift = up*mix(.6,1,ease)+.10*smooth(up/.05);
      feet[tag] = {x:p.x*(1+.12*h.wide+.35*low),y:lift+.09,z,yaw:0,pitch:0,turn:q,lift,pole:vec(tag==='L'?-.18:.18,.05,1)};
    }
  } else if(stance==='roll'){
    const clip = REGISTRY.motionData[o.clip], n = clip.frames.length-1, at = Math.min(n-1e-3,o.u*n), k = Math.floor(at), f = at-k;
    takeFrame(rig,clip.frames[k],clip.frames[k+1],f);
    hips.position.x = .94*mix(clip.frames[k].at[0],clip.frames[k+1].at[0],f);
    hips.position.z = .94*mix(clip.frames[k].at[1],clip.frames[k+1].at[1],f);
  } else if(stance==='prone' || stance==='crawl'){
    const go = stance==='crawl', s = go?Math.sin(2*Math.PI*o.phase):0, c = go?Math.cos(2*Math.PI*o.phase):0, limp = o.limp||0;
    const up = go ? .10 : rise;
    hips.position.y = .165+(go?.02+.016*Math.abs(c):0); hips.position.x = .035*s;
    hips.rotation.set(1.52,0,.12*s+.05*h.wide,'XYZ');
    B.lumbar.rotation.set(-.21-.35*up+.17*duck,0,-.10*s);
    B.chest.rotation.set(-.25-.35*up+.20*duck+.008*air-.02*kick+.1*flinch,.05*h.tilt,-.12*s);
    // Small corrections of aim come out of the back; the belly stays put.
    B.lumbar.rotation.z -= .30*swing*aiming; B.chest.rotation.z -= .36*swing*aiming;
    B.neck.rotation.set(-.36+.18*duck,(1-aiming)*.35*(o.look?.[0]||0),0);
    B.head.rotation.set(-.42-.25*up+.42*duck+.1*flinch,(1-aiming)*.5*(o.look?.[0]||0),-.10*aiming);
    for(const [tag,sd] of [['L',-1],['R',1]]){
      if(go){
        // The knee on the side of the pulled arm comes up along the snow.
        const pull = Math.max(0,sd*s)*(tag==='L'?1-limp:1), z = -.80+.30*pull-.02*c;
        reach(B['thigh'+tag],B['shin'+tag],B['foot'+tag],vec(sd*(.17+.17*pull),.095+floor(sd*.2,z),z),vec(sd,-.05,.35));
        B['foot'+tag].quaternion.multiply(new Q().setFromAxisAngle(vec(1,0,0),1.25)); B['foot'+tag].rotateY(sd*.5);
      } else {
        const bent = tag==='L' ? 0 : Math.max(0,h.deep)*.55;
        B['thigh'+tag].rotation.set(-.05,0,sd*((tag==='L'?.13:.30)+.08*h.wide+.55*bent));
        B['shin'+tag].rotation.set(.07+.9*bent,0,0); B['foot'+tag].rotation.set(.62,0,sd*.35);
      }
    }
  } else if(stance==='kneeling' || stance==='search'){
    const pry = stance==='search'?1:0;
    hips.position.y = .515-.07*duck-.02*h.deep-.05*pry; hips.position.x = .012*shift;
    B.lumbar.rotation.set(.17-.3*rise*aiming+.34*duck+.006*air+.42*pry+.05*h.bend+.12*flinch,.12*(1-pry),.02*shift);
    B.chest.rotation.set(.13-.4*rise*aiming+.30*duck+.010*air-.065*kick+.22*pry+.1*flinch,.20*(1-pry),0);
    B.lumbar.rotation.y += .34*swing*aiming; B.chest.rotation.y += .40*swing*aiming;
    B.lumbar.rotation.x += .55*(o.slump||0); B.chest.rotation.x += .45*(o.slump||0);
    foot('L',-.14-.03*h.wide,.07,.37+.03*h.deep,-.16);
    foot('R',.17+.03*h.wide,.155,-.36,0,1.18,vec(.22,-1,.5));
  } else if(stance==='hands'){
    // On both knees and the left hand, on the way down to the snow or up from it.
    hips.position.y = .50; hips.position.z = -.10;
    hips.rotation.x = .62; B.lumbar.rotation.x = .24+.02*air; B.chest.rotation.set(.18,.12,.10);
    B.neck.rotation.x = -.42; B.head.rotation.x = -.38;
    foot('L',-.17-.03*h.wide,.13,-.62,.1,1.25,vec(-.3,-1,.6)); foot('R',.18+.03*h.wide,.13,-.52+.06*h.deep,-.1,1.25,vec(.3,-1,.6));
  } else if(stance==='pivot'){
    // About on the belly: the shoulders go round first, over a planted elbow,
    // and the hips are brought after them by knee and toe.
    const bend = pins.bend, up = k=>pins[k].up;
    hips.position.y = .175+.10*(up('fL')+up('fR')); hips.position.x = .10*(up('fL')-up('fR'));
    hips.rotation.set(1.50,.5*(up('fR')-up('fL')),.30*bend,'XYZ');
    B.lumbar.rotation.set(-.24+.1*duck,.5*(up('aR')-up('aL')),-.62*bend);
    B.chest.rotation.set(-.30+.16*duck+.008*air+.1*flinch,1.1*(up('aR')-up('aL')),-.68*bend);
    B.neck.rotation.set(-.34+.18*duck,0,-.30*bend); B.head.rotation.set(-.40+.35*duck,0,-.42*bend);
    for(const [tag,sd] of [['L',-1],['R',1]]){
      const p = pins['f'+tag];
      reach(B['thigh'+tag],B['shin'+tag],B['foot'+tag],vec(p.x,.095+p.up,p.z),vec(sd,-.05+2*p.up,.35));
      B['foot'+tag].quaternion.multiply(new Q().setFromAxisAngle(vec(1,0,0),1.25)); B['foot'+tag].rotateY(sd*.5);
    }
  } else if(stance==='dismount'){
    const d = o.step;
    hips.position.y = d.H; hips.rotation.x = d.hip;
    B.lumbar.rotation.x = d.lumbar+.1*flinch; B.chest.rotation.set(d.chest,.10*(d.weight||0),.08*(d.weight||0));
    for(const [tag,sd] of [['L',-1],['R',1]]){ const [x,y,z,pitch] = d.feet[tag]; foot(tag,x,y,z,0,pitch,vec(sd*.25,.1,1)); }
  } else if(stance==='yield'){
    hips.position.y = .50; B.lumbar.rotation.x = .10+.01*air; B.chest.rotation.x = .10; B.neck.rotation.x = .22; B.head.rotation.x = .18+.05*dip;
    foot('L',-.14,.15,-.36,0,1.2,vec(-.2,-1,.5)); foot('R',.15,.15,-.38,0,1.2,vec(.2,-1,.5));
  } else if(stance==='sit'){
    // Down on the snow with whatever is behind him at his back.
    hips.position.y = .135; hips.rotation.set(-.34,0,.05*h.wide);
    B.lumbar.rotation.x = .22+.012*air; B.chest.rotation.set(.20+.02*air,0,.05*h.tilt);
    B.neck.rotation.x = .12+.10*dip; B.head.rotation.set(.16+.2*Math.max(0,dip),.4*glance,.12*h.tilt);
    foot('L',-.20,.075,.76,-.35,-.3,vec(-.25,1,.2)); foot('R',.17,.07,.46+.03*shift,.15,0,vec(.18,1,.3));
  } else {
    // Upright, or as low as `low` says, the weight now on one leg, now on the other.
    const low = o.low||0, lean = .035*shift*(1-low), kickOut = o.nudge||0;
    hips.position.y = .885-.315*low-.05*duck-.012*Math.abs(shift)-.02*kickOut; hips.position.x = lean-.03*kickOut;
    hips.rotation.set(0,.10*low*(aiming),-.5*lean);
    B.lumbar.rotation.set(.05+.50*low+.25*duck+.010*air+.05*h.bend-.25*rise*aiming+.12*flinch,.16*aiming,.7*lean);
    B.chest.rotation.set(.06+.16*low+.22*duck+.012*air-.075*kick-.35*rise*aiming+.12*flinch,(1-aiming)*.12*follow+.24*aiming,0);
    B.lumbar.rotation.y += .32*swing*aiming; B.chest.rotation.y += .42*swing*aiming;
    B.lumbar.rotation.x += .5*(o.slump||0); B.chest.rotation.x += .5*(o.slump||0);
    const fz = .12+.14*low+.05*aiming;
    foot('L',-.125-.03*h.wide-.05*low,.07,fz,-.12);
    foot('R',mix(.14+.03*h.wide+.06*low,.06,kickOut),.07+.10*Math.sin(Math.PI*Math.min(1,kickOut)),mix(-.13-.20*low,.60,kickOut),mix(.42,.05,kickOut),low>.45?.45*(low-.3):0);
  }

  const lookYaw = o.look?.[0]||0, lookUp = o.look?.[1]||0;
  if(!flat && stance!=='roll' && stance!=='sit' && stance!=='yield' && stance!=='hands'){
    const free = 1-aiming, bent = turnOf(B.chest), ahead = vec(0,0,1).applyQuaternion(bent), droop = Math.asin(Math.max(-1,Math.min(1,-ahead.y)));
    const yaw = Math.max(-1.25,Math.min(1.25,lookYaw+.5*glance))*free, level = droop*.62-lookUp*free;
    // His eyes stay where he looks, whatever the back does.
    B.neck.rotation.set(-.45*level+.12*duck+.05*flinch,.38*yaw-.10*aiming,-.02*shift);
    B.head.rotation.set(-.50*level+.16*duck+.08*dip*free+.14*flinch-.04*aiming,.56*yaw-.22*aiming,-.14*aiming+.05*h.tilt*free-.04*glance*free);
  }
  B.clavicleL.rotation.z = -(.06+.16*flinch+.05*duck); B.clavicleR.rotation.z = .06+.16*flinch+.05*duck;

  // The rifle, as each way of holding it would have it.
  legs();
  const chest = point(B.chest), back = turnOf(B.chest), tip = Math.sin(Math.PI*Math.min(1,load));
  const along = (d,roll=0)=>{const q=new Q().setFromUnitVectors(vec(0,0,1),d.normalize());return q.multiply(new Q().setFromAxisAngle(vec(0,0,1),roll));};
  const holds = {
    aim(){
      const q = along(aim.clone()); q.multiply(new Q().setFromAxisAngle(vec(1,0,0),-.30*tip+.5*duck-(o.heavy?.030:.022)*kick)); q.multiply(new Q().setFromAxisAngle(vec(0,0,1),-.06-.45*tip));
      const seat = point(B.upperArmR).add(flat?vec(-.085,.055,.03):vec(-.085,.025,.10));
      const p = seat.clone().sub(vec(0,-.02,-.303+.028*kick).applyQuaternion(q));
      if(flat) p.y = Math.max(.15,p.y);
      return {p,q,seat};
    },
    // Butt in the shoulder still, the muzzle down before the left foot.
    ready(){
      const q = along(vec(-.30-.08*h.tilt,-.62-.1*h.calm,.72),-.12);
      return {q,p:point(B.upperArmR).add(vec(-.07,-.02,.10)).sub(vec(0,-.02,-.303).applyQuaternion(q))};
    },
    port(){
      const q = new Q().setFromEuler(gun.rotation.clone().set(.31+.05*Math.sin(2*Math.PI*(o.phase||0)),-1.12+.1*h.tilt,0,'YXZ'));
      return {q:q.premultiply(back),p:vec(.014,-.02+.02*Math.sin(4*Math.PI*(o.phase||0)),.30).applyQuaternion(back).add(chest)};
    },
    // Upright on the thigh, the way one waits.
    rest(){
      const q = along(vec(-.10,1,.42),.5);
      return {q,p:vec(.17,hips.position.y+.24,.27)};
    },
    // In the right hand alone.
    hand(){
      const q = along(vec(-.12,-.18,1));
      return {q,p:point(B.upperArmR).add(vec(.10,-.47,.12)).sub(vec(.019,-.04,-.119).applyQuaternion(q))};
    },
    drag(){
      if(pins) return {q:along(vec(-.28+.8*pins.bend,.10,1),.9),p:vec(pins.aR.x,.115+pins.aR.up,pins.aR.z)};
      const s = Math.sin(2*Math.PI*(o.phase||0)), q = along(vec(-.28,.10,1),.9);
      return {q,p:vec(.20,.115+.035*Math.max(0,s),.60+.15*s)};
    },
    // Let down before his chest on its sling.
    sling(){ return {q:along(vec(-.62,-.74,.26).applyQuaternion(back),.4),p:vec(-.02,-.20,.20).applyQuaternion(back).add(chest)}; },
    lap(){ return {q:along(vec(-1,.12,.25),.3),p:vec(.06,.30,.30)}; }
  };
  const now = holds[o.hold](), before = o.held<1 && o.was!==o.hold ? holds[o.was]() : now;
  gun.quaternion.slerpQuaternions(before.q,now.q,smooth(o.held)); gun.position.lerpVectors(before.p,now.p,smooth(o.held));
  function carryTube(){
    const {at,turn} = REGISTRY.launcher.slung, slung = new Q().setFromEuler(gun.rotation.clone().set(...turn,'XYZ'));
    if(!tubed){
      if(tube.parent!==B.chest){ B.chest.add(tube); tube.position.set(...at); tube.quaternion.copy(slung); }
      return;
    }
    if(tube.parent!==root) root.add(tube);
    const chest = point(B.chest), back = turnOf(B.chest), from = vec(...at).applyQuaternion(back).add(chest), seat = point(B.upperArmR).add(vec(-.065,.155,.10));
    tube.quaternion.slerpQuaternions(back.clone().multiply(slung),along(aim.clone()),smooth((lift-.15)/.85));
    // Over the shoulder, not through it.
    tube.position.lerpVectors(from,seat,lift).add(vec(.14,.24,-.02).multiplyScalar(Math.sin(Math.PI*lift)));
    tube.position.add(vec(0,0,-.03*kick).applyQuaternion(tube.quaternion));
  }
  const hands = ()=>{
  const chest = point(B.chest), back = turnOf(B.chest);
  const socket = (x,y,z)=>vec(x,y,z).applyQuaternion(gun.quaternion).add(gun.position);
  const wide = (flat?.75:.42)+.12*h.elbow, long = B.forearmL.position.length()+B.handL.position.length()-.012, armL = point(B.upperArmL);
  // As far out along the rifle as his arm goes.
  let fore = flat?.085:.155; while(fore>.02 && socket(-.012,-.02,fore).distanceTo(armL)>long) fore -= .01;
  const away = vec(wide+.2,-1,-.15), near = vec(-wide,-1,-.05);
  if(o.hold==='port' && stance==='roll'){ away.applyQuaternion(back); near.applyQuaternion(back); }
  let left = socket(-.012,-.02,fore), grip = 1;
  if(o.hold==='drag'){
    const s = Math.sin(2*Math.PI*(o.phase||0));
    left = vec(-.23,.055+.05*Math.max(0,-s),.50-.17*s); left.y += floor(left.x,left.z); near.set(-1,.15,-.3); grip = 0;
    if(pins) left.set(pins.aL.x,.055+pins.aL.up,pins.aL.z);
  } else if(o.hold==='hand') { left = point(B.upperArmL).add(vec(-.10,-.50,.10+.10*Math.sin(2*Math.PI*(o.phase||0)))); grip = 0; }
  if(stance==='hands'){ left = vec(-.24,.10,.52); left.y += floor(left.x,left.z); near.set(-1,.2,-.4); grip = 0; }
  if(stance==='dismount'){
    // Out for balance, or on whatever he leans on.
    const d = o.step; left.add(vec(-.20*(d.spread||0),.24*(d.spread||0),.10*(d.spread||0)));
    if(d.palm){ left.lerp(vec(...d.palm),d.weight); near.lerp(vec(-1,.25,-.55),d.weight); }
    grip = 0;
  }
  if(load>0 && load<1){
    // Magazine out, down to the pouch, a fresh one up.
    const well = socket(0,-.15,.05), pouch = point(B.chest).add(flat?vec(-.06,-.08,.12):vec(-.08,-.10,.24));
    left.lerp(well,smooth(load/.16)).lerp(pouch,smooth((load-.22)/.2)).lerp(well,smooth((load-.52)/.2)).lerp(socket(-.012,-.02,fore),smooth((load-.82)/.18));
  }
  if(o.errand && o.errand.w>0){
    const {kind,w,at} = o.errand, head = point(B.head), brow = turnOf(B.head), arm = point(B.upperArmL), on = (x,y,z)=>vec(x,y,z).applyQuaternion(brow).add(head);
    const beat = Math.sin(t*7.5);
    const to = {helmet:()=>on(-.10+.01*beat,.24,.10),goggles:()=>on(-.05+.05*Math.sin(t*5),.13,.20),ear:()=>on(-.15,.10,.02),
      point:()=>arm.clone().add(vec(-.10,.10,.52)),wave:()=>arm.clone().add(vec(-.22+.08*beat,.46,.18+.05*beat)),halt:()=>arm.clone().add(vec(-.16,.30,.22)),
      wound:()=>vec(...(at||[-.04,-.24,.17])).applyQuaternion(back).add(chest),strap:()=>vec(-.13,.08,.14).applyQuaternion(back).add(chest),
      down:()=>vec(...at)}[kind]();
    left.lerp(to,smooth(w)); grip = 1-smooth(w);
    if(kind!=='down') near.set(-1,-.5,.1);
  }
  let right = o.hold==='sling' || o.hold==='drag' || o.hold==='aim' || o.hold==='ready' || o.hold==='port' || o.hold==='rest' || o.hold==='hand' || o.hold==='lap' ? socket(.019,-.04,-.119) : null;
  if(tubed){
    // One hand behind his neck for it, then both bring it over.
    const on = (x,y,z)=>vec(x,y,z).applyQuaternion(tube.quaternion).add(tube.position), arm = point(B.upperArmR);
    const hold = on(0,-.09*lift,mix(.30,-.02,lift)), far = hold.clone().sub(arm), most = B.forearmR.position.length()+B.handR.position.length()-.02;
    if(far.length()>most) hold.copy(arm).add(far.setLength(most));
    right = right.lerp(hold,grasp); left.lerp(on(-.02,-.06,.20),smooth((o.tube-1.0)/.6)); near.set(-.5,-1,.1); away.lerp(vec(1,.15,-.2),grasp*(1-lift));
    grip *= 1-smooth((o.tube-.9)/.5);
  }
  if(stance==='yield'){
    const p = point(B.head);
    reach(B.upperArmR,B.forearmR,B.handR,p.clone().add(vec(.09,.17,-.03)),vec(1,.15,-.1));
    reach(B.upperArmL,B.forearmL,B.handL,p.add(vec(-.09,.17,-.03)),vec(-1,.15,-.1));
    gun.position.set(.62,.05+floor(.62,.2),.25); gun.quaternion.copy(along(vec(.35,0,1),1.5));
  } else {
    reach(B.upperArmR,B.forearmR,B.handR,right,away);
    B.handR.quaternion.multiply(tubed ? gun.quaternion.clone().slerp(tube.quaternion,grasp) : gun.quaternion);
    reach(B.upperArmL,B.forearmL,B.handL,left,near);
    if(grip>0) B.handL.quaternion.slerp(B.handL.quaternion.clone().multiply(gun.quaternion).multiply(new Q().setFromAxisAngle(vec(0,0,1),-.81)),grip);
  }
  };
  if(tube) carryTube();
  hands();
  const mag = rig.mag ??= gun.getObjectByName('rifle_mag');
  mag.visible = !(load>.2 && load<.62);
  gun.visible = true;
  return {feet:feet.L?feet:null,legs,hands};
};
