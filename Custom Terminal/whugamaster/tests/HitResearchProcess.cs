using System;
using System.IO;
using System.Collections.Generic;
using System.Text;
using System.Web.Script.Serialization;

// Test-only driver. Target truth is exported exclusively to the observation
// fixture/scorer; the production worker only receives projected four corners.
public sealed partial class Game
{
    private string benchmarkMotion;
    private Random benchmarkRandom;
    private int benchmarkDirection=1,benchmarkNextReverse;
    private double benchmarkDistance;
    private string benchmarkShooterMotion="stationary";
    private double benchmarkDriverYaw;
    private int benchmarkShooterDirection=1;
    private bool benchmarkInheritMotion;
    private double benchmarkVx,benchmarkVz;
    internal void BenchmarkConfigure(double distance,int targetRole,string motion,int seed,string shooterMotion="stationary",bool inheritMotion=false)
    {
        benchmarkDistance=distance;benchmarkMotion=motion;benchmarkRandom=new Random(seed);
        benchmarkShooterMotion=shooterMotion;benchmarkShooterDirection=seed%2==0?1:-1;
        benchmarkInheritMotion=inheritMotion;benchmarkVx=benchmarkVz=0;
        benchmarkDirection=seed%2==0?1:-1;benchmarkNextReverse=benchmarkRandom.Next(15,91);
        foreach(Player p in players) {
            p.X=50+(p.Slot==0?0:distance)/terrain.MetresX;p.Z=30;p.Y=0;
            p.Yaw=p.BodyYaw=p.Slot==0?0:Math.PI;p.Pitch=5*Math.PI/180;
            p.Hp=100000000;p.Ammo=100000000;p.ProtectionUntil=0;
            p.Low=p.Air=p.Spinning=p.Realigning=p.HeatLocked=false;p.Keys=0;p.Lift=0;
        }
        players[1].Role=targetRole;phase="playing";
        if(motion!="stationary"&&motion!="spin"&&motion!="variable-spin") players[1].Z=30+(benchmarkRandom.NextDouble()*2.4-1.2)/terrain.MetresZ;
        if(motion=="spin"||motion=="variable-spin")players[1].BodyYaw=benchmarkRandom.NextDouble()*Math.PI*2-Math.PI;
    }
    internal void BenchmarkAdvance(double yaw,double opticalPitch,bool fire,object diagnostic)
    {
        Player shooter=players[0],target=players[1];
        phase="playing"; // The fixture owns an unlimited duration/HP practice round.
        shooter.Yaw=yaw;shooter.Pitch=opticalPitch+5*Math.PI/180;
        shooter.Keys=0;shooter.FireHeld=fire;shooter.FireTap=false;
        double sx=(shooter.X-50)*terrain.MetresX,sz=(shooter.Z-30)*terrain.MetresZ;
        if(benchmarkShooterMotion=="lateral") {
            if(sz>=1.5)benchmarkShooterDirection=-1;
            if(sz<=-1.5)benchmarkShooterDirection=1;
            benchmarkDriverYaw=benchmarkShooterDirection*Math.PI/2;shooter.Keys=1;
        } else if(benchmarkShooterMotion=="fore-aft") {
            if(sx>=.75)benchmarkShooterDirection=-1;
            if(sx<=-.75)benchmarkShooterDirection=1;
            benchmarkDriverYaw=benchmarkShooterDirection>0?0:Math.PI;shooter.Keys=1;
        } else if(benchmarkShooterMotion=="diagonal") {
            if(sz>=1.2)benchmarkShooterDirection=-1;
            if(sz<=-1.2)benchmarkShooterDirection=1;
            benchmarkDriverYaw=benchmarkShooterDirection>0?Math.PI/4:-3*Math.PI/4;shooter.Keys=1;
        }
        foreach(Player p in players)p.LastInput=(tick+1)/(double)Hz;
        double offset=(target.Z-30)*terrain.MetresZ;
        if(offset>=1.5)benchmarkDirection=-1;
        if(offset<=-1.5)benchmarkDirection=1;
        if(benchmarkMotion=="random-reversal" && tick>=benchmarkNextReverse) {
            benchmarkDirection=-benchmarkDirection;benchmarkNextReverse=tick+benchmarkRandom.Next(15,91);
        }
        bool moving=benchmarkMotion=="fullspeed-reversal" || benchmarkMotion=="random-reversal" || benchmarkMotion=="moving-jump";
        target.Yaw=Math.PI;target.Keys=moving?(benchmarkDirection>0?4:8):0;
        target.Spinning=benchmarkMotion=="spin";
        // Test-only exogenous body rotation. Its state never enters the worker.
        // Four periods exercise acceleration, stop and reverse, including
        // intermediate rates; normal spin/Game collision rules are unchanged.
        if(benchmarkMotion=="variable-spin") {
            double phaseTime=(tick%480)/(double)Hz;
            double omega=phaseTime<2?Math.PI*2/3*phaseTime/2:
                phaseTime<3?Math.PI*2/3:phaseTime<4?0:phaseTime<6?-Math.PI*2/3*(phaseTime-4)/2:-Math.PI*2/3;
            target.BodyYaw+=omega/Hz;
            target.Yaw=target.BodyYaw;target.Realigning=false;
        }
        if(benchmarkMotion=="moving-jump" && !target.Air && tick%103==0 && (target.Role==1||target.Role==3)) {
            target.Air=true;target.Lift=2.28;
        }
        ShotDiagnostic=diagnostic;
        Step();
    }
    // Test-only scripted driver. Production MoveVehicles still owns speed,
    // collision and vertical motion. Emission keeps the actual aim axis; only
    // the driver's movement heading is independent of the compared controller.
    private void BenchmarkMoveVehicles()
    {
        Player shooter=players[0];double opticalYaw=shooter.Yaw;
        double beforeX=shooter.X,beforeZ=shooter.Z;
        if(benchmarkShooterMotion!="stationary")shooter.Yaw=benchmarkDriverYaw;
        try {MoveVehicles();} finally {shooter.Yaw=opticalYaw;}
        benchmarkVx=(shooter.X-beforeX)*terrain.MetresX*Hz;
        benchmarkVz=(shooter.Z-beforeZ)*terrain.MetresZ*Hz;
    }
    internal object BenchmarkSnapshot()
    {
        Player shooter=players[0],target=players[1];
        object sampleBall=balls.Count==0?null:new {velocity=new[]{balls[0].Dx*Hz*terrain.MetresX,balls[0].Vy,balls[0].Dz*Hz*terrain.MetresZ},owner=balls[0].Owner};
        return new {tick,time=tick/(double)Hz,simulation,observer=new {position=new[]{(shooter.X-50)*terrain.MetresX,shooter.Y+shooter.Eye,(shooter.Z-30)*terrain.MetresZ},velocity=new[]{benchmarkVx,0.0,benchmarkVz},yaw=shooter.Yaw,pitch=shooter.Pitch-5*Math.PI/180},
            target=new {position=new[]{(target.X-50)*terrain.MetresX,target.Y,(target.Z-30)*terrain.MetresZ},yaw=target.BodyYaw,role=target.Role,height=target.Height,scale=target.BodyScale},
            motion=benchmarkMotion,shooterMotion=benchmarkShooterMotion,inheritMotion=benchmarkInheritMotion,distance=benchmarkDistance,fullSpeedMetresPerSecond=RunSpeed*terrain.MetresZ,scorerSampleBall=sampleBall};
    }
    internal void BenchmarkShadow(double yaw,double pitch,string layer,object diagnostic,long actualShotId)
    {
        Player p=players[0];double speed=simulation.ForRole(p.Role).speedMetresPerSecond,dt=1.0/Hz;
        var b=new Ball {X=p.X,Y=p.Y+p.Eye,Z=p.Z,Dx=speed*Math.Cos(pitch)*Math.Cos(yaw)*dt/terrain.MetresX,
            Dz=speed*Math.Cos(pitch)*Math.Sin(yaw)*dt/terrain.MetresZ,Vy=speed*Math.Sin(pitch),
            Owner=p.Slot,Team=p.Team,Value=0,TicksLeft=(int)Math.Ceiling(simulation.lifetimeSeconds*Hz)};
        object previous=ShotDiagnostic;ShotDiagnostic=new {layer,actualShotId,basis=diagnostic};
        ApplyShooterMotion(p,b);balls.Add(b);RegisterShot(p,b);ShotDiagnostic=previous;
    }
}

