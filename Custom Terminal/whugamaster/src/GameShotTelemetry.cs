using System;
using System.Web.Script.Serialization;

// Internal instrumentation for deterministic match regressions. It is never
// included in room snapshots and never becomes an observation-worker input.
public sealed partial class Game
{
    internal sealed class ShotEvent
    {
        public long shotId;
        public string kind,reason,panel;
        public int tick,owner,role,target;
        // speed is the historical nominal field; muzzleSpeed names its meaning.
        // World velocity and inherited body motion are scorer-only diagnostics.
        public double time,yaw,pitch,speed,muzzleSpeed;
        public double[] initialWorldVelocity,inheritedShooterVelocity;
        public bool isInheritingShooterMotion;
        public bool hit;
        public object diagnostic;
        public string structureId,receiverId;
        public double contactNormalSpeed,contactFraction;
    }
    internal Action<ShotEvent> ShotEventSink;
    internal object ShotDiagnostic;
    private long nextShotId;
    private ShotPose[] shotPoses;
    private struct ShotPose { internal double x,y,z,yaw,height; }

    private void RegisterShot(Player p,Ball b)
    {
        b.ShotId=++nextShotId;b.ShotTick=tick;
        // Freeze the supplied evaluation metadata at emission. A later result
        // must never relabel an in-flight projectile with newer quality data.
        b.ShotDiagnostic=ShotDiagnostic==null?null:new JavaScriptSerializer().DeserializeObject(new JavaScriptSerializer().Serialize(ShotDiagnostic));
        if(ShotEventSink!=null) ShotEventSink(new ShotEvent {shotId=b.ShotId,kind="fired",tick=tick,
            time=(tick-1)/(double)Hz,owner=p.Slot,role=p.Role,target=-1,yaw=p.Yaw,
            pitch=p.Pitch-5*Math.PI/180,speed=simulation.ForRole(p.Role).speedMetresPerSecond,
            muzzleSpeed=simulation.ForRole(p.Role).speedMetresPerSecond,
            initialWorldVelocity=new[]{b.Dx*simulation.tickHz*terrain.MetresX,b.Vy,b.Dz*simulation.tickHz*terrain.MetresZ},
            inheritedShooterVelocity=simulation.inheritShooterMotion?new[]{p.PhysicsVx,p.PhysicsVy,p.PhysicsVz}:new[]{0.0,0.0,0.0},
            isInheritingShooterMotion=simulation.inheritShooterMotion,
            diagnostic=b.ShotDiagnostic});
    }
    private void ResolveShot(Ball b,bool hit,string reason,Player target,string panel)
    {
        if(ShotEventSink!=null) ShotEventSink(new ShotEvent {shotId=b.ShotId,kind="resolved",tick=tick,
            time=tick/(double)Hz,owner=b.Owner,target=target==null?-1:target.Slot,
            hit=hit,reason=reason,panel=panel,diagnostic=b.ShotDiagnostic,
            structureId=b.StructureId,receiverId=b.ReceiverId,contactNormalSpeed=b.ContactNormalSpeed,contactFraction=b.ContactFraction});
    }
    private void CaptureShotPoses()
    {
        if(shotPoses==null || shotPoses.Length!=players.Length)shotPoses=new ShotPose[players.Length];
        foreach(Player p in players)shotPoses[p.Slot]=new ShotPose {x=p.X,y=p.Y,z=p.Z,yaw=p.BodyYaw,height=p.Height};
    }
    private bool TraceShotAgainstPlayer(Ball b,Player p,out double contact,out string panel)
    {
        ShotPose from=shotPoses==null?new ShotPose{x=p.X,y=p.Y,z=p.Z,yaw=p.BodyYaw,height=p.Height}:shotPoses[p.Slot];
        double turn=Math.IEEERemainder(p.BodyYaw-from.yaw,2*Math.PI);
        double change=Math.Abs(turn)*.6*p.BodyScale+Math.Abs(p.Height-from.height);
        int pieces=Math.Max(1,Math.Min(256,(int)Math.Ceiling(change/.001)));
        // Relative translation is exact for each linear fixed step. Turning and
        // height changes are subdivided until the frame's corner motion <=1mm.
        contact=Double.PositiveInfinity;panel="";
        for(int i=0;i<pieces;i++) {
            double a=i/(double)pieces,z=(i+1)/(double)pieces,m=(a+z)*.5;
            double ax=(b.X+b.Dx*a-from.x-(p.X-from.x)*a)*terrain.MetresX/p.BodyScale;
            double az=(b.Z+b.Dz*a-from.z-(p.Z-from.z)*a)*terrain.MetresZ/p.BodyScale;
            double ay=b.Y+b.Dy*a-from.y-(p.Y-from.y)*a;
            double bx=(b.X+b.Dx*z-from.x-(p.X-from.x)*z)*terrain.MetresX/p.BodyScale;
            double bz=(b.Z+b.Dz*z-from.z-(p.Z-from.z)*z)*terrain.MetresZ/p.BodyScale;
            double by=b.Y+b.Dy*z-from.y-(p.Y-from.y)*z;
            double local;string face;
            if(ArcadeBody.Trace(p.Role,from.height+(p.Height-from.height)*m,p.BodyScale,from.yaw+turn*m,
                ax,ay,az,bx,by,bz,out local,out face)) {
                contact=a+(z-a)*local;panel=face;return true;
            }
        }
        return false;
    }
}
