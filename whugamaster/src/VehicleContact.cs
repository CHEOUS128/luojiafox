using System;

// All distances used by the contact solver are metres. The game's X/Z are
// map coordinates, with different scales on each axis and in each venue.
public sealed partial class Game
{
    private const double ContactSlop = .0004;
    private const double PushFraction = .25;
    internal const double SpinPeriodSeconds = 3;
    private readonly Motion[] motions;
    private struct Motion
    {
        internal double X, Z, InitialX, InitialZ, InitialY, InitialYaw, InitialLift, WantedX, WantedZ;
        internal bool Active, InitialAir, InitialRoof;
        internal int Linked, InitialLands;
    }

    // The horizontal silhouette encloses the wheel hubs and face plates.
    // A small corner bevel lets vehicles pass corner-to-corner smoothly.
    private struct Hull
    {
        internal double X, Z, Y, H, BodyHeight, C, S, L, W;
        internal ArcadeBody.Bounds[] RigidParts;
        internal Hull(Player p, double x, double z, double y, double h, double yaw, ArenaTerrain terrain)
        {
            X=x*terrain.MetresX; Z=z*terrain.MetresZ; Y=y; BodyHeight=h;
            H=ArcadeBody.CollisionHeight(p.Role,h,p.BodyScale);
            RigidParts=ArcadeBody.RigidBounds(p.Role,h,p.BodyScale);
            C=Math.Cos(yaw); S=Math.Sin(yaw);
            L=(ArcadeBody.HalfLength(p.Role)+ArcadeBody.PlateExtent)*p.BodyScale;
            W=(ArcadeBody.HalfWidth(p.Role)+ArcadeBody.HubExtent)*p.BodyScale;
        }
        internal double Radius(double nx,double nz)
        {
            double f=Math.Abs(nx*C+nz*S), s=Math.Abs(-nx*S+nz*C);
            return L*f + W*s - .016*Math.Min(f,s);
        }
    }
    private Hull Pose(Player p) { return new Hull(p,p.X,p.Z,p.Y,p.Height,p.BodyYaw,terrain); }
    private static bool Axis(Hull a,Hull b,double x,double z,ref double depth,ref double nx,ref double nz)
    {
        double delta=(b.X-a.X)*x+(b.Z-a.Z)*z;
        double d=a.Radius(x,z)+b.Radius(x,z)-Math.Abs(delta);
        if (d<=0) return false;
        if (d<depth) { depth=d; nx=delta<0 ? -x:x; nz=delta<0 ? -z:z; }
        return true;
    }
    private static bool Axes(Hull a,Hull b,Hull basis,ref double d,ref double nx,ref double nz)
    {
        const double k=.7071067811865475;
        return Axis(a,b,basis.C,basis.S,ref d,ref nx,ref nz) &&
            Axis(a,b,-basis.S,basis.C,ref d,ref nx,ref nz) &&
            Axis(a,b,(basis.C-basis.S)*k,(basis.S+basis.C)*k,ref d,ref nx,ref nz) &&
            Axis(a,b,(basis.C+basis.S)*k,(basis.S-basis.C)*k,ref d,ref nx,ref nz);
    }
    private static bool Overlap(Hull a,Hull b,out double d,out double nx,out double nz)
    {
        nx=nz=0; d=double.MaxValue;
        return Math.Abs(a.X-b.X)<.84 && Math.Abs(a.Z-b.Z)<.84 &&
            a.Y+a.H>b.Y+ContactSlop && b.Y+b.H>a.Y+ContactSlop &&
            Axes(a,b,a,ref d,ref nx,ref nz) && Axes(a,b,b,ref d,ref nx,ref nz);
    }
    private bool MeetsCar(Player p,Hull candidate)
    {
        foreach (Player other in players) {
            if (other==p || other.Hp<=0 || other.Token==null) continue;
            double d,nx,nz;
            if (Overlap(candidate,Pose(other),out d,out nx,out nz) && d>ContactSlop) return true;
        }
        return false;
    }
    private bool HasChassisRoom(Hull h)
    {
        if(!CupHasVehicleRoom(h)) return false;
        // Check the corners and edges in addition to the terrain controller's
        // wheel/support probes. Allow suspension travel across small floor lips.
        for (int i=-1;i<=1;i++) for (int j=-1;j<=1;j++) {
            if (i==0 && j==0) continue;
            double bevel=i!=0 && j!=0 ? .008 : 0;
            double x=h.X+i*(h.L-bevel)*h.C-j*(h.W-bevel)*h.S;
            double z=h.Z+i*(h.L-bevel)*h.S+j*(h.W-bevel)*h.C;
            if (!terrain.ClearBodyProbe(x/terrain.MetresX,z/terrain.MetresZ,h.Y,h.BodyHeight)) return false;
        }
        // Rigid panels keep their physical size when the body lowers. Check
        // their entire footprint and vertical span, including the mounting frame.
        // Half-cell sampling also visits thin frames at arbitrary body headings.
        foreach(ArcadeBody.Bounds part in h.RigidParts) {
            int xs=Math.Max(1,(int)Math.Ceiling((part.MaxX-part.MinX)/.025));
            int zs=Math.Max(1,(int)Math.Ceiling((part.MaxZ-part.MinZ)/.025));
            for(int ix=0;ix<=xs;ix++) for(int iz=0;iz<=zs;iz++) {
                double localX=part.MinX+(part.MaxX-part.MinX)*ix/xs;
                double localZ=part.MinZ+(part.MaxZ-part.MinZ)*iz/zs;
                double x=h.X+localZ*h.C-localX*h.S,z=h.Z+localZ*h.S+localX*h.C;
                if(!terrain.ClearRigidProbe(x/terrain.MetresX,z/terrain.MetresZ,h.Y,part.MinY,part.MaxY))return false;
            }
        }
        return true;
    }