internal static class HitBenchmarkProcess
{
    private static readonly JavaScriptSerializer Json=new JavaScriptSerializer {MaxJsonLength=16000000};
    private static Game game;
    private static readonly List<Game.ShotEvent> events=new List<Game.ShotEvent>();
    private static Dictionary<string,object> Obj(object value) {return (Dictionary<string,object>)value;}
    private static string Text(Dictionary<string,object> o,string key,string fallback) {return o.ContainsKey(key)?Convert.ToString(o[key]):fallback;}
    private static double Number(Dictionary<string,object> o,string key,double fallback) {return o.ContainsKey(key)?Convert.ToDouble(o[key]):fallback;}
    private static string Floor(string root)
    {
        string file=Path.Combine(root,"hit-benchmark-flat.mesh");
        double[][] vertices={new[]{-14.5,0.0,-8.5},new[]{14.5,0.0,-8.5},new[]{14.5,0.0,8.5},new[]{-14.5,0.0,8.5}};
        using(var w=new BinaryWriter(File.Create(file))) {
            w.Write(Encoding.ASCII.GetBytes("RMUF27V1"));w.Write(4);w.Write(6);w.Write(1);w.Write(1);
            foreach(var p in vertices){foreach(double n in p)w.Write((short)Math.Round(n*1024));w.Write((short)0);w.Write(0L);}
            foreach(int n in new[]{0,2,1,0,3,2})w.Write(n);w.Write(0);
        }
        return file;
    }
    private static object Handle(Dictionary<string,object> o)
    {
        if(Text(o,"command","")=="init") {
            string root=Text(o,"directory",AppDomain.CurrentDomain.BaseDirectory);Directory.CreateDirectory(root);
            bool inheritMotion=o.ContainsKey("inheritMotion")&&(bool)o["inheritMotion"];
            game=new Game("duel",()=>0,new ArenaTerrain(Floor(root)),2,GameSimulation.Current.WithShooterMotion(inheritMotion));
            game.Join(3,0);game.Join(3,1);
            game.BenchmarkConfigure(Number(o,"distance",5),(int)Number(o,"role",3),Text(o,"motion","stationary"),(int)Number(o,"seed",1),Text(o,"shooterMotion","stationary"),inheritMotion);
            events.Clear();game.ShotEventSink=e=> {
                events.Add(e);
                if(e.kind!="fired" || e.diagnostic==null)return;
                var d=e.diagnostic as Dictionary<string,object>;
                if(d==null || d.ContainsKey("layer"))return;
                foreach(string name in new[]{"referenceAngle","mpcAngle"}) {
                    object value;if(!d.TryGetValue(name,out value)||value==null)continue;
                    var angle=Obj(value);game.BenchmarkShadow(Number(angle,"yaw",0),Number(angle,"pitch",0),name,d,e.shotId);
                }
            };
        } else if(game==null)throw new InvalidOperationException("init required");
        else if(Text(o,"command","")=="step") {
            int count=(int)Number(o,"ticks",1);if(count<1||count>600)throw new ArgumentOutOfRangeException("ticks");
            for(int i=0;i<count;i++)game.BenchmarkAdvance(Number(o,"yaw",0),Number(o,"pitch",0),o.ContainsKey("fire")&&(bool)o["fire"],o.ContainsKey("diagnostic")?o["diagnostic"]:null);
        }
        var result=new {state=game.BenchmarkSnapshot(),events=events.ToArray()};events.Clear();return result;
    }
    private static int Main()
    {
        Console.InputEncoding=new UTF8Encoding(false);Console.OutputEncoding=new UTF8Encoding(false);
        string line;
        while((line=Console.ReadLine())!=null) {
            try{Console.WriteLine(Json.Serialize(Handle(Obj(Json.DeserializeObject(line)))));}
            catch(Exception e){Console.WriteLine(Json.Serialize(new {error=e.ToString()}));}
        }
        return 0;
    }
}
