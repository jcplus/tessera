// Where the sounds come from. Each is placed in the valley: it arrives as late
// as sound does, loses its edge on the way, and leaves more of itself in the echo.
//   how loud at one metre-ish, how far it carries (m)
REGISTRY.loudness = {
  rifle:[.72,14], machine:[.80,15], heavy:[.92,17], cannon:[.92,21], main:[1.7,95], launch:[.95,36], hit:[.72,10], fall:[.45,7],
  lorryBrake:[.95,30], desertLaunch:[1.35,75],
  blast:[1.8,85], huge:[2.4,150], pop:[.9,30],
  incoming:[1.0,60], rain:[.42,13], snow:[.34,7], metal:[.24,13], stone:[.16,11], whine:[.20,16], crack:[.26,9], whizz:[.24,6], step:[.20,4], bolt:[.24,4], flare:[.5,60]
};
REGISTRY.soundstage = function(T) {
  const LOUD = REGISTRY.loudness;
  const ear = new T.Vector3(), right = new T.Vector3(1,0,0), d = new T.Vector3();
  const stage = {buses:null,ctx:null,frameTime:null,voices:[],played:0,dropped:0};
  let buffers, out, wet, glue, ears, sky, ground, music, themes = {}, theme = null, beds = {}, last = {}, room = 0, high = 0, meter = null, busy = 0, until = 0; const trace = new Float32Array(2048);

  const bytes = data=>Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer;
  // The recordings, cut out of the two strips they are packed in.
  async function recorded(ctx){
    const pack = REGISTRY.soundData, have = {shots:{},beds:{}};
    if(pack) for(const kind of ['shots','beds']) try {
      const strip = await ctx.decodeAudioData(bytes(pack[kind]));
      const cut = ([at,long],c)=>strip.getChannelData(c).slice(Math.round(at*strip.sampleRate),Math.round((at+long)*strip.sampleRate));
      for(const [name,place] of Object.entries(pack.index[kind])) have[kind][name] = kind==='shots' ? place.map(p=>cut(p,0)) : [0,1].map(c=>cut(place,c));
    } catch { console.warn('The recorded '+kind+' cannot be read; made ones take their place.'); }
    return have;
  }
  const now = ()=>stage.frameTime ?? stage.ctx.currentTime;
  // A browser may hold the sound back; what is played meanwhile would all come at once.
  const live = ()=>!!stage.ctx && !!buffers && (stage.ctx.state==='running' || !!stage.ctx.startRendering);
  stage.init = async function(context,part){
    const AC = window.AudioContext || window.webkitAudioContext;
    if(stage.ctx || !(context || AC)) return;
    const ctx = context || new AC(), rate = ctx.sampleRate;
    const {shots,beds:long,answer} = stage.bank ??= await REGISTRY.soundBank(rate,part,await recorded(ctx));
    const hold = (channels,hz=rate)=>{const b=ctx.createBuffer(channels.length,channels[0].length,hz);channels.forEach((a,i)=>b.copyToChannel(a,i));return b;};
    const gain = (v,to)=>{const g=ctx.createGain();g.gain.value=v;g.connect(to);return g;};
    // Everything meets in one compressor, as on a recorder left at one level.
    const top = ctx.createDynamicsCompressor();
    top.threshold.value=-3; top.knee.value=0; top.ratio.value=20; top.attack.value=.001; top.release.value=.09;
    const last = gain(.86,ctx.destination); top.connect(last);
    ears = ctx.createBiquadFilter(); ears.type='lowpass'; ears.frequency.value=19000; ears.Q.value=.5; ears.connect(top);
    glue = ctx.createDynamicsCompressor();
    glue.threshold.value=-11; glue.knee.value=8; glue.ratio.value=2.6; glue.attack.value=.004; glue.release.value=.21;
    // From a craft the fight is far below: thin at first hand, mostly what the slopes send up.
    sky = ctx.createBiquadFilter(); sky.type='lowpass'; sky.frequency.value=19000; sky.Q.value=.4; ground=gain(1,ears); sky.connect(ground);
    glue.connect(sky);
    out = gain(.66,glue);
    const valley = ctx.createConvolver(); valley.normalize=false; valley.buffer=hold(answer);
    valley.connect(gain(.26,glue)); wet = gain(1,valley);
    const rest = gain(1,ears);
    beds = {};
    for(const [name,channels] of Object.entries(long)){
      const s=ctx.createBufferSource(), pan=ctx.createStereoPanner(), g=gain(0,rest);
      s.buffer=hold(channels); s.loop=true; s.connect(pan); pan.connect(g); s.start(0);
      beds[name]={level:g.gain,pan:pan.pan,rate:s.playbackRate};
    }
    // The soft bars of the score are lifted, the loud ones held: neither is lost
    // under the engines nor the guns.
    const even = ctx.createDynamicsCompressor(); even.threshold.value=-20; even.knee.value=10; even.ratio.value=3; even.attack.value=.05; even.release.value=.6; const lift = gain(1.6,top); even.connect(lift);
    music = gain(0,even); stage.buses = {music:lift,effects:ground,beds:rest};
    meter = ctx.createAnalyser(); meter.fftSize = 2048; ears.connect(meter);
    const score = REGISTRY.score(24000), tune = ctx.createBufferSource();
    tune.buffer=hold(score,24000); tune.loop=true; tune.start(0);
    // Pieces of music.packed take the place of the one made here.
    const given = REGISTRY.musicData || {}, own = gain(1,music); tune.connect(own);
    themes = {own:{gain:own}};
    for(const [name,data] of Object.entries(given)) try {
      themes[name] = {buffer:await ctx.decodeAudioData(bytes(data)),gain:gain(0,music),loop:name!=='desert'};
    } catch { console.warn('The music "'+name+'" cannot be read; the built-in score plays.'); }
    buffers = Object.fromEntries(Object.entries(shots).map(([k,list])=>[k,list.map(a=>hold([a]))]));
    stage.ctx = ctx; stage.top = top;
  };
  // Another strip of recordings, for one scene: loops that go with something that moves, and voices.
  let flown=null;
  stage.add = async function(pack){
    if(!stage.ctx || !pack) return;
    try {
      const ctx=stage.ctx, strip=await ctx.decodeAudioData(bytes(pack.data)), all={};
      for(const [name,list] of Object.entries(pack.index)) all[name]=list.map(([at,long])=>{const n=Math.round(long*strip.sampleRate),b=ctx.createBuffer(1,n,strip.sampleRate);b.copyToChannel(strip.getChannelData(0).slice(Math.round(at*strip.sampleRate),Math.round(at*strip.sampleRate)+n),0);return b;});
      flown ??= {all: {}, craft: [], cabin: null, road: {}};
      Object.assign(flown.all, all);
    } catch { console.warn('The recordings of this scene cannot be read; it plays without them.'); }
  };
  const looped = (buffer,to)=>{const s=stage.ctx.createBufferSource(),f=stage.ctx.createBiquadFilter(),p=stage.ctx.createStereoPanner(),g=stage.ctx.createGain();s.buffer=buffer;s.loop=true;f.type='lowpass';f.frequency.value=900;g.gain.value=0;s.connect(f);f.connect(p);p.connect(g);g.connect(to);s.start(0,Math.random()*buffer.duration);return {rate:s.playbackRate,air:f.frequency,pan:p.pan,level:g.gain};};
  // Each helicopter by itself: higher coming, lower going, and far off only the beat of its blades.
  function fly(list,inside,dt){
    if(!flown?.all.rotor || !flown.all.cabin) return; const at=now(), to=(p,v,s=.09)=>p.setTargetAtTime(v,at,s);
    flown.cabin??=looped(flown.all.cabin[0],ears); to(flown.cabin.level,inside,.05); to(flown.cabin.air,2600);
    for(let i=0;i<Math.max(list.length,flown.craft.length);i++){
      const c=flown.craft[i]??=looped(flown.all.rotor[0],ears), o=list[i]; if(!o){to(c.level,0,.05);continue;}
      d.copy(o.p).sub(ear); const far=Math.max(1,d.length()), going=o.v?o.v.dot(d)/far:0;
      to(c.level,Math.min(1.15,1.5/(1+(far/46)**1.25))); to(c.air,Math.max(170,9500*Math.exp(-far/150)+260)); to(c.pan,Math.max(-.85,Math.min(.85,d.dot(right)/far))); to(c.rate,Math.max(.78,Math.min(1.28,343/(343+going)))*(1+.012*i));
    }
  }
  // Someone calls out: too far, too much wind to make out what.
  stage.cry = function(pos,loud,k=0,pain=0){
    const list=flown?.all[loud?'cry':'talk']; if(!live() || !list?.length) return; const ctx=stage.ctx; d.copy(pos).sub(ear); const far=d.length(), g0=(loud?1.15+1.5*pain:.42)/(1+(far/(loud?13:4))**1.4); if(g0<.012) return;
    let n=Math.floor(Math.random()*list.length); if(n===last.cry) n=(n+1)%list.length; last.cry=n;
    const s=ctx.createBufferSource(),f=ctx.createBiquadFilter(),p=ctx.createStereoPanner(),g=ctx.createGain(),e=ctx.createGain(); s.buffer=list[n]; s.playbackRate.value=.93+.14*((k*.37)%1); if(pain){ /* a scream: up, held there, and breaking */ const r=s.playbackRate,t0=now()+far/343,b=1.22+.22*((k*.61)%1); r.setValueAtTime(b*.9,t0); r.linearRampToValueAtTime(b*1.12,t0+.22); for(let i=0;i<9;i++) r.linearRampToValueAtTime(b*(1.02-.03*i+(i%2?.05:-.05)*pain),t0+.36+i*.13); } f.type='lowpass'; f.frequency.value=(700+1500*Math.exp(-far/40))*(1+.7*pain); g.gain.value=g0; p.pan.value=.75*Math.max(-1,Math.min(1,d.dot(right)/Math.max(3,far))); e.gain.value=.5;
    s.connect(f);f.connect(g);g.connect(p);p.connect(out);p.connect(e);e.connect(wet); s.onended=()=>{p.disconnect();e.disconnect();}; s.start(now()+far/343);
  };
  // Radio comes from the receiver, not from the position of a speaker in the scene.
  let radio = null;
  stage.clearRadio = function() {
    if (radio) {
      radio.stop(now());
      radio = null;
    }
    until = 0;
  };
  stage.radio = function(buffer, offset) {
    if (!live() || !buffer || offset >= buffer.duration)
      return;
    stage.clearRadio();
    const s = stage.ctx.createBufferSource(), at = now();
    s.buffer = buffer;
    s.connect(stage.top);
    s.onended = () => {
      s.disconnect();
      if (radio === s)
        radio = null;
    };
    radio = s;
    s.start(at, offset);
    until = at + buffer.duration - offset + .12;
  };
  // The film is over: what still sounds dies away, until someone listens again.
  stage.rest = function(){ if(!stage.ctx) return; stage.clearRadio(); const at=now(); for(const p of [music.gain,...Object.values(beds).map(b=>b.level),...(flown?[flown.cabin,...flown.craft,...Object.values(flown.road)].filter(Boolean).map(c=>c.level):[])]) p.setTargetAtTime(0,at,.9); };
  stage.pass = function(gain=1){ if(!live()||!flown?.all.pass) return; const s=stage.ctx.createBufferSource(),g=stage.ctx.createGain(); s.buffer=flown.all.pass[0]; g.gain.value=gain; s.connect(g); g.connect(ears); s.start(now()); };
  Object.defineProperty(stage,'live',{get:live});
  // Sets a piece going from a given second of it; what it played before gives way.
  function lay(t,from,at,over=.03){
    const {ctx}=stage, source=ctx.createBufferSource(), level=ctx.createGain();
    level.gain.setValueAtTime(0,at); level.gain.linearRampToValueAtTime(1,at+over);
    source.buffer=t.buffer; source.loop=t.loop; source.connect(level); level.connect(t.gain); source.start(at,from);
    if(t.source){ t.level.gain.setValueAtTime(1,at); t.level.gain.linearRampToValueAtTime(0,at+over); t.source.stop(at+over+.02); }
    Object.assign(t,{source,level,from,since:at});
  }
  // The blows of the battle piece, by its own seconds. The picture may be late for
  // one (it slows down for the great fires): the bar before it goes round until then.
  const BLOWS={mines:2.6,ammo:38.433,tank:55.5}, BAR=5/3;
  let waiting=[];
  stage.cue = function(name){
    const blow=BLOWS[name], t=themes.battle, at=stage.ctx?.currentTime;
    if(blow==null) return;
    waiting=waiting.filter(b=>b>blow);
    if(!live() || !t?.buffer || theme!=='battle') return;
    const off=t.from+at-t.since-blow;
    if(Math.abs(off)>.06) lay(t,blow-.015,at,.015);
  };
  function holdBar(at){
    const t=themes[theme], blow=waiting[0];
    if(theme!=='battle' || !t.buffer || blow==null || blow===BLOWS.mines) return;
    const due=t.since+blow-.04-t.from;
    if(due-at<.12) lay(t,blow-.04-BAR,Math.max(at,due));
  }
  // One piece hands over to the next, which starts from its beginning.
  function turnTo(name,over,from=0){
    if(!themes[name]) name = themes.march ? 'march' : themes.battle ? 'battle' : 'own';
    if(name===theme) return;
    if(name==='battle') waiting=Object.values(BLOWS);
    const at = now();
    for(const [k,t] of Object.entries(themes)) t.gain.gain.setTargetAtTime(k===name?1:0,at,over/3);
    const t = themes[name]; theme = name;
    if(t.buffer) lay(t,from,at);
  }

  stage.play = function(name,pos,{gain=1,pitch=1,delay=0}={}){
    if(!live()) return;
	if (name === 'desertLaunch' && !flown?.all.desertLaunch)
		name = 'launch';
	let list = flown?.all[name] ?? buffers[name];
	if (!list?.length)
		return;
    const ctx=stage.ctx, [power,reach]=LOUD[name];
    d.copy(pos).sub(ear);
    const far=d.length(), side=Math.max(-1,Math.min(1,d.dot(right)/Math.max(3,far)));
    const loud=gain*power/(1+(far/reach)**1.35);
    // The quiet go first when there are too many.
    const crowd=stage.voices.length;
    if(loud<.006 || crowd>9 && loud<.05 || crowd>18 && loud<.11 || crowd>90 && loud<.4){stage.dropped++;return;}
    if(far>75 && (name==='rifle'||name==='machine'||name==='heavy')) list=buffers.farGun;
    let pickOne=Math.floor(Math.random()*list.length);
    if(pickOne===last[name]) pickOne=(pickOne+1)%list.length;
    last[name]=pickOne;
    const s=ctx.createBufferSource(), g=ctx.createGain(), p=ctx.createStereoPanner(), at=now()+delay+far/343;
    s.buffer=list[pickOne]; s.playbackRate.value=pitch*(.955+.09*Math.random());
    g.gain.value=loud; p.pan.value=side*.8;
    // The air keeps the top for itself.
    if(far>14){
      const f=ctx.createBiquadFilter(); f.type='lowpass'; f.Q.value=.3; f.frequency.value=500+17000*Math.exp(-far/58);
      s.connect(f); f.connect(g);
    } else s.connect(g);
    g.connect(p); p.connect(out);
    // The recorded rifles bring some of the valley with them.
    const e=ctx.createGain(); e.gain.value=Math.min(1.1,(.10+far/170)*(high?1.5:1))*(/rifle|machine|heavy/.test(name)?.45:1); p.connect(e); e.connect(wet);
    // Where many go off together one hears the reports, not each one's dying away.
    let long=s.buffer.duration;
    if(crowd>14 && loud<.45 && power<1){
      const keep=.10+.5*loud; if(keep+.16<long){ g.gain.setValueAtTime(loud,at+keep); g.gain.exponentialRampToValueAtTime(loud*.01,at+keep+.16); long=keep+.17; }
    }
    stage.voices.push(at+long); stage.played++;
    s.onended=()=>{g.disconnect();p.disconnect();e.disconnect();};
    s.start(at); if(long<s.buffer.duration) s.stop(at+long);
    return loud;
  };
  // A burst near by takes the hearing for a moment, and the music with it.
  stage.blast = function(pos,scale){
    const name=scale>=3?'huge':scale>=1.1?'blast':'pop';
    if(!live()) return;
    const key=name+'At'; if(now()-(last[key]??-9)<.05) return; last[key]=now();
    const loud=stage.play(name,pos,{gain:Math.min(1.35,.7+.22*scale),pitch:1.12-.05*Math.min(4,scale)})||0;
    const at=now()+pos.distanceTo(ear)/343;
    if(loud>.75){
      ears.frequency.cancelScheduledValues(at);
      ears.frequency.setTargetAtTime(Math.max(700,5200-3600*loud),at+.05,.03);
      ears.frequency.setTargetAtTime(19000,at+.5,.5+.5*loud);
    }
    room=Math.max(room,loud);
  };
  // Per frame: where the ear is, and how near each lasting source stands.
  stage.listen = function(camera,{engines=[],fires=[],air=false,height=0,battle=0,quiet=0,tense=battle,rotor=0,dt=.016,piece=null,at:film=0,scoreLevel=1,craft=[],inside=0}){
    ear.copy(camera.position); right.set(1,0,0).applyQuaternion(camera.quaternion);
    if(!live()) return;
    room*=Math.exp(-dt*1.1);
    const at=now();
    stage.voices=stage.voices.filter(end=>end>at);
    const to=(p,v,s=.18)=>p.setTargetAtTime(v,at,s);
    const sum=(list,reach)=>{
      let level=0,lean=0,pace=0;
      for(const {p,power=1,speed=0} of list){d.copy(p).sub(ear);const far=d.length(),g=power/(1+(far/reach)**1.7);level+=g*g;lean+=g*g*d.dot(right)/Math.max(4,far);pace+=g*g*speed;}
      return [Math.sqrt(level),level?lean/level:0,level?pace/level:0];
    };
    // A cut puts the ear up there at once, not by and by.
    if(+air!==high){ high=+air; for(const p of [sky.frequency,ground.gain]) p.cancelScheduledValues(at); }
    const up=air?Math.min(1,Math.max(0,(height-6)/50)):0;
    to(sky.frequency,air?3600-2500*up:19000,.05); to(ground.gain,.46*(air?.72-.34*up:1),.05);
    fly(craft,inside,dt);
    // A piece written to the length of its film keeps with the picture.
    const noScore = piece === 'desert' && !themes.desert?.buffer;
    if (piece && themes[piece]?.buffer) {
		const t = themes[piece];
		turnTo(piece, .4, film);
		if (t.since != null && Math.abs(t.from + at - t.since - film) > .12)
			lay(t, Math.min(film, t.buffer.duration), at, .05);
	}
	else if (!noScore) {
		turnTo(!tense ? 'march' : quiet ? 'after' : 'battle', tense && !quiet ? .5 : 5);
		holdBar(at);
	}
    const [f,fp]=sum(fires,16);
    to(beds.wind.level,(air?.12:quiet?.52:battle?.26:.42)*(1-.35*Math.min(1,room)));
    to(beds.aloft.level,air?.34+.22*up:0,.07); to(beds.aloft.rate,.9+.25*up,.3);
    // Each engine passes from its idling to its pulling as it gathers way; what
    // runs on tracks is heard by its tracks.
    const way=o=>Math.min(1,Math.abs(o.speed||0)/3), share=k=>engines.map(o=>({...o,power:(o.power??1)*k(o)}));
    const run=(bed,list,most,low,by)=>{ if(!bed) return; const [l,p,v]=sum(list,13); to(bed.level,Math.min(most,most*l)); to(bed.pan,p*.7); to(bed.rate,low+by*Math.abs(v),.4); };
	const road = piece === 'desert' && flown?.all.lorryMotor && flown.all.lorryGravel;
	run(beds.diesel, road ? [] : share(o => o.tracked ? 0 : way(o)), .75, .80, .035);
	if (road) {
		const motor  = flown.road.motor ??= looped(flown.all.lorryMotor[0], ears);
		const gravel = flown.road.gravel ??= looped(flown.all.lorryGravel[0], ears);
		to(motor.air, 1800);
		to(gravel.air, 5200);
		run(motor, engines, .88, .83, .028);
		run(gravel, share(o => way(o) * Math.min(1, Math.abs(o.speed) / 8)), .64, .73, .028);
	}
	else if (flown) {
		for (const source of Object.values(flown.road))
			to(source.level, 0);
	}
    run(beds.tracks,share(o=>o.tracked?way(o):0),.85,.78,.037);
    run(beds.idle, road ? [] : share(o=>1-.85*way(o)),.62,.92,0);
    to(beds.fire.level,Math.min(1,.9*f)); to(beds.fire.pan,fp*.7);
    to(beds.rotor.level,flown?.all.rotor?0:air?.40:rotor,.07);
    to(beds.front.level,quiet?.22:battle?.07:.30,.8);
    const packed=theme!=='own', scored=piece==='desert'&&packed;
    // This score lies under the picture. What is heard of guns, engines and blasts is measured,
    // and the louder it is the further the music draws back: at once, and slowly up again.
    if(scored){ meter.getFloatTimeDomainData(trace); let e=0; for(const v of trace) e+=v*v; const loud=Math.min(1,Math.max(0,(Math.sqrt(e/trace.length)-.05)/.20)); busy=Math.max(loud,busy*Math.exp(-dt*.9)); }
    const speaking=at<until, under=1-.62*Math.max(busy,Math.min(1,room));
    const normal=scored?.73*under*scoreLevel:(packed?(quiet?1.5:tense?1.25:2.6):quiet?.26:battle?.15:.30)*(1-(packed?.10:.8)*Math.min(1,room));
    to(music.gain,noScore ? 0 : normal * (speaking ? .42 : 1),speaking?.055:scored?.19:.35);
  };
  return stage;
};
