// Static scenery for the browser game. Positions are outside the playable CAD.
window.whugaHall = (() => {
  'use strict';
  const white=[1,1,1], steel=[.27,.32,.35], dark=[.13,.18,.21], rail=[.48,.53,.54];
  const lamp=[.73,.77,.73], amber=[.65,.46,.31];
  const atlasSize=1024;

  // Padded tiles keep lettering, chairs and walls crisp under mipmapping.
  const tiles={
    plain:[8,8,16,16], wall:[40,8,480,176], seats:[536,8,480,176],
    long:[8,204,1008,196], end:[8,418,1008,196], roof:[8,640,480,170],
    front:[512,640,504,170]
  };
  function makeAtlas(league) {
    const canvas=document.createElement('canvas');
    canvas.width=canvas.height=atlasSize;
    const g=canvas.getContext('2d');
    function tile(name,paint) {
      const [x,y,w,h]=tiles[name];g.save();g.beginPath();g.rect(x,y,w,h);g.clip();g.translate(x,y);paint(w,h);g.restore();
    }
    function rect(x,y,w,h,color) { g.fillStyle=color;g.fillRect(x,y,w,h); }
    function grad(w,h,top,bottom) {
      const gradient=g.createLinearGradient(0,0,0,h);gradient.addColorStop(0,top);gradient.addColorStop(1,bottom);
      rect(0,0,w,h,gradient);
    }
    function label(words,x,y,font,color) { g.fillStyle=color;g.font=font;g.fillText(words,x,y); }
    tile('plain',(w,h)=>rect(0,0,w,h,'white'));
    tile('wall',(w,h)=>{
      grad(w,h,'#68787e','#3e4c54');
      for(let x=0;x<w;x+=24){rect(x,0,3,h,'#425158');rect(x+3,0,2,h,'#718088');}
      rect(0,h*.72,w,3,'#35444d');rect(0,h*.72+3,w,2,'#708086');
    });
    tile('roof',(w,h)=>{
      grad(w,h,'#424f57','#59676e');
      for(let x=0;x<w;x+=24){rect(x,0,3,h,'#35434b');rect(x+3,0,2,h,'#707c80');}
      rect(0,1,w,5,'#34444d');rect(0,h-8,w,3,'#69777b');
    });
    tile('seats',(w,h)=>{
      grad(w,h,'#202b32','#344148');
      for(let i=0;i<6;i++){
        const x=8+i*80;
        g.fillStyle=i===1||i===4?'#465c69':'#405460';
        g.beginPath();g.moveTo(x+9,26);g.quadraticCurveTo(x+35,13,x+61,26);
        g.lineTo(x+56,101);g.quadraticCurveTo(x+35,113,x+13,101);g.closePath();g.fill();
        rect(x+13,30,43,4,'#657782');rect(x+15,110,39,6,'#829099');rect(x+10,119,50,12,'#3b4e59');
        rect(x+16,132,4,22,'#262f34');rect(x+52,132,4,22,'#262f34');
      }
      rect(0,h-12,w,5,'#718086');
    });
    tile('front',(w,h)=>{
      grad(w,h,'#39494e','#202d35');
      for(let x=-70;x<w;x+=39){g.strokeStyle='#405058';g.lineWidth=2;g.beginPath();g.moveTo(x,164);g.lineTo(x+64,6);g.stroke();}
      rect(0,5,w,6,'#b58a65');rect(0,h-11,w,3,'#617076');
      label('LUOJIAFOX',25,101,'600 49px Arial, sans-serif','#b9c3bf');
    });
    function sign(name,headline,small){
      tile(name,(w,h)=>{
        grad(w,h,'#273a43','#192b34');
        for(let x=420;x<w+140;x+=38){g.strokeStyle='#304852';g.lineWidth=3;g.beginPath();g.moveTo(x-90,h);g.lineTo(x+40,0);g.stroke();}
        rect(0,0,w,6,'#bc9069');rect(0,h-7,w,4,'#4d666c');
        const poly=document.querySelector('#fox-mark polygon');
        if(poly){g.save();g.translate(35,49);g.scale(.59,.59);g.beginPath();const points=poly.getAttribute('points').trim().split(/\s+/);points.forEach((pair,i)=>{const [x,y]=pair.split(',').map(Number);if(i)g.lineTo(x,y);else g.moveTo(x,y);});g.closePath();g.fillStyle='#dbad7c';g.fill();g.restore();}
        rect(190,47,2,106,'#536971');
        label(headline,225,103,'600 61px "Microsoft YaHei", Arial, sans-serif','#d1d9d5');
        label(small,228,150,'500 23px Arial, sans-serif','#a5b4b3');
      });
    }
    sign('long','珞珈狐  /  LUOJIAFOX','WUHAN UNIVERSITY     /     ROBOTICS');
    sign('end',league?'高校联盟赛':'超级对抗赛','2027     /     WHUGAMASTER');
    return canvas;
  }

  function build(gl,halfX,halfZ) {
    const vertices=[], X=halfX+6.2, Z=halfZ+6.4, H=halfX<10?7.6:9.4;
    const atlas=makeAtlas(halfX<10);
    function quad(a,b,c,d,color=white,texture='plain'){
      const [x,y,w,h]=tiles[texture];
      const l=(x+1.5)/atlasSize,r=(x+w-1.5)/atlasSize,t=(y+1.5)/atlasSize,bt=(y+h-1.5)/atlasSize;
      for(const [point,u,v] of [[a,l,bt],[b,r,bt],[c,r,t],[a,l,bt],[c,r,t],[d,l,t]])
        vertices.push(...point,...color,1,u,v);
    }
    function beam(a,b,r,color){
      const d=b.map((v,i)=>v-a[i]), len=Math.hypot(...d), dir=d.map(v=>v/len);
      const width=Math.hypot(dir[0],dir[2]);
      const side=width<.001?[r,0,0]:[dir[2]*r/width,0,-dir[0]*r/width];
      const up=[dir[1]*side[2]-dir[2]*side[1],dir[2]*side[0]-dir[0]*side[2],dir[0]*side[1]-dir[1]*side[0]];
      const corners=p=>[[1,1],[-1,1],[-1,-1],[1,-1]].map(([s,t])=>p.map((v,i)=>v+s*side[i]+t*up[i]));
      const A=corners(a),B=corners(b);
      for(let i=0;i<4;i++)quad(A[i],B[i],B[(i+1)%4],A[(i+1)%4],color.map(v=>v*(i%2?.86:1)));
      quad(...A,color);quad(...B,color);
    }
    quad([-X,-.57,-Z],[X,-.57,-Z],[X,-.57,Z],[-X,-.57,Z],[.32,.35,.35]);
    for(let face=0;face<4;face++){
      const end=face%2===1, side=face<2?-1:1;
      const span=end?Z:X, edge=end?X:Z, touch=end?halfX:halfZ;
      // Local horizontal axis points right when viewed from the field.
      const P=(u,y,v)=>end?[side*v,y,side*u]:[-side*u,y,side*v];
      const wall=(u0,u1,y0,y1,dist,mat,col=white)=>quad(P(u0,y0,dist),P(u1,y0,dist),P(u1,y1,dist),P(u0,y1,dist),col,mat);
      const railLine=(a,b,y,v,r,ink)=>beam(P(a,y,v),P(b,y,v),r,ink);
      const bays=end?6:8;
      for(let i=0;i<bays;i++){
        const u0=-span+2*span*i/bays, u1=-span+2*span*(i+1)/bays;
        wall(u0,u1,-.57,H,edge,'wall');
        if(!i||i%2===0)beam(P(u0,-.4,edge-.12),P(u0,H-.12,edge-.12),.095,steel);
        // One clerestory strip per bay, broken up by the columns.
        wall(u0+.12,u1-.12,H-1.35,H-.73,edge-.04,'plain',[.54,.65,.66]);
        railLine(u0,u1,H-1.40,edge-.12,.043,dark);
      }
      const inside=Math.min(span-1,end?halfZ+.55:halfX+1);
      const blocks=end?3:5, size=2*inside/blocks;
      for(let i=0;i<blocks;i++){
        const a=-inside+i*size+.30,b=a+size-.57;
        for(let row=0;row<4;row++){
          const dist=touch+1.75+row*.65, bottom=.31+row*.40;
          const repeats=Math.max(1,Math.round((b-a)/2.15));
          for(let n=0;n<repeats;n++)wall(a+(b-a)*n/repeats,a+(b-a)*(n+1)/repeats,bottom,bottom+.50,dist,'seats',[.83,.85,.86]);
          quad(P(a,bottom,dist-.22),P(b,bottom,dist-.22),P(b,bottom,dist+.5),P(a,bottom,dist+.5),[.31,.37,.40]);
        }
        wall(a,b,-.34,.5,touch+1.15,'front');
        railLine(a,b,.72,touch+1.23,.022,rail);
        for(const u of [a,b])beam(P(u,.5,touch+1.23),P(u,.72,touch+1.23),.017,steel);
      }
      // An illuminated fabric panel above the stands, never in the playing field.
      const sw=Math.min(8.3,span*.63);
      wall(-sw,sw,2.38,2.38+sw*.385,edge-.32,end?'end':'long',[.88,.90,.91]);
      railLine(-sw,sw,2.37,edge-.36,.065,dark);
      railLine(-sw,sw,2.38+sw*.385,edge-.36,.041,amber);
    }
    const bays=halfX<10?6:8;
    for(let n=0;n<=bays;n++){
      const x=-X+n*2*X/bays;
      if(n<bays)quad([x,H,-Z],[x+2*X/bays,H,-Z],[x+2*X/bays,H,Z],[x,H,Z],white,'roof');
      beam([x,H-.17,-Z],[x,H-.17,Z],.073,steel);
      beam([x,H-.79,-Z],[x,H-.79,Z],.059,steel);
      for(let j=0;j<12;j++){
        const z=-Z+j*2*Z/12, z1=-Z+(j+1)*2*Z/12;
        beam([x,H-(j%2?.79:.17),z],[x,H-(j%2?.17:.79),z1],.027,rail);
      }
      if(n>0 && n<bays)for(const side of [-1,1]){
        const z=side*Z*.60;
        beam([x-.52,H-.86,z],[x+.52,H-.86,z],.093,dark);
        quad([x-.50,H-.958,z-.076],[x+.50,H-.958,z-.076],[x+.50,H-.958,z+.076],[x-.50,H-.958,z+.076],lamp);
      }
    }
    for(const side of [-1,1])beam([-X,H-.17,side*Z*.48],[X,H-.17,side*Z*.48],.067,steel);
    const vao=gl.createVertexArray();gl.bindVertexArray(vao);
    const buffer=gl.createBuffer();gl.bindBuffer(gl.ARRAY_BUFFER,buffer);
    gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(vertices),gl.STATIC_DRAW);
    for(const [index,count,offset] of [[0,3,0],[1,4,12],[2,2,28]]){
      gl.enableVertexAttribArray(index);gl.vertexAttribPointer(index,count,gl.FLOAT,false,36,offset);
    }
    const texture=gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D,texture);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,atlas);
    gl.generateMipmap(gl.TEXTURE_2D);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);
    return {vao,texture,count:vertices.length/9};
  }
  return {build};
})();