    // The cup's moving buildings are removed from the terrain mesh. Vehicle
    // exclusion therefore uses their same solid triangles. Broad bounds only
    // accelerate queries; empty openings never become solid building boxes.
    private double[][] cupVehicleBounds;
    private bool CupHasVehicleRoom(Hull h)
    {
        if(mode!="outpost") return true;
        EnsureCupStructures();
        if(cupVehicleBounds==null) {
            cupVehicleBounds=new double[4][];
            for(int i=0;i<4;i++) {
                var lo=new[]{double.MaxValue,double.MaxValue,double.MaxValue};
                var hi=new[]{double.MinValue,double.MinValue,double.MinValue};
                double motionMargin=0;
                foreach(var part in cupRuntime[i].Asset.Parts) {
                    if(!part.Solid||part.Bvh==null)continue;
                    if(part.Group=="outpostRotor")motionMargin=Math.Max(motionMargin,2*part.RotorRadius);
                    else if(part.Group=="baseArmor")motionMargin=Math.Max(motionMargin,Math.Sqrt(CADot(part.OpenTranslation,part.OpenTranslation)));
                    else if(part.Group=="dartSlide")motionMargin=Math.Max(motionMargin,.56);
                    var matrix=CupPartMatrix(i,part,1);
                    for(int c=0;c<8;c++) {
                        var p=CATransform(matrix,new[]{(c&1)==0?part.Bvh.Min[0]:part.Bvh.Max[0],(c&2)==0?part.Bvh.Min[1]:part.Bvh.Max[1],(c&4)==0?part.Bvh.Min[2]:part.Bvh.Max[2]});
                        for(int k=0;k<3;k++){lo[k]=Math.Min(lo[k],p[k]);hi[k]=Math.Max(hi[k],p[k]);}
                    }
                }
                // Only a broad-phase margin: includes all approved motion.
                // Detailed triangle checks below still decide collision.
                cupVehicleBounds[i]=new[]{lo[0]-motionMargin,lo[1]-motionMargin,lo[2]-motionMargin,hi[0]+motionMargin,hi[1]+motionMargin,hi[2]+motionMargin};
            }
        }
        double x=h.X-50*terrain.MetresX,z=h.Z-30*terrain.MetresZ;
        double radius=Math.Sqrt(h.L*h.L+h.W*h.W);
        for(int i=0;i<4;i++) {
            var bound=cupVehicleBounds[i];
            if(x+radius<bound[0]||x-radius>bound[3]||h.Y+h.H<bound[1]||h.Y>bound[4]||z+radius<bound[2]||z-radius>bound[5])continue;
            foreach(var part in cupRuntime[i].Asset.Parts) {
                if(!part.Solid||part.Bvh==null)continue;
                var toWorld=CupPartMatrix(i,part,1);
                // Vehicle body uses its existing horizontal collision hull.
                // Separate rigid panel bounds preserve low-posture clearance.
                if(CupBoxTouchesPart(part,toWorld,h,x,z,0,h.BodyHeight,h.L,h.W,0,0))return false;
                foreach(var rigid in h.RigidParts) {
                    if(CupBoxTouchesPart(part,toWorld,h,x,z,rigid.MinY,rigid.MaxY,
                        (rigid.MaxZ-rigid.MinZ)/2,(rigid.MaxX-rigid.MinX)/2,
                        (rigid.MaxZ+rigid.MinZ)/2,(rigid.MaxX+rigid.MinX)/2))return false;
                }
            }
        }
        return true;
    }
    private static bool CupBoxTouchesPart(CupAssetPart part,double[] world,Hull hull,double x,double z,
        double bottom,double top,double length,double width,double forward,double side)
    {
        double cx=x+forward*hull.C-side*hull.S,cz=z+forward*hull.S+side*hull.C,cy=hull.Y+(bottom+top)/2;
        var toBox=new[]{hull.C,0.0,-hull.S,0.0,0.0,1.0,0.0,0.0,hull.S,0.0,hull.C,0.0,
            -hull.C*cx-hull.S*cz,-cy,hull.S*cx-hull.C*cz,1.0};
        var half=new[]{Math.Max(0,length-ContactSlop),Math.Max(0,(top-bottom)/2-ContactSlop),Math.Max(0,width-ContactSlop)};
        return CupBoxBvh(part.Bvh,part,CAMultiply(toBox,world),half);
    }
    private static bool CupBoxBvh(CupBvh node,CupAssetPart part,double[] transform,double[] half)
    {
        var lo=new[]{double.MaxValue,double.MaxValue,double.MaxValue};
        var hi=new[]{double.MinValue,double.MinValue,double.MinValue};
        for(int c=0;c<8;c++) {
            var p=CATransform(transform,new[]{(c&1)==0?node.Min[0]:node.Max[0],(c&2)==0?node.Min[1]:node.Max[1],(c&4)==0?node.Min[2]:node.Max[2]});
            for(int k=0;k<3;k++){lo[k]=Math.Min(lo[k],p[k]);hi[k]=Math.Max(hi[k],p[k]);}
        }
        for(int k=0;k<3;k++)if(lo[k]>half[k]||hi[k]<-half[k])return false;
        if(node.Faces==null)return (node.Left!=null&&CupBoxBvh(node.Left,part,transform,half))||(node.Right!=null&&CupBoxBvh(node.Right,part,transform,half));
        foreach(int index in node.Faces) {
            var f=part.Faces[index];
            var a=CATransform(transform,part.Vertices[f[0]]);var b=CATransform(transform,part.Vertices[f[1]]);var c=CATransform(transform,part.Vertices[f[2]]);
            if(CupTriangleBox(a,b,c,half))return true;
        }
        return false;
    }
    internal static bool CupTriangleBox(double[] a,double[] b,double[] c,double[] half)
    {
        var edges=new[]{CASub(b,a),CASub(c,b),CASub(a,c)};
        var normal=CACross(edges[0],edges[1]);
        if(CADot(normal,normal)<1e-20)return false;
        for(int k=0;k<3;k++)if(Math.Min(a[k],Math.Min(b[k],c[k]))>half[k]||Math.Max(a[k],Math.Max(b[k],c[k]))<-half[k])return false;
        if(!CupTriangleAxis(a,b,c,half,normal))return false;
        foreach(var e in edges) {
            if(!CupTriangleAxis(a,b,c,half,new[]{0.0,e[2],-e[1]})||
               !CupTriangleAxis(a,b,c,half,new[]{-e[2],0.0,e[0]})||
               !CupTriangleAxis(a,b,c,half,new[]{e[1],-e[0],0.0}))return false;
        }
        return true;
    }
    private static bool CupTriangleAxis(double[] a,double[] b,double[] c,double[] half,double[] axis)
    {
        double pa=CADot(a,axis),pb=CADot(b,axis),pc=CADot(c,axis);
        double radius=half[0]*Math.Abs(axis[0])+half[1]*Math.Abs(axis[1])+half[2]*Math.Abs(axis[2]);
        return Math.Min(pa,Math.Min(pb,pc))<=radius+1e-12&&Math.Max(pa,Math.Max(pb,pc))>=-radius-1e-12;
    }
    private bool CanChangeHeight(Player p,double height)
    {
        int steps=Math.Max(1,(int)Math.Ceiling(Math.Abs(height-p.Height)/.025));
        for(int i=1;i<=steps;i++) {
            double next=p.Height+(height-p.Height)*i/steps;
            Hull h=new Hull(p,p.X,p.Z,p.Y,next,p.BodyYaw,terrain);
            if(!terrain.HasRoom(p.X,p.Z,p.Y,next) || !HasChassisRoom(h) || MeetsCar(p,h))return false;
        }
        return true;
    }
    private bool CanRise(Player p) { return CanChangeHeight(p,p.StandingHeight); }
    private bool CanLower(Player p) { return CanChangeHeight(p,p.LowHeight); }
    private double LowGroundHeight(Hull h)
    {
        // A flat low chassis must follow the floor under its full footprint,
        // not only the centre sample. Otherwise its 6 mm panel clearance can
        // snag on a shallow sloping floor before the centre reaches that slope.
        // Only walkable supports within the existing 70 mm step allowance count;
        // walls and overhead beams are not landing surfaces at this height.
        double y=h.Y;
        foreach(ArcadeBody.Bounds part in h.RigidParts) {
            int xs=Math.Max(1,(int)Math.Ceiling((part.MaxX-part.MinX)/.025));
            int zs=Math.Max(1,(int)Math.Ceiling((part.MaxZ-part.MinZ)/.025));
            for(int ix=0;ix<=xs;ix++) for(int iz=0;iz<=zs;iz++) {
                double localX=part.MinX+(part.MaxX-part.MinX)*ix/xs;
                double localZ=part.MinZ+(part.MaxZ-part.MinZ)*iz/zs;
                double x=h.X+localZ*h.C-localX*h.S,z=h.Z+localZ*h.S+localX*h.C;
                y=Math.Max(y,terrain.Landing(x/terrain.MetresX,z/terrain.MetresZ,h.Y+.07));
            }
        }
        return y;
    }
    private bool HasLandingClearance(Player p,double x,double z,double y,double yaw)
    {
        // A jump may clear a reachable low deck. It must not let the side frame
        // hook over an unreachable tall wall and suspend the car while falling.
        double floor=terrain.Landing(x,z,y+.025);
        return Double.IsInfinity(floor) || HasChassisRoom(new Hull(p,x,z,floor,p.Height,yaw,terrain));
    }
    private double ShadowFloor(Player p)
    {
        double y=terrain.Landing(p.X,p.Z,p.Y+.025);
        return Double.IsInfinity(y) ? p.Y : y;
    }
    private void ResetContact(Player p)
    {
        p.SpaceBlocked=p.OnRoof=false; p.LifeId++; p.LastTouch=-60;
        p.Spinning=p.Realigning=false; p.SpinSequence=0;
        p.ContactKind=""; p.ContactSeq=p.LandSeq=0;
    }
    private bool FindClearSpace(Player p,bool requireSupply,bool localFloor)
    {
        double cx=p.X, cz=p.Z;
        for (int ring=0;ring<=5;ring++) for (int j=-ring;j<=ring;j++) for (int i=-ring;i<=ring;i++) {
            if (Math.Max(Math.Abs(i),Math.Abs(j))!=ring) continue;
            double x=cx+i*.2/terrain.MetresX, z=cz+j*.2/terrain.MetresZ;
            if (requireSupply) {
                Marker m=supplies[p.Team];
                double dx=(x-m.X)*terrain.MetresX,dz=(z-m.Z)*terrain.MetresZ;
                if (dx*dx+dz*dz>SupplyRadius*SupplyRadius) continue;
            }
            double startY=localFloor ? terrain.Landing(x,z,p.Y+.07) : terrain.Ground(x,z), y;
            if (Double.IsInfinity(startY) || (localFloor && Math.Abs(startY-p.Y)>.72) ||
                !terrain.CanStand(x,z,startY,p.StandingHeight,out y)) continue;
            Hull h=new Hull(p,x,z,y,p.StandingHeight,p.BodyYaw,terrain);
            if (!HasChassisRoom(h) || MeetsCar(p,h)) continue;
            p.X=x; p.Z=z; p.Y=y; return true;
        }
        return false;
    }

