using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Web.Script.Serialization;

public sealed partial class Game
{
    // Used by the navigation regression to plan routes with the same chassis
    // envelope. The other car is an obstacle on this test's walking route.
    internal bool WalkableForTest(int slot,double x,double z,double y,double yaw)
    {
        Player p=players[slot];
        Hull h=new Hull(p,x,z,y,p.Height,yaw,terrain);
        return HasChassisRoom(h) && !MeetsCar(p,h);
    }
}

// Replays actual movement inputs through the production room model on a simulated clock.
internal static class GameTest
{
    private const int Columns = 201, Rows = 121;
    private static readonly JavaScriptSerializer Json = new JavaScriptSerializer();
    private static ArenaTerrain terrain;
    private static int ToCell(double x, double z) { return (int)Math.Round(x*2) + Columns*(int)Math.Round(z*2); }
    private static void Check(bool ok, string what) { if (!ok) throw new Exception(what); }

    private sealed class Match
    {
        internal double now;
        internal readonly Game game;
        internal readonly string[] tokens = new string[2];
        internal readonly int[] seq = new int[2];
        internal Match(string mode, int a=3, int b=4)
        {
            game = new Game(mode, () => now, terrain);
            tokens[0] = game.Join(a);
            Check((string)State(0)["phase"] == "waiting", "wait for second seat");
            tokens[1] = game.Join(b);
        }
        internal Dictionary<string, object> State(int slot)
        {
            return (Dictionary<string, object>)Json.DeserializeObject(Json.Serialize(game.State(tokens[slot])));
        }
        internal Dictionary<string, object> Player(int slot)
        {
            return (Dictionary<string, object>)((object[])State(slot)["players"])[slot];
        }
        internal void Step(int slot, int keys, double yaw, bool fire, int ticks, bool jump=false, bool crouch=false, double pitch=0)
        {
            game.Input(tokens[slot], ++seq[slot], keys, yaw, fire, jump, crouch, pitch);
            now += ticks / 60.0;
            game.State(tokens[1-slot]);
        }
        internal void WalkTo(int slot, int destX, int destZ)
        {
            var p = Player(slot);
            double sx = Convert.ToDouble(p["x"]), sz = Convert.ToDouble(p["z"]);
            int start = ToCell(sx, sz), end = ToCell(destX, destZ);
            var route = FindRoute(game,slot,start,end,Convert.ToDouble(p["bodyYaw"]));
            double metres = 0;
            foreach (int next in route)
            {
                int delta = next-start;
                double heading=Convert.ToDouble(p["bodyYaw"]);
                int keys=delta==1 ? 1 : delta==-1 ? 2 : delta>0 ? 8 : 4;
                if(Math.Cos(heading)<0) keys=keys==1?2:keys==2?1:keys==4?8:4;
                Step(slot,keys,heading,false,3);
                metres += Math.Abs(delta) == 1 ? ArenaTerrain.ScaleX*.5 : ArenaTerrain.ScaleZ*.5;
                start=next;
            }
            Step(slot, 0, 0, false, 1);
            p = Player(slot);
            double x = Convert.ToDouble(p["x"]), z = Convert.ToDouble(p["z"]);
            Check(Math.Abs(x-destX)<.24 && Math.Abs(z-destZ)<.24, "route destination: "+x+","+z+" expected "+destX+","+destZ);
            Check(Math.Abs(Convert.ToDouble(p["y"])-terrain.Ground(x,z))<.001, "feet touch mesh");
            Console.WriteLine("slot {0} walked {1} m of path to ({2},{3}), floor={4:F3} m", slot,
                metres.ToString("F1"), destX, destZ, p["y"]);
        }
    }

