/* The input is the exact RMUF27V1 mesh used by the team's commander seat. */
(() => {
  'use strict';
  let scaleX=.28, scaleZ=16/60;
  const fieldX = x => (x - 50) * scaleX;
  const fieldZ = z => (z - 30) * scaleZ;
  const radians = Math.PI / 180;
  const gpuCanvas = document.createElement('canvas');
  const cache = new WeakMap();
  let gl, arena, activeLoad, bytes, generation = 0, errorText = '', buildingCatalog = null;
  const buildingPickIds=new Map(),buildingPickSurfaces=new Map();

  const vertexShader = `#version 300 es
    layout(location=0) in vec3 pos;
    layout(location=1) in vec4 color;
    layout(location=2) in vec2 uv;
    layout(location=3) in vec4 wheel;
    layout(location=4) in vec2 surface;
    layout(location=5) in vec4 rigidMount;
    uniform bool vehiclePass;
    uniform bool buildingPass;
    uniform mat4 buildingTransform;
    uniform vec3 carOrigin;
    uniform vec4 carShape, rollCos, rollSin;
    out vec2 material;
    uniform vec3 eye;
    uniform vec2 heading, tilt, lens;
    uniform float unitScale;
    out vec4 ink;
    out vec2 texCoord;
    out vec3 world;
    void main() {
      world=pos*unitScale;
      material=surface;
      if(buildingPass)world=(buildingTransform*vec4(pos,1.)).xyz;
      if(vehiclePass) {
        vec3 v=pos;
        if(wheel.x>=0.) {
          int i=int(wheel.x);
          vec2 offset=(v.yz-wheel.yz)*vec2(wheel.w,1.);
          v.yz=wheel.yz+vec2(rollCos[i]*offset.x-rollSin[i]*offset.y,
                                rollSin[i]*offset.x+rollCos[i]*offset.y)/vec2(wheel.w,1.);
        }
        float y=v.y*carShape.w;
        if(rigidMount.z>0.) {
          float reference=rigidMount.z*carShape.z;
          float center=max(rigidMount.x*carShape.w,rigidMount.y*reference+rigidMount.w*carShape.z);
          y=center+(v.y-rigidMount.x)*reference;
        }
        world=carOrigin+vec3((v.z*carShape.x-v.x*carShape.y)*carShape.z,y,
                              (v.z*carShape.y+v.x*carShape.x)*carShape.z);
      }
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
    uniform sampler2D cupPads;
    uniform bool useCupPads;
    uniform bool vehiclePass;
    uniform bool buildingPass;
    uniform vec3 buildingTeamColor;
    uniform float buildingSignalActive;
    uniform vec3 eye;
    uniform float flashing;
    in vec2 material;
    uniform int shadowCount;
    uniform vec4 shadows[8];
    uniform vec4 shadowShape[8];
    uniform vec4 zones[8], zoneInks[8];
    uniform float zoneSurface[8];
    uniform int zoneCount;
    uniform vec2 fieldScale;
    uniform bool terrainPass;
    uniform bool hallPass;
    out vec4 outputColor;
    void main() {
      vec3 rgb=ink.rgb;
      if(buildingPass){
        vec3 n=normalize(cross(dFdx(world),dFdy(world)));
        if(material.y>.5)rgb=buildingTeamColor;
        if(buildingSignalActive<.5&&(material.y>.5||(ink.g>.7&&ink.r<.2&&ink.b<.2)))rgb=vec3(.035,.045,.05);
        rgb*=.72+.28*abs(dot(n,normalize(vec3(-.34,.83,.44))));
        if(ink.a>.5)rgb*=texture(atlas,texCoord).rgb;
      }
      if(vehiclePass) {
        vec3 n=normalize(cross(dFdx(world),dFdy(world)));
        vec3 sun=vec3(-.34,.83,.44);
        float diffuse=.70+.30*max(dot(n,sun),0.);
        float glint=pow(max(dot(n,normalize(normalize(eye-world)+sun)),0.),18.);
        rgb=ink.rgb*diffuse+material.x*glint;
        if(material.y>0.) rgb=material.y==flashing ? vec3(1.,.95,.76):ink.rgb;
      }
      if(hallPass) rgb*=texture(atlas,texCoord).rgb;
      if(terrainPass && ink.a>.5) rgb*=texture(atlas,texCoord).rgb;
      if(terrainPass) {
        // Paint the gameplay circle on actual top-facing model geometry.
        vec2 field=world.xz/fieldScale+vec2(50.,30.);
        vec3 n=cross(dFdx(world),dFdy(world));
        float top=step(.55*length(n),abs(n.y));
        if(useCupPads){
          vec3 pad=texture(cupPads,field/vec2(100.,60.)).rgb;
          int id=int(round(pad.r*255.))-1;
          if(pad.b>.99 && id>=0 && id<zoneCount)rgb=mix(rgb,zoneInks[id].rgb,top*(.20+.54*pad.g));
        }else for(int i=0;i<8;i++) {
          if(i>=zoneCount)break;
          // A highland pad sits on the upper floor. Leave the tunnel floor unpainted.
          if(zoneInks[i].a>.5 && abs(world.y-zoneSurface[i])>.02) continue;
          vec2 local=abs((field-zones[i].xy)/zones[i].zw);
          float r=zoneInks[i].a>.5 ? max(local.x,local.y) : length(local);
          float w=max(fwidth(r),.015);
          float ring=1.-smoothstep(.035,.035+w,abs(r-1.));
          float fill=1.-smoothstep(1.-w,1.+w,r);
          rgb=mix(rgb,zoneInks[i].rgb,top*(.16*fill+.72*ring));
        }
        float contact=0.;
        for(int i=0;i<8;i++) {
          if(i>=shadowCount)break;
          vec2 d=world.xz-shadows[i].xy;
          if(abs(d.x)>.7 || abs(d.y)>.7 || abs(world.y-shadows[i].z)>.16)continue;
          vec4 shape=shadowShape[i];
          vec2 local=vec2(dot(d,shape.xy),dot(d,vec2(-shape.y,shape.x)))*shape.zw;
          float radius2=dot(local,local);
          // Restrict shading to the supporting surface, including slopes, not bridges above it.
          float heightMask=1.-smoothstep(.06,.16,abs(world.y-shadows[i].z));
          contact=max(contact,(1.-smoothstep(.09,1.,radius2))*heightMask*shadows[i].w);
        }
        rgb*=1.-top*contact;
      }
      outputColor=vec4(rgb,1);
    }`;

  // Game-object picking uses exact panel IDs from our own miniature models.
  // Terrain, player shells and friendly pieces still write depth and occlude panels.
  const panelFragment = `#version 300 es
    precision highp float;
    uniform bool vehiclePass;
    uniform bool buildingPass;
    uniform bool buildingObserve;
    uniform float seatBase;
    uniform vec3 eye;
    in vec2 material;
    in vec3 world;
    out vec4 outputColor;
    void main() {
      float panel=abs(material.y);
      float id=vehiclePass && seatBase>=0. && panel>0. ? seatBase+panel : 0.;
      if(buildingPass)id=buildingObserve?material.x:0.;
      float distanceCode=round(min(length(world-eye)*512.,65535.));
      outputColor=vec4(id,floor(distanceCode/256.),mod(distanceCode,256.),255.)/255.;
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
    const dense=indices.length>100000, nx=dense?16:8, nz=dense?10:5, bins=Array.from({length:nx*nz},()=>({
      count:0,offset:0,cursor:0,minX:Infinity,minY:Infinity,minZ:Infinity,maxX:-Infinity,maxY:-Infinity,maxZ:-Infinity
    }));
    const ids=new Uint16Array(indices.length/3);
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
      bin.ex=(bin.maxX-bin.minX)/2; bin.ey=(bin.maxY-bin.minY)/2; bin.ez=(bin.maxZ-bin.minZ)/2;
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
    const {prog,uniforms}=program(fragmentShader);
    gl.useProgram(prog);
    function program(fragment) {
    const prog=gl.createProgram();
    const vs=makeShader(gl.VERTEX_SHADER,vertexShader),fs=makeShader(gl.FRAGMENT_SHADER,fragment);
    gl.attachShader(prog,vs);gl.attachShader(prog,fs);gl.linkProgram(prog);
    gl.deleteShader(vs);gl.deleteShader(fs);
    if (!gl.getProgramParameter(prog,gl.LINK_STATUS)) throw Error('显卡无法打开场馆。'+gl.getProgramInfoLog(prog));
    const uniforms={};
    for (const s of ['eye','heading','tilt','lens','unitScale','atlas','zoneCount','zones[0]','zoneInks[0]','zoneSurface[0]','fieldScale','terrainPass','hallPass','vehiclePass','carOrigin','carShape','rollCos','rollSin','flashing','shadowCount','shadows[0]','shadowShape[0]','seatBase','buildingPass','buildingTransform','buildingObserve','buildingTeamColor','buildingSignalActive']) uniforms[s]=gl.getUniformLocation(prog,s);
    uniforms.cupPads=gl.getUniformLocation(prog,'cupPads');
    uniforms.useCupPads=gl.getUniformLocation(prog,'useCupPads');
    return {prog,uniforms};
    }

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
    const cupTexture=gl.createTexture();
    gl.activeTexture(gl.TEXTURE1);gl.bindTexture(gl.TEXTURE_2D,cupTexture);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,1,1,0,gl.RGBA,gl.UNSIGNED_BYTE,new Uint8Array(4));
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);
    gl.uniform1i(uniforms.cupPads,1);gl.activeTexture(gl.TEXTURE0);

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
    return {terrain, tex, hall, props, moving, prog, uniforms, cupTexture, makePicker:()=>program(panelFragment), models:new Map(), buildingModels:new Map(), bins:tree.bins,
      info:{vertices:nv,triangles:ni/3,atlas:[tw,th]}};
  }

  function load(league=false,meshUrl) {
    if(activeLoad)return activeLoad;
    activeLoad=(async()=>{
      gl=gpuCanvas.getContext('webgl2',{alpha:false,antialias:true,depth:true,powerPreference:'high-performance'});
      if(!gl)throw Error('无法启动三维场馆。请在 Edge 或 Chrome 打开图形加速，然后重新打开游戏。');
      scaleX=league ? .126 : .28; scaleZ=(league ? 8.6 : 16)/60;
      const [response,catalog,buildings]=await Promise.all([fetch(meshUrl || (league ? "/arena/league.mesh" : "/arena/light.mesh")),fetch("/bodies.json"),league?Promise.resolve(null):fetch('/building-assets.json')]);
      if(!catalog.ok)throw Error("车辆模型读取失败，请重新打开房间。");
      setBodyCatalog(await catalog.json());
      if(buildings?.ok)setBuildingCatalog(await buildings.json());else setBuildingCatalog(null);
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
  function setBuildingCatalog(value){
    buildingCatalog=value;buildingPickIds.clear();buildingPickSurfaces.clear();
    if(value===null)return;
    if(value.schema!=='whuga-building-assets-v1'||!Array.isArray(value.buildings))throw Error('建筑模型格式不符，请重新打开房间。');
    let next=64;
    for(const b of value.buildings){
      if(!Array.isArray(b.parts)||!Array.isArray(b.surfaces))throw Error('建筑部件不完整。');
      for(const surface of b.surfaces)if(surface.kind==='armorSide'||surface.kind==='armorTop'){
        const key=b.id+'/'+surface.id;buildingPickIds.set(key,next);buildingPickSurfaces.set(next,{building:b,surface});next++;
      }
    }
    if(next>255)throw Error('建筑可见面编号超出图像缓冲范围。');
  }
  function renderCoefficient(state,slot){
    const p=state.players?.find(v=>v.slot===slot),item=state.logistics?.find(v=>v.team===p?.team),value=item?.coefficient;
    return typeof value==='number'&&Number.isFinite(value)?Math.max(0,Math.min(1,value)):1;
  }
  function rasterSize(canvas,state,slot,maxWidth){
    const box=canvas.getBoundingClientRect(),coefficient=renderCoefficient(state,slot);
    const outputWidth=Math.max(1,Math.min(maxWidth,Math.round(box.width*Math.min(devicePixelRatio,1.5)))),outputHeight=Math.max(1,Math.round(outputWidth*box.height/box.width));
    // Preserve the original raster calculation exactly at lambda=1.
    return {outputWidth,outputHeight,coefficient,width:coefficient===1?outputWidth:Math.max(1,Math.round(outputWidth*coefficient)),height:coefficient===1?outputHeight:Math.max(1,Math.round(outputHeight*coefficient))};
  }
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
  const panelIds={front:1,back:2,left:3,right:4};
  const paints={underbody:[.22,.25,.27],shell:[.64,.68,.68],tire:[.095,.108,.12],
    rim:[.65,.69,.70],hub:[.31,.35,.37],glass:[.13,.29,.34],vents:[.19,.23,.24],frame:[.18,.21,.23]};
  const gloss={rim:.18,hub:.13,glass:.19,shell:.043,underbody:.023,tire:.006};
  // Build once in vehicle coordinates. Each camera reuses these buffers. Chassis
  // motion and wheel rotation are model transforms executed by the GPU.
  function vehicleModel(role,team) {
    const key=role+'-'+team;
    if(arena.models.has(key))return arena.models.get(key);
    const verts=[], light=team?[.40,.78,.98]:[.99,.41,.31], accent=team?[.16,.53,.77]:[.76,.26,.19];
    for(const part of bodyCatalog[role]) {
      const pv=part.vertices, center=[0,0,0];
      for(const v of pv)for(let i=0;i<3;i++)center[i]+=v[i]/pv.length;
      const wheelPart=['rim','hub','tire'].includes(part.material) && center[1]<.35;
      const rollIndex=(center[0]>0?2:0)+(center[2]>0?1:0);
      const span=(i)=>Math.max(...pv.map(v=>v[i]))-Math.min(...pv.map(v=>v[i]));
      const ratio=wheelPart?span(2)/span(1):1;
      const wheel=[wheelPart?rollIndex:-1,center[1],center[2],ratio];
      const mount=[part.rigidMountY||0,part.rigidHalfHeight||0,part.rigidReferenceHeight||0,part.rigidGroundClearance||0];
      function vertex(pos,col,panel=0) {verts.push(...pos,...col,...wheel,gloss[part.material]||0,panel,...mount);}
      for(let i=0;i<part.faces.length;i++) {
        const face=part.faces[i],lit=part.panel && part.face===i;
        const ink=lit?light:part.material==='accent'?accent:paints[part.material];
        const panel=lit?panelIds[part.panel]:0;
        for(let j=1;j<face.length-1;j++)for(const n of [face[0],face[j],face[j+1]])vertex(pv[n],ink,panel);
        if(!lit)continue;
        const xFace=part.panel==='left'||part.panel==='right';
        const normal=part.panel==='front'||part.panel==='right'?1:-1;
        const along=xFace?2:0, fixed=xFace?0:2, poly=face.map(n=>pv[n]);
        const level=poly[0][fixed]+normal*.0009, values=k=>poly.map(v=>v[k]);
        const mid=(Math.max(...values(1))+Math.min(...values(1)))/2;
        const hw=(Math.max(...values(along))-Math.min(...values(along)))/2;
        const hh=(Math.max(...values(1))-Math.min(...values(1)))/2;
        const quad=(u1,v1,u2,v2,color,layer=0)=>{
          const corners=[[u1,v1],[u2,v1],[u2,v2],[u1,v2]].map(([u,v])=>{
            const point=[0,mid+v*hh,0]; point[fixed]=level+layer*normal*.001; point[along]=(xFace?1:-1)*normal*u*hw;return point;
          });
          for(const n of [0,1,2,0,2,3])vertex(corners[n],color,-panel);
        };
        quad(-.77,-.76,.77,.76,paints.frame);
        const numeral=[.95,.95,.89];
        if(role===1)quad(-.09,-.61,.09,.61,numeral,1);
        else for(const seg of numbers[role]){
          const [[x1,y1],[x2,y2]]=markSegments[seg];
          quad(Math.min(x1,x2)*.63-.039,Math.min(y1,y2)*.71-.067,Math.max(x1,x2)*.63+.039,Math.max(y1,y2)*.71+.067,numeral,1);
        }
      }
      // A single inset witness mark makes a slowly turning silver wheel legible.
      if(part.material==='rim' && wheelPart) {
        const x=center[0]+Math.sign(center[0])*(span(0)/2+.0007), h=span(1)/2, f=span(2)/2;
        for(const [dy,dz] of [[.35,-.13],[.86,-.09],[.86,.09],[.35,-.13],[.86,.09],[.35,.13]])
          vertex([x,center[1]+dy*h,center[2]+dz*f],[.20,.24,.25]);
      }
    }
    const vao=gl.createVertexArray();gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer());gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(verts),gl.STATIC_DRAW);
    for(const [idx,n,off] of [[0,3,0],[1,3,12],[3,4,24],[4,2,40],[5,4,48]]) {
      gl.enableVertexAttribArray(idx);gl.vertexAttribPointer(idx,n,gl.FLOAT,false,64,off);
    }
    const model={vao,count:verts.length/16};arena.models.set(key,model);return model;
  }
  // The static mask stores the official-shaped game pad and its edge. Ownership
  // changes just update the existing tint uniforms. An empty base centre stays clear.
  function prepareCupPads(zones) {
    if(arena.cupPadsReady)return;
    const map=document.createElement('canvas');map.width=1024;map.height=600;
    const g=map.getContext('2d',{alpha:false});
    let id=0;
    for(const zone of zones)for(const site of zone.points){
      id++;g.beginPath();
      for(const ring of [site.outline,site.hole||[]]){
        ring.forEach((p,i)=>g[i?'lineTo':'moveTo'](p.x*map.width/100,p.z*map.height/60));
        if(ring.length)g.closePath();
      }
      g.fillStyle='rgb('+id+',0,255)';g.fill('evenodd');
      g.save();g.clip('evenodd');g.lineWidth=4;g.strokeStyle='rgb('+id+',255,255)';g.stroke();g.restore();
    }
    gl.activeTexture(gl.TEXTURE1);
    gl.bindTexture(gl.TEXTURE_2D,arena.cupTexture);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,map);
    gl.activeTexture(gl.TEXTURE0);arena.cupPadsReady=true;
  }
  function buildingModel(building,part){
    const key=building.id+'/'+part.id;if(arena.buildingModels.has(key))return arena.buildingModels.get(key);
    const faceIds=new Map();for(const s of building.surfaces){const id=buildingPickIds.get(building.id+'/'+s.id)||0;if(s.partId===part.id&&id)for(const f of s.faceIndices)faceIds.set(f,id);}
    const verts=[],indices=[],map=new Map(),lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
    for(let f=0;f<part.faces.length;f++)for(const original of part.faces[f]){
      const panel=faceIds.get(f)||0,k=original+'/'+panel;let index=map.get(k);
      if(index===undefined){index=verts.length/11;map.set(k,index);const p=part.vertices[original],color=part.colors[original],uv=part.uv[original],tint=buildingCatalog.materials[part.faceMaterials[f]]?.tint?1:0;
        verts.push(...p,...color.map(c=>c/255),...uv,panel,tint);for(let i=0;i<3;i++){lo[i]=Math.min(lo[i],p[i]);hi[i]=Math.max(hi[i],p[i]);}}
      indices.push(index);
    }
    const vao=gl.createVertexArray();gl.bindVertexArray(vao);gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer());gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(verts),gl.STATIC_DRAW);
    for(const [id,count,offset]of [[0,3,0],[1,4,12],[2,2,28],[4,2,36]]){gl.enableVertexAttribArray(id);gl.vertexAttribPointer(id,count,gl.FLOAT,false,44,offset);}
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER,gl.createBuffer());gl.bufferData(gl.ELEMENT_ARRAY_BUFFER,new Uint32Array(indices),gl.STATIC_DRAW);
    const model={vao,count:indices.length,lo,hi};arena.buildingModels.set(key,model);return model;
  }
  function transformBuildingPoint(m,p){return [0,1,2].map(i=>m[i]*p[0]+m[i+4]*p[1]+m[i+8]*p[2]+m[i+12]);}
  function transformBuildingNormal(m,p){const out=[0,1,2].map(i=>m[i]*p[0]+m[i+4]*p[1]+m[i+8]*p[2]),n=Math.hypot(...out);return out.map(x=>x/n);}
  function renderBuildingParts(state,u,observe,eye,look,pitch,vertical,aspect){
    if(!buildingCatalog)return 0;let count=0;
    gl.uniform1i(u.buildingPass,1);gl.uniform1i(u.buildingObserve,observe?1:0);gl.uniform1i(u.vehiclePass,0);gl.uniform1i(u.terrainPass,0);gl.uniform1i(u.hallPass,0);
    const cs=Math.cos(look),sn=Math.sin(look),ct=Math.cos(pitch),st=Math.sin(pitch);
    for(const b of state.structures||[]){const source=buildingCatalog.buildings.find(v=>v.id===b.id);if(!source)continue;
      gl.uniform3fv(u.buildingTeamColor,b.team===0?[1,.08,.05]:[.05,.42,1]);
      gl.uniform1f(u.buildingSignalActive,b.alive===false?0:1);
      for(const live of b.parts||[]){if(live.visible===false)continue;const part=source.parts.find(p=>p.id===live.id);if(!part||!Array.isArray(live.matrix)||live.matrix.length!==16)continue;
        const model=buildingModel(source,part),clip=[];
        for(let k=0;k<8;k++){const p=transformBuildingPoint(live.matrix,[0,1,2].map(i=>k&(1<<i)?model.hi[i]:model.lo[i]));const dx=p[0]-eye[0],dy=p[1]-eye[1],dz=p[2]-eye[2],forward=dx*cs+dz*sn,depth=forward*ct+dy*st;clip.push([depth,(dz*cs-dx*sn)/(vertical*aspect),(dy*ct-forward*st)/vertical]);}
        if(clip.every(p=>p[0]<.035)||clip.every(p=>p[0]>50)||clip.every(p=>p[1]>p[0])||clip.every(p=>p[1]<-p[0])||clip.every(p=>p[2]>p[0])||clip.every(p=>p[2]<-p[0]))continue;
        gl.uniformMatrix4fv(u.buildingTransform,false,new Float32Array(live.matrix));gl.bindVertexArray(model.vao);gl.drawElements(gl.TRIANGLES,model.count,gl.UNSIGNED_INT,0);count++;
      }
    }
    gl.uniform1i(u.buildingPass,0);gl.uniform1i(u.buildingObserve,0);return count;
  }
  // This function is a separate ideal-camera validation path. It is never
  // called by observeMain, game.js, or the normal R-key inference client.
  function observedBuildings(pick,state,slot,look,pitch,vertical,eye){
    const me=state.players.find(p=>p.slot===slot),{w,h,pixels}=pick,armors=[],visibleSurfaceKeys=[];gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
    const counts=new Map();for(let i=0;i<pixels.length;i+=4)if(pixels[i])counts.set(pixels[i],(counts.get(pixels[i])||0)+1);
    const cs=Math.cos(look),sn=Math.sin(look),ct=Math.cos(pitch),st=Math.sin(pitch),focal=h/(2*vertical);
    const project=p=>{const dx=p[0]-eye[0],dy=p[1]-eye[1],dz=p[2]-eye[2],forward=dx*cs+dz*sn,depth=forward*ct+dy*st;if(depth<=.035||depth>=50)return null;return [(w-1)/2+focal*(dz*cs-dx*sn)/depth,(h-1)/2-focal*(dy*ct-forward*st)/depth];};
    const visibleCorner=(points,p,id)=>{
      let sample=null,best=Infinity;
      for(const x of [Math.floor(p[0]),Math.ceil(p[0])])for(const y of [Math.floor(p[1]),Math.ceil(p[1])]){
        let positive=false,negative=false;for(let k=0;k<4;k++){const a=points[k],b=points[(k+1)%4],c=(b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]);if(c>1e-7)positive=true;if(c<-1e-7)negative=true;}
        if(positive&&negative)continue;const d=(x-p[0])**2+(y-p[1])**2;if(d<best){sample=[x,y];best=d;}
      }
      return sample&&pixels[4*((h-1-sample[1])*w+sample[0])]===id;
    };
    for(const live of state.structures||[]){if(live.team===me.team)continue;const b=buildingCatalog?.buildings.find(b=>b.id===live.id);if(!b)continue;
      for(const s of b.surfaces){const id=buildingPickIds.get(b.id+'/'+s.id);if(!id||!s.corners||s.corners.length!==4||(counts.get(id)||0)<9)continue;
        const part=live.parts?.find(p=>p.id===s.partId);if(!part||part.visible===false)continue;
        const world=s.corners.map(p=>transformBuildingPoint(part.matrix,p)),center=world.reduce((a,p)=>a.map((v,i)=>v+p[i]/4),[0,0,0]),normal=transformBuildingNormal(part.matrix,s.normal);
        if(normal.reduce((v,n,i)=>v+n*(eye[i]-center[i]),0)<=0)continue;
        const points=world.map(project);if(points.some(p=>!p||p[0]<0||p[1]<0||p[0]>w-1||p[1]>h-1))continue;
        if(points.some((p,i)=>Math.hypot(p[0]-points[(i+1)%4][0],p[1]-points[(i+1)%4][1])<2)||!points.every(p=>visibleCorner(points,p,id)))continue;
        armors.push({points,color:live.team===0?'red':'blue',number:b.kind==='outpost'?8:9,type:'small',width:s.width,height:s.height});
        visibleSurfaceKeys.push(b.id+'/'+s.id);
      }
    }
    // Render diagnostics are kept outside the allowed observation packet.
    arena.info.lastBuildingObservation={visibleSurfaceKeys};return {armors};
  }
  function buildingLights(structures) {
    const verts=[];
    for(const building of structures) {
      if(!building.alive)continue;
      const ink=building.protected?[.60,.82,.85]:building.team===0?[1,.28,.16]:[.19,.75,1];
      for(const b of building.boxes){
        const cx=fieldX(b.x),cz=fieldZ(b.z);
        const vertex=(mask,shade)=>verts.push(cx+((mask&1)?b.hx:-b.hx),b.y+((mask&2)?b.hy:-b.hy),
          cz+((mask&4)?b.hz:-b.hz),ink[0]*shade,ink[1]*shade,ink[2]*shade);
        const faces=[[0,4,6,2],[1,3,7,5],[0,1,5,4],[2,6,7,3],[0,2,3,1],[4,5,7,6]];
        for(const [i,f] of faces.entries())for(const k of [0,1,2,0,2,3])vertex(f[k],[.78,.84,.50,1,.90,.95][i]);
      }
    }
    return new Float32Array(verts);
  }
  // Unit sphere shared by all flying projectiles. World dimensions stay in
  // metres: 17/42 mm are the diameters, independent of the viewing vehicle.
  const projectileSphere=(()=>{
    const vertices=[],rings=8,segments=16;
    const point=(ring,segment)=>{
      const latitude=Math.PI*ring/rings,longitude=2*Math.PI*segment/segments;
      return [Math.sin(latitude)*Math.cos(longitude),Math.cos(latitude),Math.sin(latitude)*Math.sin(longitude)];
    };
    const add=p=>vertices.push([...p,.66+.34*Math.max(0,(-.34*p[0]+.83*p[1]+.44*p[2])/Math.hypot(.34,.83,.44))]);
    for(let ring=0;ring<rings;ring++)for(let segment=0;segment<segments;segment++){
      const a=point(ring,segment),b=point(ring,segment+1),c=point(ring+1,segment),d=point(ring+1,segment+1);
      if(ring>0)for(const p of [a,b,c])add(p);
      if(ring<rings-1)for(const p of [b,d,c])add(p);
    }
    return vertices;
  })();
  function sceneryProps(state,slot) {
    const verts=[];
    function vertex(point,color,shade) {
      verts.push(point[0],point[1],point[2],color[0]*shade,color[1]*shade,color[2]*shade);
    }
    for(const impact of state.impacts || []) {
      const cx=fieldX(impact.x), cz=fieldZ(impact.z), y=impact.y;
      const r=impact.scored?.076:.046, ink=impact.scored?[1,.90,.54]:[.72,.81,.85];
      const pts=[[cx+r,y,cz],[cx,y,cz+r],[cx-r,y,cz],[cx,y,cz-r]];
      for(let i=0;i<4;i++)for(const tip of [-1,1]) {
        vertex([cx,y+tip*r,cz],ink,1);vertex(pts[i],ink,.9);vertex(pts[(i+1)%4],ink,.9);
      }
    }
    for(const b of state.balls){
      const x=fieldX(b.x),z=fieldZ(b.z),y=b.y,heavy=b.diameter===42;
      const radius=(heavy?42:17)/2000,color=heavy?[1,1,1]:[1,.86,.04];
      for(const [nx,ny,nz,shade] of projectileSphere)
        vertex([x+nx*radius,y+ny*radius,z+nz*radius],color,shade);
    }
    return new Float32Array(verts);
  }

  function pickerBuffer(w,h) {
    if(!arena.picker) {
      const program=arena.makePicker();
      arena.picker={...program,target:gl.createFramebuffer(),color:gl.createRenderbuffer(),depth:gl.createRenderbuffer(),
        backdrop:gl.createFramebuffer(),backColor:gl.createRenderbuffer(),backDepth:gl.createRenderbuffer()};
    }
    const pick=arena.picker;
    gl.bindFramebuffer(gl.FRAMEBUFFER,pick.target);
    if(w!==pick.w || h!==pick.h) {
      for(const [fbo,color,depth] of [[pick.backdrop,pick.backColor,pick.backDepth],[pick.target,pick.color,pick.depth]]) {
        gl.bindFramebuffer(gl.FRAMEBUFFER,fbo);
        for(const [buffer,format,attachment] of [[color,gl.RGBA8,gl.COLOR_ATTACHMENT0],[depth,gl.DEPTH_COMPONENT24,gl.DEPTH_ATTACHMENT]]) {
          gl.bindRenderbuffer(gl.RENDERBUFFER,buffer);
          gl.renderbufferStorage(gl.RENDERBUFFER,format,w,h);
          gl.framebufferRenderbuffer(gl.FRAMEBUFFER,attachment,gl.RENDERBUFFER,buffer);
        }
      }
      pick.w=w;pick.h=h;pick.pixels=new Uint8Array(w*h*4);pick.cover=new Uint8Array(w*h*4);pick.camera='';
    }
    return pick;
  }

  function selectedPanel(pick,look,pitch,vertical,aspect) {
    const {w,h,pixels}=pick;
    gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
    const panels=new Map();
    for(let i=0;i<pixels.length;i+=4) {
      const id=pixels[i];
      if(!id)continue;
      const n=i/4, x=n%w, y=Math.floor(n/w), distance=pixels[i+1]*256+pixels[i+2];
      let panel=panels.get(id);
      if(!panel){panel={id,distance,x:0,y:0,count:0,left:x,right:x,bottom:y,top:y};panels.set(id,panel);}
      panel.distance=Math.min(panel.distance,distance);
      panel.x+=x;panel.y+=y;panel.count++;
      panel.left=Math.min(panel.left,x);panel.right=Math.max(panel.right,x);
      panel.bottom=Math.min(panel.bottom,y);panel.top=Math.max(panel.top,y);
    }
    let panel;
    for(const candidate of panels.values()) {
      if(!panel || candidate.distance<panel.distance || candidate.distance===panel.distance && candidate.id<panel.id)panel=candidate;
    }
    if(!panel)return null;
    // A railing can cover the middle of an otherwise visible panel. Pick a visible pixel.
    let bx=0,by=0,score=Infinity;
    const cx=panel.x/panel.count,cy=panel.y/panel.count;
    for(let y=panel.bottom;y<=panel.top;y++)for(let x=panel.left;x<=panel.right;x++) {
      if(pixels[(y*w+x)*4]!==panel.id)continue;
      const d=(x-cx)**2+(y-cy)**2;
      if(d<score){score=d;bx=x;by=y;}
    }
    const right=(2*(bx+.5)/w-1)*aspect*vertical, up=(2*(by+.5)/h-1)*vertical;
    const forward=Math.cos(pitch)-up*Math.sin(pitch);
    return {id:panel.id,yaw:look+Math.atan2(right,forward),
      pitch:Math.atan2(Math.sin(pitch)+up*Math.cos(pitch),Math.hypot(right,forward))+5*radians,
      width:(panel.right-panel.left+1)/w,height:(panel.top-panel.bottom+1)/h};
  }

  // Ideal game-camera observations. These are the four real corners of the dark
  // rectangular inset drawn by vehicleModel, not corners of its octagonal shell
  // or an axis-aligned image bounding box. No target position, velocity, seat ID
  // or hidden panel ID is sent in the armor records.
  function observedPanels(pick,s,slot,look,pitch,vertical,eye) {
    const {w,h,pixels}=pick, me=s.players.find(v=>v.slot===slot);
    gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
    const counts=new Map();
    for(let i=0;i<pixels.length;i+=4)if(pixels[i])counts.set(pixels[i],(counts.get(pixels[i])||0)+1);
    const cs=Math.cos(look),sn=Math.sin(look),ct=Math.cos(pitch),st=Math.sin(pitch);
    const focal=h/(2*vertical),cx=(w-1)/2,cy=(h-1)/2;
    const diagnostics={candidates:0,visible:0,rejected:{hidden:0,backFacing:0,clipped:0,partial:0,tooSmall:0}};
    const armors=[];
    function project(world) {
      const dx=world[0]-eye[0],dy=world[1]-eye[1],dz=world[2]-eye[2];
      const forward=dx*cs+dz*sn,depth=forward*ct+dy*st;
      if(depth<=.035 || depth>=50)return null;
      return [cx+focal*(dz*cs-dx*sn)/depth,cy-focal*(dy*ct-forward*st)/depth];
    }
    function cornerSample(points,corner,id) {
      const rounded=[Math.round(corner[0]),Math.round(corner[1])];
      if(pixels[4*((h-1-rounded[1])*w+rounded[0])]===id)return rounded;
      // A continuous corner can round onto the frame/background even though the
      // entire inset is visible. Use the nearest pixel centre INSIDE its quad,
      // restricted to the four centres bracketing this corner (<=1 px per axis).
      // Choose geometrically before reading IDs: never search past an occluder
      // for a favourable ID. Occlusion smaller than this footprint is unresolved.
      let sample=null,best=Infinity;
      for(const x of [Math.floor(corner[0]),Math.ceil(corner[0])])
        for(const y of [Math.floor(corner[1]),Math.ceil(corner[1])]) {
          let positive=false,negative=false;
          for(let k=0;k<4;k++) {
            const a=points[k],b=points[(k+1)%4];
            const cross=(b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]);
            if(cross>1e-7)positive=true;
            if(cross<-1e-7)negative=true;
          }
          if(positive&&negative)continue;
          const distance=(x-corner[0])**2+(y-corner[1])**2;
          if(distance<best){sample=[x,y];best=distance;}
        }
      return sample;
    }
    for(const v of s.players) {
      if(v.slot===slot || v.team===me.team || !v.online || v.hp<=0 || v.respawn)continue;
      const bodyCos=Math.cos(v.bodyYaw),bodySin=Math.sin(v.bodyYaw);
      for(const part of bodyCatalog[v.role]) {
        if(!part.panel)continue;
        const reference=(part.rigidReferenceHeight||0)*v.bodyScale;
        const center=reference?Math.max(part.rigidMountY*v.bodyHeight,
          part.rigidHalfHeight*reference+part.rigidGroundClearance*v.bodyScale):0;
        const worldOf=point=>[fieldX(v.x)+(point[2]*bodyCos-point[0]*bodySin)*v.bodyScale,
          v.y+(reference?center+(point[1]-part.rigidMountY)*reference:point[1]*v.bodyHeight),
          fieldZ(v.z)+(point[2]*bodySin+point[0]*bodyCos)*v.bodyScale];
        diagnostics.candidates++;
        const id=4*v.slot+panelIds[part.panel],count=counts.get(id)||0;
        if(!count){diagnostics.rejected.hidden++;continue;}
        const xFace=part.panel==='left'||part.panel==='right';
        const normal=part.panel==='front'||part.panel==='right'?1:-1;
        const along=xFace?2:0,fixed=xFace?0:2,poly=part.faces[part.face].map(i=>part.vertices[i]);
        const min=k=>Math.min(...poly.map(p=>p[k])),max=k=>Math.max(...poly.map(p=>p[k]));
        const mid=(min(1)+max(1))/2,hw=(max(along)-min(along))/2,hh=(max(1)-min(1))/2;
        const level=poly[0][fixed]+normal*.0009;
        const localCenter=[0,mid,0];localCenter[fixed]=level;
        const worldCenter=worldOf(localCenter);
        const worldNormal=xFace?[-normal*bodySin,0,normal*bodyCos]:[normal*bodyCos,0,normal*bodySin];
        if(worldNormal.reduce((sum,n,k)=>sum+n*(eye[k]-worldCenter[k]),0)<=0){
          diagnostics.rejected.backFacing++;continue;
        }
        const points=[[-.77,.76],[.77,.76],[.77,-.76],[-.77,-.76]].map(([u,v])=>{
          const local=[0,mid+v*hh,0];local[fixed]=level;local[along]=(xFace?1:-1)*normal*u*hw;
          return project(worldOf(local));
        });
        if(points.some(p=>!p || p[0]<0 || p[1]<0 || p[0]>w-1 || p[1]>h-1)){
          diagnostics.rejected.clipped++;continue;
        }
        // All four corner footprints must be visible at this image resolution.
        // Keep the continuous physical keypoints unchanged. readPixels is
        // bottom-up; points use a top-left pixel-centre origin (0,0).
        const samples=points.map(p=>cornerSample(points,p,id));
        if(samples.some(p=>!p)){diagnostics.rejected.tooSmall++;continue;}
        if(samples.some(p=>pixels[4*((h-1-p[1])*w+p[0])]!==id)){
          diagnostics.rejected.partial++;continue;
        }
        if(count<9 || points.some((p,i)=>Math.hypot(p[0]-points[(i+1)%4][0],p[1]-points[(i+1)%4][1])<2)){
          diagnostics.rejected.tooSmall++;continue;
        }
        armors.push({points,color:v.team===0?'red':'blue',number:v.role,type:v.role===1?'big':'small',
          width:2*.77*hw*v.bodyScale,height:2*.76*hh*(reference||v.bodyHeight)});
      }
    }
    diagnostics.visible=armors.length;
    return {armors,diagnostics};
  }

  // The box encloses the entire miniature even when crouched or turning. Expand to full
  // screen if it crosses the camera; only reject a car when its WHOLE box is out of sight.
  function screenBounds(v,ux,uy,uz,cs,sn,ct,st,vertical,aspect,w,h) {
    const dx=fieldX(v.x)-ux,dy=v.y+v.bodyHeight/2-uy,dz=fieldZ(v.z)-uz;
    const forward=dx*cs+dz*sn,side=dz*cs-dx*sn,up=dy*ct-forward*st,depth=forward*ct+dy*st;
    const radius=Math.hypot(.68*v.bodyScale,.6*v.bodyHeight);
    if(depth+radius<.035)return null;
    let left=0,right=w-1,top=h-1,bottom=0;
    if(depth>radius+.035) {
      const min=(a)=> (a-radius)/(a-radius<0?depth-radius:depth+radius);
      const max=(a)=> (a+radius)/(a+radius>0?depth-radius:depth+radius);
      left=Math.max(0,Math.floor((min(side)/(vertical*aspect)+1)*w/2)-1);
      right=Math.min(w-1,Math.ceil((max(side)/(vertical*aspect)+1)*w/2)+1);
      bottom=Math.max(0,Math.floor((min(up)/vertical+1)*h/2)-1);
      top=Math.min(h-1,Math.ceil((max(up)/vertical+1)*h/2)+1);
      if(left>right||bottom>top)return null;
    }
    return {left,right,bottom,top,near:(Math.hypot(dx,dy,dz)-radius)*512-2};
  }
  function coveredByVenue(boxes,pick) {
    for(const b of boxes)for(let y=b.bottom;y<=b.top;y++){
      let i=4*(y*pick.w+b.left);
      for(let x=b.left;x<=b.right;x++,i+=4){
        const range=pick.cover[i+1]*256+pick.cover[i+2];
        if(!range||range>=b.near)return false;
      }
    }
    return true;
  }

  function draw(canvas,s,slot,look,maxWidth,narrow=false,lookPitch,picking=false) {
    const box=canvas.getBoundingClientRect();
    if(!box.width||!box.height)return;
    const raster=rasterSize(canvas,s,slot,maxWidth),w=raster.width,h=raster.height;
    if(!picking && canvas.width!==raster.outputWidth)canvas.width=raster.outputWidth;
    if(!picking && canvas.height!==raster.outputHeight)canvas.height=raster.outputHeight;
    const ctx=picking?null:canvas.getContext('2d',{alpha:false});
    if(!arena){
      if(picking)return null;
      ctx.fillStyle='#172127';ctx.fillRect(0,0,w,h);ctx.fillStyle='#eceded';
      ctx.textAlign='center';ctx.font='17px Microsoft YaHei, sans-serif';
      ctx.fillText(errorText||'正在加载三维场馆…',w/2,h/2);
      return;
    }
    const p=s.players.find(v=>v.slot===slot);
    if(!p || !p.online)return;
    // A centered control has the same five-degree downward bias as the venue replay.
    const pitch=(lookPitch ?? p.pitch ?? 0)-5*radians;
    if(!picking) {
    const signature=[w,h,raster.coefficient,slot,look,pitch,narrow,generation,s.mode,s.center.x,s.center.y,s.center.z,s.center.r,...(s.zones || []).flatMap(z=>[z.owner,z.contested]),
      ...s.players.flatMap(v=>[v.slot,v.team,v.role,v.stance,v.x,v.y,v.z,v.yaw,v.bodyYaw,v.groundY,v.roll,v.eyeHeight,v.bodyHeight,v.bodyScale,v.online,v.respawn>0,v.hp===0,v.flashPanel]),
      ...(s.structures||[]).flatMap(b=>[b.id,b.team,b.protected,b.alive,...(b.parts||[]).flatMap(p=>[p.id,p.visible,...p.matrix])]),...(s.impacts||[]).flatMap(b=>[b.x,b.y,b.z,b.scored]), ...s.balls.flatMap(b=>[b.x,b.y,b.z,b.team,b.diameter])].join('/');
    if(cache.get(canvas)===signature)return;
    cache.set(canvas,signature);
    if(gpuCanvas.width<w)gpuCanvas.width=w;
    if(gpuCanvas.height<h)gpuCanvas.height=h;
    }
    const ux=fieldX(p.x),uz=fieldZ(p.z),cs=Math.cos(look),sn=Math.sin(look);
    const aspect=w/h,vertical=Math.tan((narrow?38:62)*radians/2);
    const eyeHeight=p.eyeHeight ?? ((p.role ?? (s.mode==='coop' && p.slot===0 ? 1 : 3))===1 ? .64 : .56);
    const uy=p.y+eyeHeight,ct=Math.cos(pitch),st=Math.sin(pitch);
    const driving=s.players.filter(v=>v.online && v.hp>0 && !v.respawn);
    let pass=arena,backdropHit=false,boxes;
    if(picking) {
      boxes=[];
      if(picking==='observe-buildings')boxes.push({left:0,right:w-1,bottom:0,top:h-1,near:0});
      for(const v of driving)if(picking!=='observe-buildings'&&v.team!==p.team) {
        const b=screenBounds(v,ux,uy,uz,cs,sn,ct,st,vertical,aspect,w,h);
        if(b)boxes.push(b);
      }
      if(!boxes.length)return null;
      pass=pickerBuffer(w,h);
      const camera=[ux,uy,uz,look,pitch,narrow,w,h].join('/');
      backdropHit=pass.camera===camera;
      if(backdropHit && coveredByVenue(boxes,pass)){gl.bindFramebuffer(gl.FRAMEBUFFER,null);return null;}
      pass.camera=camera;
      gl.bindFramebuffer(gl.FRAMEBUFFER,backdropHit?pass.target:pass.backdrop);
      gl.useProgram(pass.prog);gl.clearColor(0,0,0,1);gl.disable(gl.DITHER);
    }
    const u=pass.uniforms;
    gl.uniform1i(u.buildingPass,0);gl.uniform1i(u.buildingObserve,0);
    gl.viewport(0,0,w,h);gl.scissor(0,0,w,h);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
    gl.uniform3f(u.eye,ux,uy,uz);
    gl.uniform2f(u.heading,cs,sn);gl.uniform2f(u.tilt,ct,st);gl.uniform2f(u.lens,1/(vertical*aspect),1/vertical);
    const zones=s.zones && s.zones.length ? s.zones : [s.center];
    const cupPads=!picking && s.mode==='outpost' && zones.every(z=>z.points?.every(p=>p.outline?.length>=3));
    if(cupPads)prepareCupPads(zones);
    gl.uniform1i(u.useCupPads,cupPads?1:0);
    const footprints=[],inks=[],surfaces=[];
    for(const zone of zones)for(const site of (zone.points || [zone])){
      footprints.push(site.x,site.z,site.rx||zone.rx||zone.r||1,site.rz||zone.rz||zone.r||1);
      surfaces.push(site.y ?? 0);
      const tint=zone.contested ? [1,.85,.4] : zone.owner===0 ? [.86,.18,.16] : zone.owner===1 ? [.12,.56,.84] : [.99,.70,.22];
      inks.push(...tint,zone.shape==='rect'?1:0);
    }
    gl.uniform2f(u.fieldScale,scaleX,scaleZ);
    gl.uniform1i(u.zoneCount,footprints.length/4);
    gl.uniform4fv(u['zones[0]'],footprints);gl.uniform4fv(u['zoneInks[0]'],inks);
    gl.uniform1fv(u['zoneSurface[0]'],surfaces);
    const shadows=[],shapes=[];
    for(const v of driving) {
      const ground=v.groundY, rise=Math.max(0,v.y-ground);
      if(!Number.isFinite(ground)||rise>.9)continue;
      const size=v.bodyScale*(1+rise*.16);
      shadows.push(fieldX(v.x),fieldZ(v.z),ground,.35/(1+rise*5));
      shapes.push(Math.cos(v.bodyYaw),Math.sin(v.bodyYaw),1/(size*(v.role===1?.60:.54)),1/(size*(v.role===1?.49:.43)));
    }
    // Each submitted terrain bin receives only nearby wheels' shadows.
    let previousMask=-1;
    const nearby=[],nearShapes=[];
    gl.uniform1i(u.vehiclePass,0);
    gl.uniform1f(u.unitScale,1);gl.uniform1i(u.terrainPass,0);gl.uniform1i(u.hallPass,1);
    if(!backdropHit){
    gl.bindVertexArray(arena.hall.vao);gl.bindTexture(gl.TEXTURE_2D,arena.hall.texture);
    gl.drawArrays(gl.TRIANGLES,0,arena.hall.count);
    gl.uniform1i(u.hallPass,0);gl.bindTexture(gl.TEXTURE_2D,arena.tex);
    gl.uniform1f(u.unitScale,1/1024);gl.uniform1i(u.terrainPass,1);
    gl.bindVertexArray(arena.terrain);
    // Keep every triangle in every box touching the camera frustum, including at steep pitch.
    const slope=vertical*aspect, fx=cs*ct, fy=st, fz=sn*ct;
    const left=[slope*fx-sn,slope*fy,slope*fz+cs], right=[slope*fx+sn,slope*fy,slope*fz-cs];
    const top=[vertical*fx+cs*st,vertical*fy-ct,vertical*fz+sn*st];
    const bottom=[vertical*fx-cs*st,vertical*fy+ct,vertical*fz-sn*st];
    const planes=[[fx,fy,fz,.035],left,right,top,bottom];
    for(const plane of planes){
      plane[3]=(plane[3]||0)+plane[0]*ux+plane[1]*uy+plane[2]*uz-.001;
      plane.push(Math.abs(plane[0]),Math.abs(plane[1]),Math.abs(plane[2]));
    }
    // Adjacent index ranges with the same shadow uniforms are already ordered.
    // Submit those triangles together, keeping every triangle in its original order.
    let startIndex=0,drawCount=0;
    function submitRange(){
      if(drawCount)gl.drawElements(gl.TRIANGLES,drawCount,gl.UNSIGNED_INT,startIndex*4);
      drawCount=0;
    }
    for(const b of arena.bins){
      if(planes.some(p=>b.x*p[0]+b.y*p[1]+b.z*p[2]+b.ex*p[4]+b.ey*p[5]+b.ez*p[6]<p[3]))continue;
      let mask=0;
      for(let i=0;!picking && i<shadows.length;i+=4) {
        const x=shadows[i],z=shadows[i+1],y=shadows[i+2];
        if(x>=b.minX-.7 && x<=b.maxX+.7 && z>=b.minZ-.7 && z<=b.maxZ+.7 &&
            y>=b.minY-.16 && y<=b.maxY+.16)mask|=1<<(i/4);
      }
      if(mask!==previousMask || startIndex+drawCount!==b.offset)submitRange();
      if(mask!==previousMask) {
        nearby.length=nearShapes.length=0;
        for(let i=0;i<shadows.length;i+=4)if(mask & (1<<(i/4))) {
          nearby.push(shadows[i],shadows[i+1],shadows[i+2],shadows[i+3]);
          nearShapes.push(shapes[i],shapes[i+1],shapes[i+2],shapes[i+3]);
        }
        gl.uniform1i(u.shadowCount,nearby.length/4);
        if(mask){gl.uniform4fv(u['shadows[0]'],nearby);gl.uniform4fv(u['shadowShape[0]'],nearShapes);}
        previousMask=mask;
      }
      if(!drawCount)startIndex=b.offset;
      drawCount+=b.count;
    }
    submitRange();
    }
    if(picking) {
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER,pass.backdrop);
      if(!backdropHit)gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pass.cover);
      gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER,pass.target);
      gl.blitFramebuffer(0,0,w,h,0,0,w,h,gl.DEPTH_BUFFER_BIT,gl.NEAREST);
      gl.bindFramebuffer(gl.FRAMEBUFFER,pass.target);gl.clear(gl.COLOR_BUFFER_BIT);
    }
    gl.uniform1i(u.hallPass,0);
    gl.uniform1i(u.terrainPass,0);gl.uniform1i(u.vehiclePass,1);
    for(const v of driving) {
      if(v.slot===slot)continue;
      const model=vehicleModel(v.role,v.team);
      if(picking)gl.uniform1f(u.seatBase,picking==='observe-buildings'||v.team===p.team?-1:4*v.slot);
      gl.uniform3f(u.carOrigin,fieldX(v.x),v.y,fieldZ(v.z));
      gl.uniform4f(u.carShape,Math.cos(v.bodyYaw),Math.sin(v.bodyYaw),v.bodyScale,v.bodyHeight);
      gl.uniform4fv(u.rollCos,v.roll.map(Math.cos));gl.uniform4fv(u.rollSin,v.roll.map(Math.sin));
      gl.uniform1f(u.flashing,panelIds[v.flashPanel]||0);
      gl.bindVertexArray(model.vao);gl.drawArrays(gl.TRIANGLES,0,model.count);
    }
    gl.uniform1i(u.vehiclePass,0);
    arena.info.lastBuildingPartsDrawn=renderBuildingParts(s,u,picking==='observe-buildings',[ux,uy,uz],look,pitch,vertical,aspect);
    // Separate non-selectable geometry uses exactly the boxes the game host sends.
    if(s.structures?.some(b=>b.boxes?.length)){
      const key=s.structures.map(b=>[b.home,b.kind,b.team,b.protected,b.alive].join('.')).join('/');
      if(arena.lightKey!==key){
        arena.lightKey=key;const vertices=buildingLights(s.structures);
        if(!arena.lightBuffer){
          arena.lightBuffer=gl.createBuffer();arena.lightVao=gl.createVertexArray();
          gl.bindVertexArray(arena.lightVao);gl.bindBuffer(gl.ARRAY_BUFFER,arena.lightBuffer);
          gl.enableVertexAttribArray(0);gl.enableVertexAttribArray(1);
          gl.vertexAttribPointer(0,3,gl.FLOAT,false,24,0);gl.vertexAttribPointer(1,3,gl.FLOAT,false,24,12);
        }
        gl.bindBuffer(gl.ARRAY_BUFFER,arena.lightBuffer);gl.bufferData(gl.ARRAY_BUFFER,vertices,gl.STATIC_DRAW);arena.lightCount=vertices.length/6;
      }
      gl.uniform1f(u.unitScale,1);gl.bindVertexArray(arena.lightVao);gl.drawArrays(gl.TRIANGLES,0,arena.lightCount);
    }
    const props=sceneryProps(s,slot);
    if(props.length){
      gl.bindVertexArray(arena.props);gl.bindBuffer(gl.ARRAY_BUFFER,arena.moving);
      gl.bufferData(gl.ARRAY_BUFFER,props,gl.DYNAMIC_DRAW);
      gl.uniform1f(u.unitScale,1);gl.uniform1i(u.terrainPass,0);
      gl.drawArrays(gl.TRIANGLES,0,props.length/6);
    }
    if(picking) {
      try {return picking==='observe' ? observedPanels(pass,s,slot,look,pitch,vertical,[ux,uy,uz]) : picking==='observe-buildings'?observedBuildings(pass,s,slot,look,pitch,vertical,[ux,uy,uz]):selectedPanel(pass,look,pitch,vertical,aspect);}
      finally {
        gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.useProgram(arena.prog);
        gl.clearColor(.33,.40,.46,1);gl.enable(gl.DITHER);
      }
    }
    if(raster.coefficient!==1){ctx.imageSmoothingEnabled=true;ctx.imageSmoothingQuality='low';}
    ctx.drawImage(gpuCanvas,0,gpuCanvas.height-h,w,h,0,0,raster.outputWidth,raster.outputHeight);
    arena.info.lastRaster={width:w,height:h,outputWidth:raster.outputWidth,outputHeight:raster.outputHeight,coefficient:raster.coefficient};
  }
  function pickMain(canvas,state,look,pitch,narrow) {
    return draw(canvas,state,state.me,look,384,narrow,pitch,true);
  }
  function observeMain(canvas,state,look,lookPitch,narrow=false) {
    const box=canvas.getBoundingClientRect(),p=state.players.find(v=>v.slot===state.me);
    if(!box.width || !box.height || !p || !p.online || !arena)return null;
    const raster=rasterSize(canvas,state,state.me,640),width=raster.width,height=raster.height;
    const pitch=(lookPitch ?? p.pitch ?? 0)-5*radians,vertical=Math.tan((narrow?38:62)*radians/2);
    const eyeHeight=p.eyeHeight ?? ((p.role ?? (state.mode==='coop' && p.slot===0 ? 1 : 3))===1 ? .64 : .56);
    const cs=Math.cos(look),sn=Math.sin(look),ct=Math.cos(pitch),st=Math.sin(pitch);
    const result=draw(canvas,state,state.me,look,640,narrow,lookPitch,'observe');
    const diagnostics=result?.diagnostics || {candidates:0,visible:0,rejected:{hidden:0,backFacing:0,clipped:0,partial:0,tooSmall:0}};
    diagnostics.keypoints='dark-inset-corners; TL,TR,BR,BL; require four visible corner footprints';
    diagnostics.cornerVisibility={method:'corner pixel or nearest interior pixel centre',maxOffsetPerAxisPixels:1,
      limitation:'subpixel corner occlusion is unresolved; clipped keypoints are always rejected'};
    diagnostics.pixelOrigin='top-left pixel centre; overlay with (u+0.5)/width and (v+0.5)/height';
    diagnostics.cameraPosition=[fieldX(p.x),p.y+eyeHeight,fieldZ(p.z)];
    // Row-major rotation from camera (right, down, forward) to game (X,Y-up,Z).
    diagnostics.cameraToWorld=[-sn,cs*st,cs*ct,0,-ct,st,cs,sn*st,sn*ct];
    return {schema:'whuga-observation-v1',camera:{width,height,fx:height/(2*vertical),fy:height/(2*vertical),cx:(width-1)/2,cy:(height-1)/2},
      yaw:look,pitch,armors:result?.armors || [],diagnostics};
  }
  function observeBuildingsMain(canvas,state,look,lookPitch,narrow=false){
    const box=canvas.getBoundingClientRect(),p=state.players.find(v=>v.slot===state.me);if(!box.width||!box.height||!p?.online||!arena||!buildingCatalog)return null;
    arena.info.lastBuildingObservation={visibleSurfaceKeys:[]};
    const {width,height}=rasterSize(canvas,state,state.me,640),pitch=(lookPitch??p.pitch??0)-5*radians,vertical=Math.tan((narrow?38:62)*radians/2),result=draw(canvas,state,state.me,look,640,narrow,lookPitch,'observe-buildings');
    // Strict public observation fields only. No part IDs, transforms, phase,
    // position, velocity, protection state or lambda value leaves this path.
    return {schema:'whuga-observation-v1',time:state.tick/(state.simulation?.tickHz||60),camera:{width,height,fx:height/(2*vertical),fy:height/(2*vertical),cx:(width-1)/2,cy:(height-1)/2},yaw:look,pitch,armors:result?.armors||[]};
  }
  window.whugaArena={load,draw,pickMain,observeMain,observeBuildingsMain,get info(){return arena && arena.info;}};
})();