    private void TurnBody(Player p)
    {
        const double spinRadiansPerTick=2*Math.PI/(SpinPeriodSeconds*Hz);
        double delta=p.Spinning ? spinRadiansPerTick : Math.IEEERemainder(p.Yaw-p.BodyYaw,2*Math.PI);
        if (Math.Abs(delta)<.000001) { p.Realigning=false; return; }
        // Let the chassis settle back under the camera after spin, including when a wall blocks the turn.
        if (p.Realigning) delta=Clamp(delta,-Math.PI/Hz,Math.PI/Hz);
        int steps=(int)Math.Ceiling(Math.Abs(delta)/.10);
        double inc=delta/steps;
        for(int i=0;i<steps;i++) {
            Hull h=new Hull(p,p.X,p.Z,p.Y,p.Height,p.BodyYaw+inc,terrain);
            if (MeetsCar(p,h) || !HasChassisRoom(h) ||
                (p.Air && !HasLandingClearance(p,p.X,p.Z,p.Y,p.BodyYaw+inc))) break;
            p.BodyYaw+=inc;
        }
        p.BodyYaw=Math.IEEERemainder(p.BodyYaw,2*Math.PI);
    }

    private void Vertical(Player p)
    {
        double old=p.Y;
        p.Lift-=10.0/Hz;
        double next=old+p.Lift/Hz;
        bool onRoof=false;
        if(p.Lift<=0) {
            double ground=terrain.Landing(p.X,p.Z,old+.025);
            double support=ground;
            foreach(Player other in players) {
                if(other==p || other.Hp<=0 || other.Token==null) continue;
                Hull b=Pose(other);
                double roof=b.Y+b.H;
                if (roof<=support || roof>old+.0005 || next>roof) continue;
                Hull a=Pose(p); a.Y=b.Y;
                double d,nx,nz;
                if(Overlap(a,b,out d,out nx,out nz)) { support=roof; onRoof=true; }
            }
            if(next<=support) {
                p.Y=support; p.Lift=0; p.Air=onRoof;
                if(!p.OnRoof) p.LandSeq++;
                p.OnRoof=onRoof; return;
            }
        }
        Hull candidate=new Hull(p,p.X,p.Z,next,p.Height,p.BodyYaw,terrain);
        if(terrain.HasRoom(p.X,p.Z,next,p.Height) && HasChassisRoom(candidate) && !MeetsCar(p,candidate)) p.Y=next;
        else p.Lift=0;
        p.OnRoof=false;
    }