    // Only in the test: find a route on the actual mesh and walk it using ordinary inputs.
    private static List<int> FindRoute(Game game,int slot,int start,int end,double heading)
    {
        int[] from = new int[Columns*Rows];
        for(int i=0;i<from.Length;i++) from[i]=-1;
        var queue=new Queue<int>(); queue.Enqueue(start); from[start]=start;
        int[] steps={1,-1,Columns,-Columns};
        while(queue.Count>0 && from[end]<0)
        {
            int a=queue.Dequeue();
            foreach(int step in steps)
            {
                int b=a+step;
                if(b<0||b>=from.Length||Math.Abs(b%Columns-a%Columns)>1||from[b]>=0) continue;
                double x=a%Columns*.5,z=a/Columns*.5,dx=(b%Columns-a%Columns)*.5,dz=(b/Columns-a/Columns)*.5;
                double y=terrain.Ground(x,z);
                bool ok=true;
                for(int k=1;k<=3;k++)
                {
                    double h;
                    if(!terrain.CanStand(x+dx*k/3,z+dz*k/3,y,out h) ||
                        !game.WalkableForTest(slot,x+dx*k/3,z+dz*k/3,h,heading)) {ok=false;break;}
                    y=h;
                }
                if(ok){from[b]=a;queue.Enqueue(b);}
            }
        }
        Check(from[end]>=0, "no walkable route on mesh");
        var route=new List<int>();
        for(int n=end;n!=start;n=from[n]) route.Add(n);
        route.Reverse();
        return route;
    }

    private static int Score(Match m, int team)
    {
        return Convert.ToInt32(((object[])m.State(0)["scores"])[team]);
    }

    public static void Main(string[] args)
    {
        string mesh = args.Length == 1 ? args[0] : @"..\luojiamaster\程序\arena\light.mesh";
        var watch=Stopwatch.StartNew();
        terrain=new ArenaTerrain(mesh);
        Console.WriteLine("RMUF27V1 collision built in {0} ms", watch.ElapsedMilliseconds);
        Check(Math.Abs(terrain.Ground(50,30)-2.8024)<.01,"center structure");
        double y;
        Check(!terrain.CanStand(50,30,.3,out y), "cannot walk through central structure");
        Check(!terrain.ClearBall(50,30,2.8), "central structure blocks glowing ball");
        Check(Math.Abs(terrain.Ground(50,39)-.215)<.09,"ring platform");
        CheckDuel();
        CheckDirectMovement();
        CheckCoop();
        CheckSharedRound();
        CheckRoles();
        CheckSharedPitch();
        foreach (string mode in new[]{"duel","coop","outpost"}) {
            foreach (int role in new[]{1,3}) CheckJump(mode,role);
            foreach (int role in new[]{4,7}) CheckTunnel(mode,role);
        }
        CheckOverhead();
        Console.WriteLine("PASS: original match regression + four roles, ledge jump, real tunnel, head clearance and round reset");
    }

    private static void CheckRoles()
    {
        var m=new Match("duel",1,1);
        Check((int)m.Player(1)["role"]==1, "same role on opposing teams");
        m.game.Leave(m.tokens[1]);
        var game=new Game("coop", () => 0, terrain);
        game.Join(7);
        bool refused=false;
        try{game.Join(7);}catch(InvalidOperationException){refused=true;}
        Check(refused, "duplicate role on same team");
        bool invalid=false;
        try{game.Join(6);}catch(ArgumentException){invalid=true;}
        Check(invalid,"unknown role");
        game.Join(4);
    }

    private static void CheckSharedPitch()
    {
        var m = new Match("coop",3,4);
        double max = 75 * Math.PI / 180;
        double foot = Convert.ToDouble(m.Player(0)["y"]);
        foreach (double input in new[]{.42, -.31, 3.0, -3.0})
        {
            m.game.Input(m.tokens[0], ++m.seq[0], 0, 0, false, false, false, input);
            m.game.Input(m.tokens[0], m.seq[0]-1, 0, 0, false, false, false, 0);
            double expected = Math.Max(-max, Math.Min(max,input));
            foreach (int viewer in new[]{0,1}) {
                var peer = (Dictionary<string,object>)((object[])m.State(viewer)["players"])[0];
                Check(Math.Abs(Convert.ToDouble(peer["pitch"])-expected)<1e-9,"camera pitch seen by both players");
                Check(Math.Abs(Convert.ToDouble(peer["y"])-foot)<1e-9,"camera pitch leaves feet still");
            }
            Check(Convert.ToDouble(m.Player(1)["pitch"])==0,"independent cameras");
        }
        foreach(double invalid in new[]{double.NaN, double.PositiveInfinity, double.NegativeInfinity}) {
            bool rejected=false;
            try {m.game.Input(m.tokens[0], ++m.seq[0], 0, 0, false, false, false, invalid);}
            catch(ArgumentException) {rejected=true;}
            Check(rejected,"reject invalid camera pitch");
        }
        m.game.Leave(m.tokens[1]);
        Check(Convert.ToDouble(m.Player(0)["pitch"])==0,"reset menu camera");
    }

