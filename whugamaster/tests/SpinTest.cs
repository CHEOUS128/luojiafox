using System;
using System.Linq;
using System.Reflection;

internal static class SpinTest
{
    const BindingFlags Fields=BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.Public;
    static int checks;
    static void Check(bool ok,string message) { if(!ok) throw new Exception(message); checks++; }
    static double Arc(double a,double b) { return Math.IEEERemainder(a-b,2*Math.PI); }

    sealed class Room
    {
        readonly ArenaTerrain terrain;
        readonly Game game;
        readonly string[] tokens;
        readonly Array players;
        int seq;
        double now;
        internal Room(ArenaTerrain t, int a, int b)
        {
            terrain=t;
            game=new Game("coop",()=>now,t);
            tokens=new[]{game.Join(a),game.Join(b)};
            players=(Array)typeof(Game).GetField("players",Fields).GetValue(game);
            Place(0,20,7);
            Place(1,23,12);
        }
        internal T Read<T>(int i,string name) {
            object p=players.GetValue(i);return (T)p.GetType().GetField(name,Fields).GetValue(p);
        }
        void Set(int i,string name,object value) {
            object p=players.GetValue(i);p.GetType().GetField(name,Fields).SetValue(p,value);
        }
        internal void Place(int i,double x,double z) {
            Set(i,"X",x);Set(i,"Z",z);Set(i,"Y",terrain.Ground(x,z));Set(i,"BodyYaw",0.0);
        }
        internal void Order(int n,bool on,int life=-1,int round=1) {
            game.Input(tokens[0],++seq,0,0,false,false,false,0,n,on,round,life<0?Read<int>(0,"LifeId"):life);
        }
        internal void Tick(int keys=0,bool jump=false,bool low=false,double look=0,int otherKeys=0,double otherLook=0) {
            game.Input(tokens[0],++seq,keys,look,false,jump,low,.16);
            game.Input(tokens[1],seq,otherKeys,otherLook,false);
            now+=1.0/60;
            game.State(tokens[1]);
        }
        internal object FromPartner() {
            var snapshot=game.State(tokens[1]);var array=(Array)snapshot.GetType().GetProperty("players").GetValue(snapshot,null);
            return array.GetValue(0);
        }
        internal void Defeat() {
            Type ballType=typeof(Game).GetNestedType("Ball",BindingFlags.NonPublic);
            object ball=Activator.CreateInstance(ballType,true);
            ballType.GetField("Value",Fields).SetValue(ball,1000);
            typeof(Game).GetMethod("ApplyHit",Fields).Invoke(game,new[]{players.GetValue(0),ball,"front"});
        }
        internal void Restart() {game.Leave(tokens[1]);tokens[1]=game.Join();}
    }

    static void ThreeSeconds(ArenaTerrain t,int role)
    {
        var r=new Room(t,role,role==3?1:3);
        double x=r.Read<double>(0,"X"),z=r.Read<double>(0,"Z"),angle=0;
        r.Order(1,true);
        for(int i=0;i<180;i++) {
            double before=r.Read<double>(0,"BodyYaw");
            r.Tick(9,true,true,.25);
            angle+=Arc(r.Read<double>(0,"BodyYaw"),before);
        }
        Check(Math.Abs(angle-2*Math.PI)<1e-8,"not one revolution");
        Check(Math.Abs(r.Read<double>(0,"X")-x)+Math.Abs(r.Read<double>(0,"Z")-z)<1e-8,"WASD moved a spinning car");
        Check(!r.Read<bool>(0,"Air")&&!r.Read<bool>(0,"Low"),"posture changed");
        Check(r.Read<double>(0,"Yaw")==.25 && r.Read<double>(0,"Pitch")==.16,"camera rotated with body");
        var otherView=r.FromPartner();
        Check((bool)otherView.GetType().GetProperty("spinning").GetValue(otherView,null),"missing peer flag");
        Check(Math.Abs((double)otherView.GetType().GetProperty("bodyYaw").GetValue(otherView,null)-r.Read<double>(0,"BodyYaw"))<1e-8,"wrong peer heading");
        r.Order(2,false);r.Order(1,true);r.Tick();
        Check(!r.Read<bool>(0,"Spinning"),"duplicate re-enabled");
        r.Tick(1);Check(r.Read<double>(0,"X")>x,"cannot drive after exit");
        r.Order(3,true);for(int i=0;i<90;i++)r.Tick();
        double beforeExit=r.Read<double>(0,"BodyYaw");r.Order(4,false);r.Tick();
        Check(Math.Abs(Arc(beforeExit,r.Read<double>(0,"BodyYaw")))<=Math.PI/60+.0001,"body snapped to camera on exit");
        for(int i=0;i<60;i++)r.Tick();Check(Math.Abs(r.Read<double>(0,"BodyYaw"))<.0001,"body failed to realign");
        Console.WriteLine("role {0}: 360 degrees / 3 seconds (120 degrees/s); own camera independent, partner view matched",role);
    }

