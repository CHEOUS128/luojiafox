/* The input is the exact RMUF27V1 mesh used by the team's commander seat. */
(() => {
  'use strict';
  let scaleX=.28, scaleZ=16/60;
  const fieldX = x => (x - 50) * scaleX;
  const fieldZ = z => (z - 30) * scaleZ;
  const radians = Math.PI / 180;
  const gpuCanvas = document.createElement('canvas');
  const cache = new WeakMap();
  let gl, arena, activeLoad, bytes, generation = 0, errorText = '';

  const vertexShader = `#version 300 es
    layout(location=0) in vec3 pos;
    layout(location=1) in vec4 color;
    layout(location=2) in vec2 uv;
    uniform vec3 eye;
    uniform vec2 heading, tilt, lens;
    uniform float unitScale;
    out vec4 ink;
    out vec2 texCoord;
    out vec3 world;
    void main() {
      world=pos*unitScale;
      vec3 delta=world-eye;
      float forward=dot(delta.xz,heading);
      float right=dot(delta.xz,vec2(-heading.y,heading.x));
      const float nearZ=.035, farZ=50.0;
      float depth=forward*tilt.x+delta.y*tilt.y;
      float up=delta.y*tilt.x-forward*tilt.y;
      gl_Position=vec4(right*lens.x, up*lens.y,
        (farZ+nearZ)/(farZ-nearZ)*depth-2.0*farZ*nearZ/(farZ-nearZ),depth);
      ink=color;
      texCoord=uv;
    }`;
  const fragmentShader = `#version 300 es
    precision highp float;
    in vec4 ink;
    in vec2 texCoord;
    in vec3 world;
    uniform sampler2D atlas;
    uniform vec4 zones[8], zoneInks[8];
    uniform int zoneCount;
    uniform vec2 fieldScale;
    uniform bool terrainPass;
    uniform bool hallPass;
    out vec4 outputColor;
    void main() {
      vec3 rgb=ink.rgb;
      if(hallPass) rgb*=texture(atlas,texCoord).rgb;
      if(terrainPass && ink.a>.5) rgb*=texture(atlas,texCoord).rgb;
      if(terrainPass) {
        // Paint the gameplay circle on actual top-facing model geometry.
        vec2 field=world.xz/fieldScale+vec2(50.,30.);
        vec3 n=cross(dFdx(world),dFdy(world));
        float top=step(.55*length(n),abs(n.y));
        for(int i=0;i<8;i++) {
          if(i>=zoneCount)break;
          vec2 local=abs((field-zones[i].xy)/zones[i].zw);
          float r=zoneInks[i].a>.5 ? max(local.x,local.y) : length(local);
          float w=max(fwidth(r),.015);
          float ring=1.-smoothstep(.035,.035+w,abs(r-1.));
          float fill=1.-smoothstep(1.-w,1.+w,r);
          rgb=mix(rgb,zoneInks[i].rgb,top*(.16*fill+.72*ring));
        }
      }
      outputColor=vec4(rgb,1);
    }`;

  function makeShader(type, sourceCode) {
    const shader=gl.createShader(type);
    gl.shaderSource(shader,sourceCode);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader,gl.COMPILE_STATUS)) {
      const details=gl.getShaderInfoLog(shader);
      gl.deleteShader(shader);
      throw Error('显卡编译场馆画面失败。'+details);
    }
    return shader;
  }

  // Keep all source triangles. Cells reduce draw work without reducing detail.
  function spatialIndex(indices,packed,nv) {
    const nx=8,nz=5,bins=Array.from({length:nx*nz},()=>({
      count:0,offset:0,cursor:0,minX:Infinity,minY:Infinity,minZ:Infinity,maxX:-Infinity,maxY:-Infinity,maxZ:-Infinity
    }));
    const ids=new Uint8Array(indices.length/3);
    for (let i=0;i<indices.length;i+=3) {
      const a=indices[i]*8,b=indices[i+1]*8,c=indices[i+2]*8;
      if (Math.max(a,b,c)>=nv*8) throw Error('场馆有无效的顶点索引，请重新复制模型。');
      const ax=packed[a]/1024,bx=packed[b]/1024,cx=packed[c]/1024;
      const ay=packed[a+1]/1024,by=packed[b+1]/1024,cy=packed[c+1]/1024;
      const az=packed[a+2]/1024,bz=packed[b+2]/1024,cz=packed[c+2]/1024;
      const x=Math.max(0,Math.min(nx-1,Math.floor(((ax+bx+cx)/3/scaleX+50)/100*nx)));
      const z=Math.max(0,Math.min(nz-1,Math.floor(((az+bz+cz)/3/scaleZ+30)/60*nz)));
      const id=z*nx+x, bin=bins[id];
      ids[i/3]=id;
      bin.count+=3;
      bin.minX=Math.min(bin.minX,ax,bx,cx);bin.maxX=Math.max(bin.maxX,ax,bx,cx);
      bin.minY=Math.min(bin.minY,ay,by,cy);bin.maxY=Math.max(bin.maxY,ay,by,cy);
      bin.minZ=Math.min(bin.minZ,az,bz,cz);bin.maxZ=Math.max(bin.maxZ,az,bz,cz);
    }
    let start=0;
    for (const bin of bins) {
      bin.offset=bin.cursor=start;
      start+=bin.count;
      bin.x=(bin.minX+bin.maxX)/2;bin.y=(bin.minY+bin.maxY)/2;bin.z=(bin.minZ+bin.maxZ)/2;
      bin.radius=Math.hypot(bin.maxX-bin.minX,bin.maxY-bin.minY,bin.maxZ-bin.minZ)/2;
    }
    const sorted=new Uint32Array(indices.length);
    for (let i=0;i<indices.length;i+=3) {
      const b=bins[ids[i/3]];
      sorted[b.cursor++]=indices[i];
      sorted[b.cursor++]=indices[i+1];
      sorted[b.cursor++]=indices[i+2];
    }
    return {indices:sorted,bins:bins.filter(b=>b.count>0)};
  }

  function build(data) {
    if (data.byteLength<24 || new TextDecoder().decode(data.slice(0,8))!=='RMUF27V1')
      throw Error('场馆文件格式不对，请使用指挥席的 light.mesh。');
    const head=new DataView(data);
    const nv=head.getUint32(8,true), ni=head.getUint32(12,true);
    const tw=head.getUint32(16,true),th=head.getUint32(20,true);
    const indexOffset=24+nv*16, pixelOffset=indexOffset+ni*4;
    if (!nv || !ni || ni%3 || !tw || !th || pixelOffset+tw*th*4!==data.byteLength ||
        tw>gl.getParameter(gl.MAX_TEXTURE_SIZE) || th>gl.getParameter(gl.MAX_TEXTURE_SIZE))
      throw Error('场馆几何或贴图不完整，请重新复制场馆文件。');
    const tree=spatialIndex(new Uint32Array(data,indexOffset,ni),new Int16Array(data,24,nv*8),nv);
    const prog=gl.createProgram();
    const vs=makeShader(gl.VERTEX_SHADER,vertexShader),fs=makeShader(gl.FRAGMENT_SHADER,fragmentShader);
    gl.attachShader(prog,vs);gl.attachShader(prog,fs);gl.linkProgram(prog);
    gl.deleteShader(vs);gl.deleteShader(fs);
    if (!gl.getProgramParameter(prog,gl.LINK_STATUS)) throw Error('显卡无法打开场馆。'+gl.getProgramInfoLog(prog));
    gl.useProgram(prog);
    const uniforms={};
    for (const s of ['eye','heading','tilt','lens','unitScale','atlas','zoneCount','zones[0]','zoneInks[0]','fieldScale','terrainPass','hallPass']) uniforms[s]=gl.getUniformLocation(prog,s);

    const terrain=gl.createVertexArray();
    gl.bindVertexArray(terrain);
    gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER,new Uint8Array(data,24,nv*16),gl.STATIC_DRAW);
    gl.vertexAttribPointer(0,3,gl.SHORT,false,16,0);
    gl.vertexAttribPointer(1,4,gl.UNSIGNED_BYTE,true,16,8);
    gl.vertexAttribPointer(2,2,gl.HALF_FLOAT,false,16,12);
    for(const i of [0,1,2])gl.enableVertexAttribArray(i);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER,gl.createBuffer());
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER,tree.indices,gl.STATIC_DRAW);
    const tex=gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D,tex);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,tw,th,0,gl.RGBA,gl.UNSIGNED_BYTE,new Uint8Array(data,pixelOffset));
    gl.generateMipmap(gl.TEXTURE_2D);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);
    gl.uniform1i(uniforms.atlas,0);

    const props=gl.createVertexArray(),moving=gl.createBuffer();
    gl.bindVertexArray(props);gl.bindBuffer(gl.ARRAY_BUFFER,moving);
    gl.enableVertexAttribArray(0);gl.enableVertexAttribArray(1);
    gl.vertexAttribPointer(0,3,gl.FLOAT,false,24,0);
    gl.vertexAttribPointer(1,3,gl.FLOAT,false,24,12);
    gl.enable(gl.DEPTH_TEST);gl.depthFunc(gl.LEQUAL);gl.enable(gl.SCISSOR_TEST);
    gl.clearColor(.33,.40,.46,1);
    if(gl.getError()!==gl.NO_ERROR)throw Error('显卡未能完整加载场馆几何或贴图。');
    generation++;
    const hall=window.whugaHall.build(gl,50*scaleX,30*scaleZ);
    return {terrain, tex, hall, props, moving, uniforms, bins:tree.bins,
      info:{vertices:nv,triangles:ni/3,atlas:[tw,th]}};
  }

  function load(league=false) {
    if(activeLoad)return activeLoad;
    activeLoad=(async()=>{
      gl=gpuCanvas.getContext('webgl2',{alpha:false,antialias:true,depth:true,powerPreference:'high-performance'});
      if(!gl)throw Error('无法启动三维场馆。请在 Edge 或 Chrome 打开图形加速，然后重新打开游戏。');
      scaleX=league ? .126 : .28; scaleZ=(league ? 8.6 : 16)/60;
      const [response,catalog]=await Promise.all([fetch(league ? "/arena/league.mesh" : "/arena/light.mesh"),fetch("/bodies.json")]);
      if(!catalog.ok)throw Error("车辆模型读取失败，请重新打开房间。");
      setBodyCatalog(await catalog.json());
      if(!response.ok)throw Error('房主缺少本场赛事的三维模型，请按部署说明复制模型后重新建房。');
      bytes=await response.arrayBuffer();
      arena=build(bytes);
      return arena.info;
    })().catch(err=>{
      errorText=err.message||'三维场馆读取失败。';
      activeLoad=null;
      throw err;
    });
    return activeLoad;
  }
  gpuCanvas.addEventListener('webglcontextlost',e=>{
    e.preventDefault();arena=null;errorText='显卡连接中断，正在恢复场馆…';
  });
  gpuCanvas.addEventListener('webglcontextrestored',()=>{
    try{arena=build(bytes);errorText='';}
    catch(err){errorText=err.message;}
  });

  // Room collision and WebGL use one set of original miniature game pieces.
  let bodyCatalog;
  function setBodyCatalog(catalog) {
    for (const role of [1,3,4,7]) {
      const parts=catalog[role];
      if (!Array.isArray(parts) || parts.filter(part=>part.panel).length!==4)
        throw Error('车辆模型不完整，请重新进入房间。');
    }
    bodyCatalog=catalog;
  }

  const markSegments={
    a:[[-.31,.85],[.31,.85]],b:[[.42,.76],[.42,.14]],c:[[.42,-.13],[.42,-.76]],
    d:[[-.31,-.85],[.31,-.85]],g:[[-.31,0],[.31,0]],f:[[-.42,.76],[-.42,.14]]
  };
  const numbers={1:'bc',3:'abgcd',4:'fgbc',7:'abc'};
  function sceneryProps(state,slot) {
    const verts=[];
    function vertex(point,color,shade) {
      verts.push(point[0],point[1],point[2],color[0]*shade,color[1]*shade,color[2]*shade);
    }
    for(const player of state.players) {
      if(player.slot===slot || !player.online || player.hp===0 || player.respawn>0)continue;
      const sideColor=player.team ? [.20,.67,.99] : [.98,.32,.24];
      const lightColor=player.team ? [.43,.83,1] : [1,.47,.34];
      const paint={underbody:[.20,.24,.27],shell:[.62,.67,.68],tire:[.11,.13,.14],
        rim:[.56,.63,.65],hub:[.27,.32,.34],glass:[.14,.30,.35],vents:[.23,.26,.27],
        frame:[.16,.19,.22],accent:sideColor};
      const height=player.bodyHeight, cos=Math.cos(player.yaw), sin=Math.sin(player.yaw);
      const scale=player.bodyScale ?? 1;
      const cx=fieldX(player.x), cz=fieldZ(player.z);
      const world=([right,h,fwd]) => [cx+(fwd*cos-right*sin)*scale,player.y+h*height,cz+(fwd*sin+right*cos)*scale];
      for (const part of bodyCatalog[player.role]) {
        const pts=part.vertices.map(world);
        for(let i=0;i<part.faces.length;i++) {
          const face=part.faces[i],a=pts[face[0]],b=pts[face[1]],c=pts[face[2]];
          const ux=b[0]-a[0],uy=b[1]-a[1],uz=b[2]-a[2];
          const vx=c[0]-a[0],vy=c[1]-a[1],vz=c[2]-a[2];
          const nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
          const shade=.68+.32*Math.max(0,(-.34*nx+.83*ny+.44*nz)/Math.hypot(nx,ny,nz));
          const isPanel=part.panel && i===part.face;
          const flash=isPanel && player.flashPanel===part.panel;
          const ink=flash ? [1,.99,.81] : isPanel ? lightColor : paint[part.material];
          for(let j=1;j<face.length-1;j++) {
            vertex(a,ink,isPanel?1:shade);
            vertex(pts[face[j]],ink,isPanel?1:shade);
            vertex(pts[face[j+1]],ink,isPanel?1:shade);
          }
          if(!isPanel)continue;
          // Light bars and the painted number stay on the very same panel face.
          const xFace=part.panel==='left'||part.panel==='right';
          const normal=part.panel==='front'||part.panel==='right'?1:-1;
          const along=xFace?2:0, fixed=xFace?0:2, poly=face.map(n=>part.vertices[n]);
          const level=poly[0][fixed]+normal*.0009, span=k=>poly.map(v=>v[k]);
          const mid=(Math.max(...span(1))+Math.min(...span(1)))/2;
          const hw=(Math.max(...span(along))-Math.min(...span(along)))/2;
          const hh=(Math.max(...span(1))-Math.min(...span(1)))/2;
          const point=(u,v,layer)=> {
            const xyz=[0,mid+v*hh,0]; xyz[fixed]=level+layer*normal*.001; xyz[along]=(xFace?1:-1)*normal*u*hw;
            return world(xyz);
          };
          const quad=(u1,v1,u2,v2,color,layer=0)=> {
            const p=[point(u1,v1,layer),point(u2,v1,layer),point(u2,v2,layer),point(u1,v2,layer)];
            for(const n of [0,1,2,0,2,3])vertex(p[n],color,1);
          };
          quad(-.77,-.76,.77,.76,flash?[.89,.78,.54]:paint.frame);
          const numColor=flash?[.18,.17,.13]:[.96,.96,.89];
          if(player.role===1)quad(-.09,-.61,.09,.61,numColor,1);
          else for(const segment of numbers[player.role]) {
            const [[x1,y1],[x2,y2]]=markSegments[segment];
            quad(Math.min(x1,x2)*.63-.039,Math.min(y1,y2)*.71-.067,
              Math.max(x1,x2)*.63+.039,Math.max(y1,y2)*.71+.067,numColor,1);
          }
        }
      }
    }
    for(const impact of state.impacts || []) {
      const cx=fieldX(impact.x), cz=fieldZ(impact.z), y=impact.y;
      const r=impact.scored?.076:.046, ink=impact.scored?[1,.90,.54]:[.72,.81,.85];
      const pts=[[cx+r,y,cz],[cx,y,cz+r],[cx-r,y,cz],[cx,y,cz-r]];
      for(let i=0;i<4;i++)for(const tip of [-1,1]) {
        vertex([cx,y+tip*r,cz],ink,1);vertex(pts[i],ink,.9);vertex(pts[(i+1)%4],ink,.9);
      }
    }
    const tokenRadius=.085*(state.players[slot]?.bodyScale ?? 1);
    for(const b of state.balls){
      const x=fieldX(b.x),z=fieldZ(b.z), y=b.y, r=tokenRadius;
      const p=[[x+r,y,z],[x,y,z+r],[x-r,y,z],[x,y,z-r]];
      const color=b.team?[.25,.82,1]:[1,.35,.23];
      for(let i=0;i<4;i++){
        for(const v of [[x,y+r,z],p[i],p[(i+1)%4]])vertex(v,color,1);
        for(const v of [[x,y-r,z],p[(i+1)%4],p[i]])vertex(v,color,.74);
      }
    }
    return new Float32Array(verts);
  }

  function draw(canvas,s,slot,look,maxWidth,narrow=false,lookPitch) {
    const box=canvas.getBoundingClientRect();
    if(!box.width||!box.height)return;
    const w=Math.max(1,Math.min(maxWidth,Math.round(box.width*Math.min(devicePixelRatio,1.5))));
    const h=Math.max(1,Math.round(w*box.height/box.width));
    if(canvas.width!==w)canvas.width=w;
    if(canvas.height!==h)canvas.height=h;
    const ctx=canvas.getContext('2d',{alpha:false});
    if(!arena){
      ctx.fillStyle='#172127';ctx.fillRect(0,0,w,h);ctx.fillStyle='#eceded';
      ctx.textAlign='center';ctx.font='17px Microsoft YaHei, sans-serif';
      ctx.fillText(errorText||'正在加载三维场馆…',w/2,h/2);
      return;
    }
    const p=s.players.find(v=>v.slot===slot);
    if(!p || !p.online)return;
    // A centered control has the same five-degree downward bias as the venue replay.
    const pitch=(lookPitch ?? p.pitch ?? 0)-5*radians;
    const signature=[w,h,slot,look,pitch,narrow,generation,s.mode,s.center.x,s.center.y,s.center.z,s.center.r,...(s.zones || []).flatMap(z=>[z.owner,z.contested]),
      ...s.players.flatMap(v=>[v.slot,v.team,v.role,v.stance,v.x,v.y,v.z,v.yaw,v.eyeHeight,v.bodyHeight,v.bodyScale,v.online,v.respawn>0,v.hp===0,v.flashPanel]),
      ...(s.impacts||[]).flatMap(b=>[b.x,b.y,b.z,b.scored]), ...s.balls.flatMap(b=>[b.x,b.y,b.z,b.team])].join('/');
    if(cache.get(canvas)===signature)return;
    cache.set(canvas,signature);
    if(gpuCanvas.width<w)gpuCanvas.width=w;
    if(gpuCanvas.height<h)gpuCanvas.height=h;
    gl.viewport(0,0,w,h);gl.scissor(0,0,w,h);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
    const ux=fieldX(p.x),uz=fieldZ(p.z),cs=Math.cos(look),sn=Math.sin(look);
    const aspect=w/h,vertical=Math.tan((narrow?38:62)*radians/2);
    const u=arena.uniforms;
    const eyeHeight=p.eyeHeight ?? ((p.role ?? (s.mode==='coop' && p.slot===0 ? 1 : 3))===1 ? .64 : .56);
    const uy=p.y+eyeHeight,ct=Math.cos(pitch),st=Math.sin(pitch);
    gl.uniform3f(u.eye,ux,uy,uz);
    gl.uniform2f(u.heading,cs,sn);gl.uniform2f(u.tilt,ct,st);gl.uniform2f(u.lens,1/(vertical*aspect),1/vertical);
    const zones=s.zones && s.zones.length ? s.zones : [s.center];
    const footprints=[],inks=[];
    for(const zone of zones)for(const site of (zone.points || [zone])){
      footprints.push(site.x,site.z,zone.rx || zone.r,zone.rz || zone.r);
      const tint=zone.contested ? [1,.85,.4] : zone.owner===0 ? [.86,.18,.16] : zone.owner===1 ? [.12,.56,.84] : [.99,.70,.22];
      inks.push(...tint,zone.shape==='rect'?1:0);
    }
    gl.uniform2f(u.fieldScale,scaleX,scaleZ);
    gl.uniform1i(u.zoneCount,footprints.length/4);
    gl.uniform4fv(u['zones[0]'],footprints);gl.uniform4fv(u['zoneInks[0]'],inks);
    gl.uniform1f(u.unitScale,1);gl.uniform1i(u.terrainPass,0);gl.uniform1i(u.hallPass,1);
    gl.bindVertexArray(arena.hall.vao);gl.bindTexture(gl.TEXTURE_2D,arena.hall.texture);
    gl.drawArrays(gl.TRIANGLES,0,arena.hall.count);
    gl.uniform1i(u.hallPass,0);gl.bindTexture(gl.TEXTURE_2D,arena.tex);
    gl.uniform1f(u.unitScale,1/1024);gl.uniform1i(u.terrainPass,1);
    gl.bindVertexArray(arena.terrain);
    // Test complete 3D bounding spheres in the same pitched basis as the shader.
    const slope=vertical*aspect, margin=Math.hypot(1,slope), topMargin=Math.hypot(1,vertical);
    for(const b of arena.bins){
      const dx=b.x-ux,dy=b.y-uy,dz=b.z-uz;
      const forward=dx*cs+dz*sn,side=dz*cs-dx*sn;
      const depth=forward*ct+dy*st,up=dy*ct-forward*st;
      if(depth+b.radius<.034 || Math.abs(side)-slope*depth>b.radius*margin+.001 ||
         Math.abs(up)-vertical*depth>b.radius*topMargin+.001)continue;
      gl.drawElements(gl.TRIANGLES,b.count,gl.UNSIGNED_INT,b.offset*4);
    }
    const props=sceneryProps(s,slot);
    if(props.length){
      gl.bindVertexArray(arena.props);gl.bindBuffer(gl.ARRAY_BUFFER,arena.moving);
      gl.bufferData(gl.ARRAY_BUFFER,props,gl.DYNAMIC_DRAW);
      gl.uniform1f(u.unitScale,1);gl.uniform1i(u.terrainPass,0);
      gl.drawArrays(gl.TRIANGLES,0,props.length/6);
    }
    ctx.drawImage(gpuCanvas,0,gpuCanvas.height-h,w,h,0,0,w,h);
  }
  window.whugaArena={load,draw,get info(){return arena && arena.info;}};
})();