    private static void CheckJump(string mode,int role)
    {
        var m=new Match(mode,role,7);
        m.WalkTo(0,31,30);
        m.Step(0,0,0,false,1,false,true);
        Check((string)m.Player(0)["stance"]=="standing","jump role cannot toggle low");
        m.Step(0,1,0,false,20);
        var start=m.Player(0);
        double baseY=Convert.ToDouble(start["y"]), peak=baseY;
        Check(Convert.ToDouble(start["x"])<33 && baseY<.01,"walk reaches low platform edge");
        for (int i=0;i<36;i++) {
            m.Step(0,1,0,false,1,i==0);
            peak=Math.Max(peak,Convert.ToDouble(m.Player(0)["y"]));
        }
        var p=m.Player(0);
        double deck=terrain.Ground(34,30);
        Check(peak-baseY>.22 && peak-baseY<.26,"low jump apex");
        Check((string)p["stance"]=="standing" && Convert.ToDouble(p["x"])>33 &&
            Math.Abs(Convert.ToDouble(p["y"])-deck)<.005 && peak-deck<.06,"land just over 20 cm ledge");
        Console.WriteLine("{0} role {1}, rise {2:F3} m, landing {3:F3} m",mode,role,peak-baseY,p["y"]);
    }

    private static void CheckOverhead()
    {
        var m=new Match("duel",3,7);
        // This historical centre-deck placement fits the old central probes but
        // overlaps the complete chassis/armor footprint. It must not be allowed
        // to rise through the mesh. ContactTest separately covers a valid initial
        // pose jumping into a low roof and returning to the floor.
        double x=49,z=30,ground=terrain.Landing(x,z,.15);
        var flags=System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic|System.Reflection.BindingFlags.Public;
        var player=((Array)typeof(Game).GetField("players",flags).GetValue(m.game)).GetValue(0);
        player.GetType().GetField("X",flags).SetValue(player,x);
        player.GetType().GetField("Z",flags).SetValue(player,z);
        player.GetType().GetField("Y",flags).SetValue(player,ground);
        Check(!m.game.WalkableForTest(0,x,z,ground,0),"full silhouette must detect the centre-deck overlap");
        double initial=Convert.ToDouble(m.Player(0)["y"]), highest=initial;
        for(int i=0;i<100;i++)
        {
            m.Step(0,0,0,false,1,i==0);
            highest=Math.Max(highest,Convert.ToDouble(m.Player(0)["y"]));
        }
        Check(Math.Abs(highest-initial)<.001,"overlapping avatar rose through the overhead mesh");
        Check(Math.Abs(initial-Convert.ToDouble(m.Player(0)["y"]))<.01,"land after overhead contact");
        Console.WriteLine("full-footprint centre-deck overlap refused upward motion (+{0:F3} m)",highest-initial);
    }

    private static void CheckTunnel(string mode,int role)
    {
        var m=new Match(mode,role,1);
        m.WalkTo(0,44,8);
        m.Step(0,0,0,false,4,true);
        Check((string)m.Player(0)["stance"]=="standing","low role cannot jump");
        m.Step(0,1,0,false,24);
        double before=Convert.ToDouble(m.Player(0)["x"]);
        Check(before>=44.9 && before<45.8,"standing avatar blocked at tunnel entrance");
        m.Step(0,1,0,false,10,false,true);
        var p=m.Player(0);
        Check((string)p["stance"]=="low" && Convert.ToDouble(p["x"])>46.4, "pass below real roof");
        m.Step(0,0,0,false,1,false,true);
        p=m.Player(0);
        Check((bool)p["blockedStand"] && (string)p["stance"]=="low", "stand blocked by overhead mesh");
        m.Step(0,1,0,false,16);
        m.Step(0,0,0,false,1,false,true);
        p=m.Player(0);
        Check((string)p["stance"]=="standing" && !(bool)p["blockedStand"], "stand at other end");
        Console.WriteLine("{0} role {1} stood at x={2:F2}, passed crouched and stood up at x={3:F2}", mode,role,before,p["x"]);
        m.Step(0,0,0,false,1,false,true);
        m.game.Leave(m.tokens[1]);
        Check((string)m.Player(0)["stance"]=="standing", "clear posture when leaving round");
    }