    static void Lifecycle(ArenaTerrain t)
    {
        var r=new Room(t,4,3);
        r.Tick(0,false,true);r.Order(1,true);Check(!r.Read<bool>(0,"Spinning"),"entered while low");
        r.Tick(0,false,true);r.Order(2,true);Check(r.Read<bool>(0,"Spinning"),"cannot spin after standing");
        int life=r.Read<int>(0,"LifeId");
        r.Defeat();Check(!r.Read<bool>(0,"Spinning"),"spinning while dead");
        for(int i=0;i<181;i++)r.Tick();
        Check(r.Read<int>(0,"LifeId")>life && !r.Read<bool>(0,"Spinning"),"revive kept mode");
        r.Order(3,true,life);Check(!r.Read<bool>(0,"Spinning"),"late command crossed revive");
        r.Order(3,true);r.Restart();Check(!r.Read<bool>(0,"Spinning"),"new round kept mode");
        r.Order(9,true,-1,1);Check(!r.Read<bool>(0,"Spinning"),"late command crossed round");
        r=new Room(t,1,3);r.Tick(0,true);r.Order(1,true);
        Check(!r.Read<bool>(0,"Spinning"),"entered in air");
    }

    static void BlockedAndPushed(ArenaTerrain t)
    {
        var r=new Room(t,3,1);
        double x=20,z=7;
        double separation=(ArcadeBody.HalfLength(1)+ArcadeBody.HalfLength(3)+2*ArcadeBody.PlateExtent)*ArenaTerrain.BodyScale+.002;
        r.Place(1,x+separation/t.MetresX,z);
        r.Order(1,true);
        for(int i=0;i<90;i++)r.Tick();
        Check(Math.Abs(r.Read<double>(0,"BodyYaw"))<.1,"car rotated through its neighbour");
        Check(Math.Abs(r.Read<double>(0,"X")-x)<1e-8,"blocked turn translated own chassis");
        for(int i=0;i<35;i++)r.Tick(0,false,false,0,2);
        Check(r.Read<double>(0,"X")<x-.05,"spinning car immune to pushes");
        Check(r.Read<bool>(0,"Spinning"),"being pushed disabled mode");
    }
    static void Wall(ArenaTerrain league)
    {
        // Drive to the 40 cm guard on the tall side of the league highland.
        var r=new Room(league,3,1);r.Place(0,43,20);
        for(int i=0;i<55;i++)r.Tick(2);
        double x=r.Read<double>(0,"X"),y=r.Read<double>(0,"Y");
        Check(x>37.5 && x<42 && league.Ground(37.5,20)-y>.37,"league wall fixture");
        r.Order(1,true);
        for(int i=0;i<60;i++)r.Tick();
        double stopped=r.Read<double>(0,"BodyYaw");
        for(int i=0;i<120;i++)r.Tick();
        Check(Math.Abs(Arc(r.Read<double>(0,"BodyYaw"),stopped))<.00001 && Math.Abs(stopped)<1,"spun through highland guard");
        Check(Math.Abs(x-r.Read<double>(0,"X"))<.00001 && Math.Abs(y-r.Read<double>(0,"Y"))<.00001,"spin moved car up wall");
        Console.WriteLine("league highland guard: chassis stops at {0:F1} degrees without moving its centre",stopped*180/Math.PI);
    }
    public static int Main(string[] args)
    {
        try {
            var t=new ArenaTerrain(args[1]);
            foreach(int role in new[]{1,3,4,7})ThreeSeconds(t,role);
            Lifecycle(t);BlockedAndPushed(t);Wall(new ArenaTerrain(args[0],true));
            Console.WriteLine("PASS {0} spin checks: four seats, camera, movement, jump, posture, contact, peer view, lifecycle",checks); return 0;
        } catch(Exception e){Console.WriteLine("FAIL "+e.GetBaseException().Message);return 1;}
    }
}
