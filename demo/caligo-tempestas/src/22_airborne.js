// What the drone's operator sees over the picture.
REGISTRY.telemetry = function(ctx,cam,t,ground){
  const w=ctx.canvas.width,h=ctx.canvas.height;
  const pos=cam.position;
  const m=cam.matrixWorld.elements;
  const hdg=(Math.atan2(-m[8],m[10])*180/Math.PI+360)%360;
  const tilt=Math.asin(-m[9])*180/Math.PI;
  const pad=(n,d=2)=>String(Math.floor(n)).padStart(d,'0');
  ctx.clearRect(0,0,w,h);
  ctx.save();
  ctx.translate(w/2,h/2);
  ctx.scale(w/1920,h/1080);
  const vignette=ctx.createRadialGradient(0,0,330,0,0,1130);
  vignette.addColorStop(0,'rgba(6,13,19,0)');
  vignette.addColorStop(1,'rgba(6,13,19,.39)');
  ctx.fillStyle=vignette;
  ctx.fillRect(-960,-540,1920,1080);
  const ink='#f4f9f7',accent='#ffc982';
  ctx.fillStyle='rgba(8,17,23,.66)';
  ctx.fillRect(-896,-486,343,52);
  ctx.fillRect(601,-486,295,52);
  ctx.fillRect(-896,425,420,60);
  ctx.fillRect(631,435,265,50);
  ctx.fillStyle='#fa604b';
  ctx.fillRect(-896,425,5,60);
  ctx.beginPath();ctx.arc(629,-460,8,0,Math.PI*2);ctx.fill();
  ctx.shadowColor='#0b161b';ctx.shadowBlur=4;
  function text(s,x,y,size=21,col=ink,align='left'){
    ctx.font='600 '+size+'px Menlo, "PingFang SC", monospace';
    ctx.textBaseline='middle';ctx.textAlign=align;ctx.fillStyle=col;ctx.fillText(s,x,y);
  }
  function line(x,y,u,v){
    ctx.beginPath();ctx.moveTo(x,y);ctx.lineTo(u,v);ctx.stroke();
  }
  ctx.strokeStyle=ink;ctx.lineWidth=1.8;
  text('UAV  03   /   ICE FJORD',-873,-459,22);
  const frame=Math.floor(t*30+.001);
  text('REC   '+pad(frame/1800)+':'+pad(frame/30%60)+':'+pad(frame%30),650,-459,22);
  text('热成像',-873,457,26);
  text('WHOT',-606,457,18,accent);
  text('CALIGO TEMPESTAS',763,461,22,ink,'center');
  text('HDG  '+pad(hdg,3)+'°',0,-465,23,ink,'center');
  for(let i=-14;i<=14;i++){
    const x=(i-hdg+Math.floor(hdg))*16;
    line(x,-438,x,-438+((Math.floor(hdg)+i)%5===0?15:6));
  }
  ctx.strokeStyle=accent;line(0,-428,0,-410);ctx.strokeStyle=ink;
  for(const s of [-1,1]){
    for(const r of [-1,1]){
      line(s*105,r*70,s*78,r*70);line(s*105,r*70,s*105,r*46);
      line(s*889,r*382,s*850,r*382);line(s*889,r*382,s*889,r*343);
    }
    line(8*s,0,29*s,0);line(0,8*s,0,29*s);
    for(let i=-6;i<=6;i++)line(s*826,i*22,s*(826+(i%3?9:22)),i*22);
  }
  text('AGL',-807,-19,17);text((pos.y-ground(pos.x,pos.z)).toFixed(1)+' M',-807,12,23);
  text('GIMBAL',807,-19,17,ink,'right');text(tilt.toFixed(1)+'°',807,12,23,ink,'right');
  text('EO   '+(Math.tan(Math.PI/6)/Math.tan(cam.fov*Math.PI/360)).toFixed(1)+'×',0,452,21,ink,'center');
  ctx.restore();
};
