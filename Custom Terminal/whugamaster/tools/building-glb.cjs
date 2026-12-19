'use strict';
// Source-only GLB reader: preserves the author hierarchy and complete transforms.
// No Assimp PreTransformVertices, external libraries, download, or shared assets.
const fs=require('node:fs'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const I=[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1];
const mul=(a,b)=>Array.from({length:16},(_,k)=>{const row=k%4,col=k>>2;let s=0;for(let q=0;q<4;q++)s+=a[row+4*q]*b[q+4*col];return s;});
const point=(m,p)=>[0,1,2].map(r=>m[r]*p[0]+m[r+4]*p[1]+m[r+8]*p[2]+m[r+12]);
const vector=(m,p)=>[0,1,2].map(r=>m[r]*p[0]+m[r+4]*p[1]+m[r+8]*p[2]);
const dot=(a,b)=>a.reduce((s,x,i)=>s+x*b[i],0),sub=(a,b)=>a.map((x,i)=>x-b[i]),add=(a,b)=>a.map((x,i)=>x+b[i]),scale=(a,s)=>a.map(x=>x*s);
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const unit=a=>{const n=Math.hypot(...a);return n>1e-16?scale(a,1/n):[0,0,0];};
function matrix(n){if(n.matrix)return n.matrix;const [x,y,z,w]=n.rotation||[0,0,0,1],s=n.scale||[1,1,1],t=n.translation||[0,0,0];return [(1-2*(y*y+z*z))*s[0],2*(x*y+z*w)*s[0],2*(x*z-y*w)*s[0],0,2*(x*y-z*w)*s[1],(1-2*(x*x+z*z))*s[1],2*(y*z+x*w)*s[1],0,2*(x*z+y*w)*s[2],2*(y*z-x*w)*s[2],(1-2*(x*x+y*y))*s[2],0,...t,1];}
function load(file){
 const raw=fs.readFileSync(file);assert.equal(raw.toString('ascii',0,4),'glTF');assert.equal(raw.readUInt32LE(4),2);assert.equal(raw.readUInt32LE(8),raw.length);
 let json,bin;for(let o=12;o<raw.length;){const length=raw.readUInt32LE(o),kind=raw.readUInt32LE(o+4);if(kind===0x4e4f534a)json=JSON.parse(raw.toString('utf8',o+8,o+8+length));else if(kind===0x004e4942)bin=raw.subarray(o+8,o+8+length);o+=8+length;}
 assert.ok(json&&bin);const world=[],parent=[],records=[],cache=new Map();
 function accessor(id){if(cache.has(id))return cache.get(id);const a=json.accessors[id],v=json.bufferViews[a.bufferView];assert.ok(!a.sparse,'Sparse accessor requires explicit implementation');const counts={SCALAR:1,VEC2:2,VEC3:3,VEC4:4,MAT4:16},n=counts[a.type],bytes={5126:4,5125:4,5123:2}[a.componentType];assert.ok(n&&bytes);const stride=v.byteStride||n*bytes,base=(v.byteOffset||0)+(a.byteOffset||0),out=[];for(let k=0;k<a.count;k++){const row=[];for(let c=0;c<n;c++){const p=base+k*stride+c*bytes;row.push(a.componentType===5126?bin.readFloatLE(p):a.componentType===5125?bin.readUInt32LE(p):bin.readUInt16LE(p));}out.push(n===1?row[0]:row);}cache.set(id,out);return out;}
 function walk(id,m,p){const n=json.nodes[id];parent[id]=p;world[id]=mul(m,matrix(n));if(n.mesh!==undefined)for(let primitive=0;primitive<json.meshes[n.mesh].primitives.length;primitive++){const q=json.meshes[n.mesh].primitives[primitive];assert.ok(q.mode===undefined||q.mode===4);records.push({node:id,primitive,mesh:n.mesh,material:q.material,world:world[id],positions:accessor(q.attributes.POSITION),normals:q.attributes.NORMAL===undefined?null:accessor(q.attributes.NORMAL),uv:q.attributes.TEXCOORD_0===undefined?null:accessor(q.attributes.TEXCOORD_0),indices:accessor(q.indices)});}for(const c of n.children||[])walk(c,world[id],id);}
 for(const n of json.scenes[json.scene||0].nodes)walk(n,I,-1);
 const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];for(const r of records)for(const v of r.positions){const p=point(r.world,v);for(let i=0;i<3;i++){lo[i]=Math.min(lo[i],p[i]);hi[i]=Math.max(hi[i],p[i]);}}
 const ext=hi.map((x,i)=>x-lo[i]),long=ext.indexOf(Math.max(...ext)),vertical=ext.indexOf(Math.min(...ext)),short=3-long-vertical,axes=[long,vertical,short],factor=28/ext[long],offset=lo.map((x,i)=>(x+hi[i])/2);offset[vertical]=lo[vertical]+.301/factor;
 const signs=[-1,1,-1],field=I.map(()=>0);field[15]=1;for(let i=0;i<3;i++){field[i+4*axes[i]]=signs[i]*factor;field[i+12]=-offset[axes[i]]*signs[i]*factor;}
 const descendant=(id,root)=>{for(let n=id;n>=0;n=parent[n])if(n===root)return true;return false;};
 return {json,bin,raw,world,parent,records,accessor,field,normalization:{lo,hi,axes,signs,scale:factor,offset},sha256:createHash('sha256').update(raw).digest('hex'),descendant};
}
function transformed(record,m,origin=[0,0,0]){const t=mul(m,record.world);return record.positions.map(p=>sub(point(t,p),origin));}
function planeCandidates(records,source,origin=[0,0,0]){
 const groups=new Map();for(const r of records){const v=transformed(r,source.field,origin);for(let k=0;k<r.indices.length;k+=3){const ids=r.indices.slice(k,k+3),p=ids.map(i=>v[i]),n0=cross(sub(p[1],p[0]),sub(p[2],p[0])),area=Math.hypot(...n0)/2;if(area<1e-12)continue;const n=unit(n0),d=dot(n,p[0]),key=[r.material,...n.map(x=>Math.round(x*10000)),Math.round(d*100000)].join('/');let g=groups.get(key);if(!g)groups.set(key,g={material:r.material,normal:n,d,area:0,triangles:[],nodes:new Set(),points:[]});g.area+=area;g.triangles.push({node:r.node,primitive:r.primitive,triangle:k/3});g.nodes.add(r.node);g.points.push(...p);}}
 return [...groups.values()].sort((a,b)=>b.area-a.area).map(g=>({...g,nodes:[...g.nodes]}));
}
function connectedRecords(record){
 const cells=new Map(),parent=[],remap=record.positions.map(p=>{const key=p.map(x=>Math.round(x*1e6)).join('/');if(!cells.has(key)){cells.set(key,parent.length);parent.push(parent.length);}return cells.get(key);});
 const find=i=>parent[i]===i?i:parent[i]=find(parent[i]),join=(a,b)=>{a=find(a);b=find(b);if(a!==b)parent[b]=a;};
 for(let k=0;k<record.indices.length;k+=3){join(remap[record.indices[k]],remap[record.indices[k+1]]);join(remap[record.indices[k]],remap[record.indices[k+2]]);}
 const groups=new Map();for(let k=0;k<record.indices.length;k+=3){const id=find(remap[record.indices[k]]);if(!groups.has(id))groups.set(id,{indices:[],sourceTriangleIndices:[]});const g=groups.get(id);g.indices.push(...record.indices.slice(k,k+3));g.sourceTriangleIndices.push(k/3);}
 return [...groups.values()].map((g,i)=>({...record,...g,sourceConnectedComponent:i}));
}
module.exports={load,I,mul,point,vector,dot,sub,add,scale,cross,unit,transformed,planeCandidates,connectedRecords};