    // Apply the requested displacement when the terrain is clear. Resolving
    // blocked motion one component at a time preserves sliding along walls.
    private bool Shift(Player p,double dx,double dz)
    {
        if(Math.Abs(dx)+Math.Abs(dz)<1e-10) return true;
        double x=p.X+dx/terrain.MetresX, z=p.Z+dz/terrain.MetresZ, y=p.Y;
        if(p.Air) { if(!terrain.HasRoom(x,z,y,p.Height)) return false; }
        else if(!terrain.CanStand(x,z,p.Y,p.Height,out y)) return false;
        Hull candidate=new Hull(p,x,z,y,p.Height,p.BodyYaw,terrain);
        if(!p.Air && p.Low) {
            y=LowGroundHeight(candidate);candidate.Y=y;
            // Floor following never grants extra roof clearance: recheck the
            // complete raised body and rigid panels before committing the move.
            if(!terrain.HasRoom(x,z,y,p.Height))return false;
        }
        if(!HasChassisRoom(candidate)) return false;
        if(p.Air && !HasLandingClearance(p,x,z,y,p.BodyYaw))return false;
        p.X=x; p.Z=z; p.Y=y; return true;
    }
    private void TouchBody(Player p,bool scrape)
    {
        if(tick-p.LastTouch>5) {
            p.ContactSeq++; p.ContactKind=scrape ? "scrape" : "bump";
        }
        p.LastTouch=tick;
    }
    private static double Weight(Player p) { return p.Role==1 ? 1.8 : 1; }

