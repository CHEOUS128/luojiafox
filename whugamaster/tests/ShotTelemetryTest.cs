using System;
using System.IO;
using System.Text;
using System.Collections.Generic;

public sealed partial class Game
{
    internal static int VerifyShotTelemetry(ArenaTerrain terrain)
    {
        int checks=0;Action<bool,string> check=(ok,label)=>{checks++;if(!ok)throw new Exception(label);};
        var game=new Game("duel",()=>0,terrain);game.Join(3,0);game.Join(3,1);
        Player a=game.players[0],b=game.players[1];
        a.X=50;a.Z=30;a.Y=.2;a.Air=true;a.Lift=3;a.Pitch=5*Math.PI/180;a.Yaw=a.BodyYaw=0;
        b.X=50+5/terrain.MetresX;b.Z=30;b.Y=0;b.Yaw=b.BodyYaw=Math.PI;
        a.FireHeld=true;a.LastInput=b.LastInput=0;
        var source=new Dictionary<string,object>{{"value",.2}};
        var events=new List<ShotEvent>();game.ShotEventSink=e=>events.Add(e);game.ShotDiagnostic=source;
        game.Step();
        check(events.Count==1&&events[0].kind=="fired","one actual emission produces one fired event");
        check(events[0].time==0,"birth timestamp denotes interval start");
        check(Math.Abs(game.balls[0].Y-(.2+a.Eye-.5*game.simulation.gravity/3600))<1e-12,"birth uses interval-start camera before jumping body moves");
        check(Math.Abs(game.balls[0].X-(50+22.0/60/terrain.MetresX))<1e-12,"first interval advances projectile once");
        check(a.Y>.2,"shooter advances over the same interval");
        source["value"]=.9;
        check(Math.Abs(Convert.ToDouble(((Dictionary<string,object>)events[0].diagnostic)["value"])-.2)<1e-12,"emission quality metadata is frozen");
        a.FireHeld=false;a.FireTap=false;a.Air=false;a.Y=0;
        for(int i=0;i<190;i++){a.LastInput=b.LastInput=(game.tick+1)/60.0;game.Step();}
        check(events.FindAll(e=>e.kind=="resolved").Count==1,"each actual shot resolves exactly once");
        check(events[1].shotId==events[0].shotId,"resolution retains emission identity");

        b.X=50;b.Y=0;b.Z=30+.3/terrain.MetresZ;b.Yaw=b.BodyYaw=Math.PI;
        game.shotPoses=new ShotPose[2];
        game.shotPoses[1]=new ShotPose{x=50,y=0,z=30-.3/terrain.MetresZ,yaw=Math.PI,height=b.Height};
        var moving=new Ball {X=50-1/terrain.MetresX,Y=.3007,Z=30,Dx=2/terrain.MetresX,Dy=0,Dz=0};
        double oldFraction,fraction;string oldFace,face;
        bool oldHit=ArcadeBody.Trace(b.Role,b.Height,b.BodyScale,b.BodyYaw,-1/b.BodyScale,.3007,-.3/b.BodyScale,
            1/b.BodyScale,.3007,-.3/b.BodyScale,out oldFraction,out oldFace);
        bool hit=game.TraceShotAgainstPlayer(moving,b,out fraction,out face);
        check(!oldHit,"frame-end-only collision misses a crossing target");
        check(hit&&!String.IsNullOrEmpty(face),"relative swept translation hits the crossing front board");
        check(fraction>0&&fraction<1,"moving contact lies inside the same fixed interval");

        b.Z=30;game.CaptureShotPoses();
        for(int i=0;i<101;i++) {
            double z=(i-50)*.005;
            moving=new Ball {X=50-1/terrain.MetresX,Y=.3007,Z=30+z/terrain.MetresZ,Dx=2/terrain.MetresX};
            oldHit=ArcadeBody.Trace(b.Role,b.Height,b.BodyScale,b.BodyYaw,-1/b.BodyScale,.3007,z/b.BodyScale,
                1/b.BodyScale,.3007,z/b.BodyScale,out oldFraction,out oldFace);
            hit=game.TraceShotAgainstPlayer(moving,b,out fraction,out face);
            check(oldHit==hit,"stationary collision boolean is unchanged");
            if(hit)check(Math.Abs(fraction-oldFraction)<1e-12&&face==oldFace,"stationary scoring surface and fraction are unchanged");
        }
        return checks;
    }
}

internal static class ShotTelemetryTest
{
    private static int Main()
    {
        string directory=Path.Combine(Path.GetTempPath(),"whuga-shot-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(directory);
        string file=Path.Combine(directory,"flat.mesh");
        try {
            using(var w=new BinaryWriter(File.Create(file))) {
                w.Write(Encoding.ASCII.GetBytes("RMUF27V1"));w.Write(4);w.Write(6);w.Write(1);w.Write(1);
                foreach(var p in new[]{new[]{-14.5,0.0,-8.5},new[]{14.5,0.0,-8.5},new[]{14.5,0.0,8.5},new[]{-14.5,0.0,8.5}}){foreach(var n in p)w.Write((short)Math.Round(n*1024));w.Write((short)0);w.Write(0L);}
                foreach(var n in new[]{0,2,1,0,3,2})w.Write(n);w.Write(0);
            }
            Console.WriteLine("Shot telemetry and moving collision: "+Game.VerifyShotTelemetry(new ArenaTerrain(file))+" checks passed.");return 0;
        }catch(Exception e){Console.Error.WriteLine(e);return 1;}
        finally{File.Delete(file);Directory.Delete(directory);}
    }
}
