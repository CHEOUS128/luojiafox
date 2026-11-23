"""Shared mesh, ground-sampling and scene-prop helpers."""
import math
import struct
from pathlib import Path

import numpy as np

SEATS = (1, 3, 4, 7, 101, 103, 104, 107)
def mesh_arrays(path):
    with path.open("rb") as f:
        magic,n,ni,w,h=struct.unpack("<8sIIII",f.read(24))
        if magic!=b"RMUF27V1": raise ValueError("Unsupported arena model")
        p=np.fromfile(f,np.dtype([("pos","<i2",(4,)),("rest","V8")]),n)["pos"][:,:3].astype(float)/1024
        tri=np.fromfile(f,"<u4",ni).reshape(-1,3)
    return p[tri]
def surface_lookup(tri):
    # The top surface at each route waypoint is found from the venue geometry.
    # Cache 5 cm grid cells; only triangles with a nonzero projected area matter.
    a,b,c=tri[:,0],tri[:,1],tri[:,2]
    ux,uz=b[:,0]-a[:,0],b[:,2]-a[:,2]
    vx,vz=c[:,0]-a[:,0],c[:,2]-a[:,2]
    den=ux*vz-uz*vx
    lo,hi=tri.min(1),tri.max(1)
    bins, heights={},{}
    def floor(x,z):
        fine=(round(x*20),round(z*20))
        if fine in heights: return heights[fine]
        x,z=np.array(fine)/20
        cell=(math.floor(x),math.floor(z))
        if cell not in bins:
            ix,iz=cell
            bins[cell]=np.flatnonzero((lo[:,0]<=ix+1)&(hi[:,0]>=ix)&(lo[:,2]<=iz+1)&(hi[:,2]>=iz)&(abs(den)>1e-8))
        ids=bins[cell];dx=x-a[ids,0];dz=z-a[ids,2]
        u=(dx*vz[ids]-dz*vx[ids])/den[ids];v=(ux[ids]*dz-uz[ids]*dx)/den[ids]
        y=a[ids,1]+u*(b[ids,1]-a[ids,1])+v*(c[ids,1]-a[ids,1])
        hits=y[(u>=-1e-5)&(v>=-1e-5)&(u+v<=1.00001)]
        if len(hits)==0: raise ValueError(f"No ground surface at {x},{z}")
        heights[fine]=float(hits.max())
        return heights[fine]
    return floor
class Props:
    def __init__(self): self.v=[];self.idx=[]
    def face(self,pts,col):
        i=len(self.v);self.v.extend([(*p,*col) for p in pts]);self.idx.extend([i,i+1,i+2,i,i+2,i+3])
    def box(self,x,y,z,sx,sy,sz,c):
        a=np.array([x,y,z]);s=np.array([sx,sy,sz])/2
        points=[tuple(a+s*[dx,dy,dz]) for dx,dy,dz in [(-1,-1,-1),(1,-1,-1),(1,1,-1),(-1,1,-1),(-1,-1,1),(1,-1,1),(1,1,1),(-1,1,1)]]
        for ids,k in [([0,1,2,3],.8),([4,7,6,5],.9),([0,3,7,4],.77),([1,5,6,2],.9),([0,4,5,1],.62),([3,2,6,7],1)]:
            self.face([points[n] for n in ids],tuple(round(h*k) for h in c))
    def wheel(self,x,y,z,r,w):
        for j in range(16):
            a=math.tau*j/16;b=math.tau*(j+1)/16
            p=[(x+r*math.cos(theta),y+r*math.sin(theta),z+side*w/2) for theta,side in [(a,-1),(b,-1),(b,1),(a,1)]]
            self.face(p,(26+int(12*math.sin(a)),30+int(12*math.sin(a)),35+int(12*math.sin(a))))
            for face in [-1,1]:
                zf=z+face*w/2
                self.face([(x,y,zf),(p[0][0],p[0][1],zf),(p[1][0],p[1][1],zf),(x,y,zf)],(38,44,52))
    def save(self,p):
        fmt=np.dtype([("pos","<i2",(4,)),("color","u1",(4,)),("uv","<f2",(2,))])
        raw=np.zeros(len(self.v),dtype=fmt); arr=np.array(self.v)
        raw["pos"][:,:3]=np.rint(arr[:,:3]*1024).astype(np.int16);raw["color"][:,:3]=arr[:,3:].astype(np.uint8)
        with p.open("wb") as fp:
            fp.write(struct.pack("<8sIIII",b"RMUF27V1",len(raw),len(self.idx),1,1))
            raw.tofile(fp);np.asarray(self.idx,dtype="<u4").tofile(fp);fp.write(bytes((255,255,255,255)))

def make_props(out):
    hall=Props()
    hall.box(0,-.37,0,40,.08,27,(91,99,108))
    # An unbranded, synthetic exhibition hall surrounds the actual field.
    for side in [-1,1]:
        hall.box(side*18,2.7,0,.18,6.1,24,(117,132,145))
        hall.box(0,2.7,side*11.9,36,6.1,.20,(121,135,145))
        for t in np.arange(-15,16,3):
            hall.box(t,3.8,side*11.76,2.85,.88,.1,(187,210,220))
            hall.box(t,2.7,side*11.63,.12,6,.18,(54,67,77))
            hall.box(t,.96,side*11.72,2.8,.65,.1,(80,96,110))
        for t in np.arange(-9,10,3):
            hall.box(side*17.85,3.8,t,.1,.88,2.85,(193,215,224))
            hall.box(side*17.71,2.7,t,.18,6,.12,(56,69,77))
    hall.box(0,6.2,0,37,.18,24,(123,135,144))
    for x in range(-15,16,3):
        hall.box(x,5.94,0,.15,.28,24,(74,83,94))
        for z in [-7,0,7]:hall.box(x+.35,5.77,z,.20,.05,3.2,(235,240,239))
    hall.save(out/'hall.mesh')
    robot=Props()
    for x in [-.23,.23]:
        for z in [-.246,.246]: robot.wheel(x,.14,z,.14,.12)
    robot.box(0,.17,0,.67,.14,.44,(50,59,64))
    robot.box(-.02,.29,0,.56,.15,.44,(203,64,66))
    robot.box(-.03,.39,0,.34,.11,.32,(193,200,202))
    robot.box(.13,.42,0,.09,.065,.16,(42,54,63))
    for side in [-1,1]:
        for x in [-.23,.23]:
            robot.box(x,.14,side*.311,.10,.085,.014,(98,106,109))
        robot.box(-.19,.306,side*.224,.10,.023,.012,(236,219,211))
        robot.box(.20,.306,side*.224,.08,.023,.012,(236,219,211))
    robot.save(out/'cart.mesh')