    // The normal component is shared at limited speed; tangential input survives.
    // Compute contact travel at time of impact, so even the first frame of
    // contact cannot kick a previously stationary car forward at driving speed.
    private void Resolve(Player a,Player b,double depth,double nx,double nz,bool firstPass)
    {
        Motion ma=motions[a.Slot], mb=motions[b.Slot];
        double an=(ma.X*nx+ma.Z*nz), bn=(mb.X*nx+mb.Z*nz);
        double closing=Math.Max(0,an-bn);
        double weight=Weight(a)/(Weight(a)+Weight(b));
        double shiftA=depth*(1-weight);
        if(firstPass && closing>1e-8) {
            double time=Math.Min(1,depth/closing);
            double sameDirection=an*bn>0 ? (Math.Abs(an)<Math.Abs(bn) ? an : bn) : 0;
            double drive=(an-sameDirection)*weight+(bn-sameDirection)*(1-weight);
            double maxSpeed=RunSpeed/Hz*Math.Sqrt(nx*nx*terrain.MetresX*terrain.MetresX+nz*nz*terrain.MetresZ*terrain.MetresZ);
            double common=sameDirection+Clamp(drive*.36,-maxSpeed*PushFraction,maxSpeed*PushFraction);
            shiftA=Clamp((an-common)*time,0,depth);
        }
        double beforeX=a.X,beforeZ=a.Z;
        Shift(a,-nx*shiftA,-nz*shiftA);
        double left=depth-((beforeX-a.X)*terrain.MetresX*nx+(beforeZ-a.Z)*terrain.MetresZ*nz);
        beforeX=b.X; beforeZ=b.Z;
        Shift(b,nx*left,nz*left);
        left-=((b.X-beforeX)*terrain.MetresX*nx+(b.Z-beforeZ)*terrain.MetresZ*nz);
        if(left>ContactSlop) Shift(a,-nx*left,-nz*left);
        if(firstPass) {
            double tangent=Math.Abs((ma.X-mb.X)*nz-(ma.Z-mb.Z)*nx);
            TouchBody(a,tangent>closing); TouchBody(b,tangent>closing);
        }
    }
    private void FinishGroup(int group)
    {
        double fraction=1;
        foreach(Player p in players) {
            if((group&(1<<p.Slot))==0) continue;
            Motion m=motions[p.Slot];
            // Multiple simultaneous pushers cannot add their speed limits.
            if(m.WantedX!=0 || m.WantedZ!=0) continue;
            double dx=p.X-m.InitialX, dz=p.Z-m.InitialZ, travel=Math.Sqrt(dx*dx+dz*dz);
            if(travel>RunSpeed/Hz*PushFraction) fraction=Math.Min(fraction,RunSpeed/Hz*PushFraction/travel);
        }
        if(fraction<1) foreach(Player p in players) {
            if((group&(1<<p.Slot))==0) continue;
            Motion m=motions[p.Slot];
            p.X=m.InitialX+(p.X-m.InitialX)*fraction;
            p.Z=m.InitialZ+(p.Z-m.InitialZ)*fraction;
            if(!p.Air) p.Y=terrain.Landing(p.X,p.Z,Math.Max(m.InitialY,p.Y)+.07);
        }
        bool valid=true;
        for(int i=0;i<players.Length && valid;i++) {
            if((group&(1<<i))==0) continue;
            Hull a=Pose(players[i]);
            valid=!double.IsInfinity(a.Y) && (fraction==1 || HasChassisRoom(a));
            for(int j=0;j<players.Length && valid;j++) {
                if(i==j || !motions[j].Active) continue;
                double depth,nx,nz;
                if(Overlap(a,Pose(players[j]),out depth,out nx,out nz) && depth>ContactSlop) valid=false;
            }
        }
        if(valid) return;
        foreach(Player p in players) {
            if((group&(1<<p.Slot))==0) continue;
            Motion m=motions[p.Slot]; p.X=m.InitialX; p.Y=m.InitialY; p.Z=m.InitialZ;
            p.BodyYaw=m.InitialYaw; p.Air=m.InitialAir; p.OnRoof=m.InitialRoof;
            p.Lift=m.InitialLift; p.LandSeq=m.InitialLands;
        }
    }