    private static void CheckDirectMovement()
    {
        var m = new Match("duel");
        for (int i=0;i<14;i++)
        {
            m.game.Input(m.tokens[0], ++m.seq[0], 1, 0, false);
            m.game.Input(m.tokens[0], m.seq[0]-1, 0, Math.PI, false);
            m.now+=.1;
        }
        // The retaining wall bordering the raised platform stops a direct walk along +X.
        double atWall = Convert.ToDouble(m.Player(0)["x"]);
        Check(atWall>30 && atWall<34, "walk stops at actual platform wall: "+atWall);
        for (int i=0;i<5;i++) m.Step(0,1,0,false,6);
        Check(Math.Abs(Convert.ToDouble(m.Player(0)["x"])-atWall)<.01, "cannot pass through retaining wall");
        m.Step(0,2,0,false,90);
        Check(atWall-Convert.ToDouble(m.Player(0)["x"]) <5.1, "stale input released");
    }

    private static void CheckDuel()
    {
        var m = new Match("duel");
        bool full=false;
        try{m.game.Join();}catch(InvalidOperationException){full=true;}
        Check(full,"full room");
        m.WalkTo(0,50,39);
        m.Step(0,0,0,false,90);
        Check(Score(m,0)>=1 && Score(m,1)==0,"solo capture");
        m.WalkTo(1,52,39);
        int before=Score(m,0);
        m.Step(0,0,0,false,120);
        Check(Score(m,0)==before,"contested ring");
        m.game.Input(m.tokens[1], ++m.seq[1], 0, Math.PI, false, false, false, -.5);
        for(int i=0;i<12;i++) m.Step(0,0,0,true,6,pitch:-.39);
        Check((int)m.Player(1)["hp"]==0,"four hits near ring");
        m.Step(0,0,0,false,190);
        Check((int)m.Player(1)["hp"]==100,"respawn");
        Check(Convert.ToDouble(m.Player(1)["pitch"])==0,"reset respawn camera");
        m.game.Leave(m.tokens[0]);
        Check((string)m.State(1)["phase"]=="waiting","reset on leave");
        m.tokens[0]=m.game.Join();
        Check((int)m.State(1)["round"]==2,"new round on join");
        m.now+=11;
        m.State(1);
        m.now+=10;
        Check((string)m.State(1)["phase"]=="waiting","20s expiry");
        bool denied=false;
        try{m.State(0);}catch(UnauthorizedAccessException){denied=true;}
        Check(denied,"expired token");
    }

    private static void CheckCoop()
    {
        var m=new Match("coop");
        m.WalkTo(0,50,39);
        m.WalkTo(1,52,39);
        int before=Score(m,0);
        m.Step(0,0,0,false,120);
        Check(Score(m,0)==before+4,"two players contribute");
        while((string)m.State(0)["phase"]=="playing") m.Step(0,0,0,false,300);
        Check((string)m.State(1)["result"]=="合作成功" && Score(m,0)==60,"coop goal");
    }

    private static void CheckSharedRound()
    {
        var m=new Match("duel");
        for(int i=0;i<24;i++) m.Step(0,0,0,false,600);
        var state=m.State(1);
        Check((string)state["phase"]=="ended" && (int)state["remaining"]==0,"four minute finish");
        Check((string)state["result"]=="平局","tie");
        m.game.Restart(m.tokens[1]);
        Check((int)m.State(0)["round"]==2 && (int)m.State(1)["remaining"]==240,"restart");
    }
}
