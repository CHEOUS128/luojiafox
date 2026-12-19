using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;

// Construct only the initial test location/time. Afterwards exercise the real
// room clock, Input/State, real terrain, building triangles and capture rules.
public sealed partial class Game
{
    internal void FPlace(int slot,int zone,int pad){var m=zones[zone].Pads[pad];FPlaceMetres(slot,(m.X-50)*terrain.MetresX,(m.Z-30)*terrain.MetresZ);}
    internal void FPlaceMetres(int slot,double x,double z){var p=players[slot];p.X=50+x/terrain.MetresX;p.Z=30+z/terrain.MetresZ;p.Y=TopSupport(p.X,p.Z);p.Hp=MaxHp(p);p.Weak=p.Air=p.OnRoof=false;p.Keys=0;p.Lift=0;}
    internal void FSetTick(int value){tick=value;foreach(var p in players){p.LastSeen=value/(double)Hz;p.LastInput=p.LastSeen;}}
    internal bool FRoom(int slot){return HasChassisRoom(Pose(players[slot]));}
    internal int FProgress(int slot){return cupFortressProgress[slot];}
    internal int FOwner(int index){return zones[index].Owner;}
    internal double FOpen(int home){return cupRuntime[2+home].OpenAmount;}
    internal double FZ(int slot){return (players[slot].Z-30)*terrain.MetresZ;}
    internal void FDestroyCapturedOutpost(int home,int team){HitCupBuilding(home,new Ball {Team=team,Owner=team,Value=1000});}
}

internal static class CupFortressActivationTest
{
    private static readonly JavaScriptSerializer Json=new JavaScriptSerializer {MaxJsonLength=32*1024*1024};
    private static int checks;
    private static readonly List<object> records=new List<object>();
    private static void Check(bool ok,string label){checks++;if(!ok)throw new Exception(label);}
    private static Dictionary<string,object> Dict(object x){return (Dictionary<string,object>)x;}
    private sealed class Room
    {
        internal readonly Game G;internal readonly string[] Tokens;private int elapsed,sequence;
        internal Room(string mesh,int seats=4){G=new Game("outpost",()=>elapsed/60.0,new ArenaTerrain(mesh),seats);Tokens=new string[seats];for(int i=0;i<seats;i++)Tokens[i]=G.Join(i<2?3:4,i%2);}
        internal void Time(int ticks){elapsed=ticks;G.FSetTick(ticks);}
        internal void Step(int ticks){for(int i=0;i<ticks;i++){elapsed++;foreach(string token in Tokens)G.State(token);}}
        internal void Drive(int slot,int keys,double yaw,bool jump=false){G.Input(Tokens[slot],++sequence,keys,yaw,false,jump);}
        internal Dictionary<string,object> State(){return Dict(Json.DeserializeObject(Json.Serialize(G.State(Tokens[0]))));}
        internal Dictionary<string,object> Objective(){return Dict(State()["cupObjective"]);}
        internal void Save(string name){records.Add(new {scenario=name,state=State()});}
    }
    private static void TeamKeepsOutpost(string mesh)
    {
        var r=new Room(mesh);r.Time(179*60);r.G.FPlace(2,1,0);r.Step(300);
        Check(r.G.FOwner(1)==0,"teammate captures enemy outpost by real 5s clock");
        r.G.FPlace(0,3,0);Check((string)r.Objective()["pointName"]=="基地","base gain point has specific base name");
        r.G.FPlace(0,3,1);Check(r.G.FRoom(0),"real fortress centre is a free vehicle pose");
        Check((string)r.Objective()["pointName"]=="堡垒","fortress distinguished from shared base territory");
        Check((string)r.Objective()["status"]=="activating","eligible fortress starts activation");
        r.Step(599);Check(r.G.FOpen(1)==0&&r.G.FProgress(0)==599,"less than ten seconds remains closed");
        r.Save("teammate-retains-outpost-counting");
        r.Step(1);Check((string)r.Objective()["status"]=="opening","ten-second boundary triggers animation");
        r.Step(60);Check(r.G.FOpen(1)==1,"normal room-clock fortress path completely opens armor");r.Save("teammate-retains-outpost-opens-base");
    }
    private static void SoloTemporaryLoss(string mesh)
    {
        var r=new Room(mesh,2);r.Time(181*60);r.G.FPlace(0,1,0);r.Step(300);Check(r.G.FOwner(1)==0,"solo gets temporary enemy outpost");
        r.G.FPlace(0,3,1);r.Step(600);
        Check(r.G.FOwner(1)==1&&r.G.FOpen(1)==0,"abandoned temporary outpost returns so solo cannot finish fortress");
        Check((string)r.Objective()["status"]=="need_enemy_outpost","HUD explains lost prerequisite");r.Save("solo-temporary-outpost-expires");
        var captured=new Room(mesh,2);captured.Time(181*60);captured.G.FPlace(0,1,0);captured.Step(300);
        captured.G.FDestroyCapturedOutpost(1,0);captured.G.FPlace(0,3,1);captured.Step(660);
        Check(captured.G.FOwner(1)==0&&captured.G.FOpen(1)==1,"constructed destroy/rebuild event makes solo outpost ownership persistent");captured.Save("solo-after-explicit-destroy-rebuild-event");
    }
    private static void ConditionsAndApproach(string mesh)
    {
        var before=new Room(mesh,2);before.Time(179*60);before.G.FPlace(0,3,1);
        Check((string)before.Objective()["status"]=="before_three_minutes","before 180s HUD gives countdown");
        before.Save("before-three-minutes");
        before.Step(60);Check((string)before.Objective()["status"]=="need_enemy_outpost","180s alone does not skip outpost requirement");
        var r=new Room(mesh);r.Time(181*60);r.G.FPlace(2,1,0);r.Step(300);r.G.FPlaceMetres(0,7.41,-1.65);
        Check(r.G.FRoom(0),"approach pose beside real fortress is clear");
        r.Drive(0,1,Math.PI/2,true);r.Step(24);r.Drive(0,1,Math.PI/2);r.Step(12);r.Drive(0,0,Math.PI/2);r.Step(40);
        Check(r.G.FZ(0)>-1.05&&r.G.FZ(0)<1.05,"ordinary movement and jump reach actual fortress footprint");
        Check((bool)r.Objective()["atEnemyFortress"],"landed vehicle reads correct fortress area");r.Save("ordinary-input-approach-and-land");
    }
    private static int Main(string[] args)
    {
        Console.OutputEncoding=new UTF8Encoding(false);
        try{
            if(args.Length<1)throw new ArgumentException("Pass actual game-cup-static.mesh and optional report output directory.");
            TeamKeepsOutpost(args[0]);SoloTemporaryLoss(args[0]);ConditionsAndApproach(args[0]);
            if(args.Length>1){Directory.CreateDirectory(args[1]);File.WriteAllText(Path.Combine(args[1],"fortress-activation-result.json"),Json.Serialize(new {passed=true,checks,
                scope="Actual terrain/building catalog and ordinary Game.Input/State clocks after constructed starting location/time. One ownership test explicitly injects destroy/rebuild rule event, not a projectile hit.",
                newProjectileEmissions=0,algorithmWorkerStarted=false,records}),new UTF8Encoding(false));}
            Console.WriteLine("PASS "+checks+" actual-terrain fortress activation checks; no new projectiles or aim-worker execution.");return 0;
        }catch(Exception e){Console.WriteLine("FAIL "+e.Message+"\n"+e.StackTrace);return 1;}
    }
}