    private static double Clamp(double x,double lo,double hi) { return Math.Max(lo,Math.Min(hi,x)); }

    private void MoveVehicles()
    {
        foreach(Player p in players) {
            Motion m=new Motion();
            if(p.Token!=null && p.Hp>0) {
                m.Active=true; m.InitialX=p.X; m.InitialZ=p.Z; m.InitialY=p.Y;
                m.InitialYaw=p.BodyYaw; m.InitialLift=p.Lift; m.InitialAir=p.Air;
                m.InitialRoof=p.OnRoof; m.InitialLands=p.LandSeq; m.Linked=1<<p.Slot;
                int f=((p.Keys&1)!=0?1:0)-((p.Keys&2)!=0?1:0);
                int s=((p.Keys&8)!=0?1:0)-((p.Keys&4)!=0?1:0);
                if(f!=0 || s!=0) {
                    double step=RunSpeed/Hz/Math.Sqrt(f*f+s*s);
                    m.WantedX=step*(Math.Cos(p.Yaw)*f-Math.Sin(p.Yaw)*s)*terrain.MetresX;
                    m.WantedZ=step*(Math.Sin(p.Yaw)*f+Math.Cos(p.Yaw)*s)*terrain.MetresZ;
                }
            }
            motions[p.Slot]=m;
        }
        foreach(Player p in players) {
            if(!motions[p.Slot].Active) continue;
            TurnBody(p);
            if(p.Air) Vertical(p);
        }
        foreach(Player p in players) {
            if(!motions[p.Slot].Active) continue;
            Motion m=motions[p.Slot];
            bool x=Shift(p,m.WantedX,0), z=Shift(p,0,m.WantedZ);
            motions[p.Slot].X=(p.X-m.InitialX)*terrain.MetresX;
            motions[p.Slot].Z=(p.Z-m.InitialZ)*terrain.MetresZ;
            if(!x || !z) TouchBody(p,Math.Abs(motions[p.Slot].X)+Math.Abs(motions[p.Slot].Z)>.003);
        }
        // Alternate order for constrained chains. If a completely wedged island
        // cannot converge, roll that island back to its last nonpenetrating pose.
        int joined=0;
        for(int pass=0;pass<16;pass++) {
            bool contact=false;
            for(int i=0;i<players.Length;i++) for(int j=i+1;j<players.Length;j++) {
                int ai=(pass&1)==0?i:players.Length-1-i, bi=(pass&1)==0?j:players.Length-1-j;
                if(!motions[ai].Active || !motions[bi].Active) continue;
                Player a=players[ai], b=players[bi];
                if(Math.Abs((b.X-a.X)*terrain.MetresX)>.84 || Math.Abs((b.Z-a.Z)*terrain.MetresZ)>.84) continue;
                double d,nx,nz;
                if(!Overlap(Pose(a),Pose(b),out d,out nx,out nz) || d<=ContactSlop) continue;
                contact=true; Resolve(a,b,d,nx,nz,pass==0);
                motions[ai].Linked|=1<<bi; motions[bi].Linked|=1<<ai;
                joined|=(1<<ai)|(1<<bi);
            }
            if(!contact) break;
        }
        if(joined==0) return;
        // One pinned pair must never rewind an independent contact elsewhere.
        for(int i=0;i<players.Length;i++) {
            if((joined&(1<<i))==0) continue;
            int group=1<<i, prev;
            do {
                prev=group;
                for(int j=0;j<players.Length;j++) if((group&(1<<j))!=0) group|=motions[j].Linked;
            } while(prev!=group);
            FinishGroup(group);
            joined&=~group;
        }
    }
}
