using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

// Rule scenarios use a monotonic test clock. Seed the few exceptional states
// (dead seat, score deficit, specified pad) directly; all ticks, purchases,
// timeouts and public snapshots still go through the ordinary room implementation.
internal static class SeasonTest
{
    private static int checks;
    private static readonly JavaScriptSerializer Json=new JavaScriptSerializer();
    private static void Check(bool ok,string what) {if(!ok) throw new Exception(what); checks++;}
    private static FieldInfo Field(object o,string name) {
        return o.GetType().GetField(name,BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
    }
    private static void Set(object o,string name,object value) {Field(o,name).SetValue(o,value);}
    private static Dictionary<string,object> Dict(object data) {return (Dictionary<string,object>)data;}
    private sealed class Room
    {
        internal readonly Game game;
        internal readonly ArenaTerrain terrain;
        internal readonly string[] tokens;
        internal readonly object[] players;
        internal double now;
        internal Room(string mode,ArenaTerrain arena,int seats,int[] seatRoles=null) {
            terrain=arena;game=new Game(mode,()=>now,arena,seats);
            tokens=new string[seats];
            int[] roles=mode=="league"?new[]{1,3,7}:new[]{1,3,4,7};
            for(int i=0;i<seats;i++) {
                int role=seatRoles==null ? roles[i/2] : seatRoles[i];
                int team=mode=="coop" ? 0 : i%2;
                tokens[i]=game.Join(role,team);
                Check((string)State(i)["phase"]==(i==seats-1?"playing":"waiting"),"seat readiness");
                if(i==0) {
                    bool denied=false;
                    try {game.Join(role,team);}catch(InvalidOperationException){denied=true;}
                    Check(denied,"duplicate seat");
                }
            }
            players=(object[])Field(game,"players").GetValue(game);
        }
        internal Dictionary<string,object> State(int seat=0) {
            return Dict(Json.DeserializeObject(Json.Serialize(game.State(tokens[seat]))));
        }
        internal Dictionary<string,object> Player(int slot) {return Dict(((object[])State()["players"])[slot]);}
        internal void Advance(double seconds) {
            double target=now+seconds;
            while(now+.0000001<target) {
                now=Math.Min(target,now+9);
                foreach(string t in tokens) game.State(t);
            }
        }
        internal void Place(int slot,double x,double z) {
            Set(players[slot],"X",x);Set(players[slot],"Z",z);
            double ground=terrain.Ground(x,z);
            Check(!double.IsInfinity(ground),"test pad floor");
            Set(players[slot],"Y",ground);
        }
        internal object[] Zones {get{return (object[])State()["zones"];}}
        internal int Counter(string key,int team) {return Convert.ToInt32(((object[])State()[key])[team]);}
        internal void MarkDead(int slot,int need) {
            Set(players[slot],"Hp",0);Set(players[slot],"ReviveNeeded",need*60);Set(players[slot],"ReviveProgress",0);
        }
        internal void DealFinalPoint(int slot) {
            Type ballType=typeof(Game).GetNestedType("Ball",BindingFlags.NonPublic);
            object b=Activator.CreateInstance(ballType,true);
            Set(b,"Team",1-(slot%2)); Set(b,"Value",20);
            Set(players[slot],"Hp",1);
            typeof(Game).GetMethod("ApplyHit",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(game,new[]{players[slot],b,"front"});
        }
    }

    // Approach the open side of the red highland, then try its higher east
    // edging from the other side. Only the initial placement is seeded.
    private static void LeagueHighlandJump(ArenaTerrain terrain)
    {
        foreach(int slot in new[]{0,2}) foreach(bool tallSide in new[]{false,true}) {
            Room m=new Room("league",terrain,4);
            double startX=tallSide?41:19, z=20, yaw=tallSide?Math.PI:0;
            double lip=terrain.Ground(tallSide?37.5:24,z);
            m.Place(slot,startX,z);
            int seq=0;
            for(int n=0;n<40;n++){
                m.game.Input(m.tokens[slot],++seq,1,yaw,false);
                m.Advance(1.0/60);
            }
            var initial=m.Player(slot);
            double startY=Convert.ToDouble(initial["y"]), edgeX=Convert.ToDouble(initial["x"]);
            Check(Math.Abs(startX-edgeX)>1 && lip-startY>(tallSide?.37:.19),"walk reaches but cannot climb league lip");
            double peak=startY;
            for(int n=0;n<60;n++) {
                m.game.Input(m.tokens[slot],++seq,1,yaw,false,n==0);
                m.Advance(1.0/60);
                peak=Math.Max(peak,Convert.ToDouble(Field(m.players[slot],"Y").GetValue(m.players[slot])));
            }
            var landed=m.Player(slot);
            double x=Convert.ToDouble(landed["x"]), y=Convert.ToDouble(landed["y"]);
            Check((string)landed["stance"]=="standing","landing completes");
            Check(peak-startY>.22 && peak-startY<.26,"low jump apex");
            if(tallSide) Check(Math.Abs(x-edgeX)<.1 && Math.Abs(y-startY)<.02,"highland guard holds");
            else Check(peak>lip && peak-lip<.06 && x>edgeX+3 && Math.Abs(y-lip)<.01,
                "one jump clears low edge and lands on deck");
            Console.WriteLine("League role {0}, {1}: lip {2:F3} m, rise {3:F3} m, landing {4:F3} m",
                initial["role"],tallSide?"high guard":"open edge",lip,peak-startY,y);
        }
    }

    private static void TokenFlight(string mode,ArenaTerrain terrain)
    {
        // Both venues have a clear lane 32 units long. Use a low-capable
        // seat to check both camera heights against the same floor.
        bool league=mode=="league", outpost=mode=="outpost";
        int seats=league ? 6 : outpost ? 8 : 2;
        int slot=league ? 4 : outpost ? 6 : 0;
        int startX=league ? 40 : 12, z=league ? 14 : 7;
        foreach(bool low in new[]{false,true}) {
            Room m=new Room(mode,terrain,seats,seats==2 ? new[]{7,1} : null);
            m.Place(slot,startX,z);
            var p=m.Player(slot);
            Check(Math.Abs(Convert.ToDouble(p["bodyScale"])-2.0/3)<1e-8 &&
                Math.Abs(Convert.ToDouble(p["bodyHeight"])-.62)<1e-8 &&
                Math.Abs(Convert.ToDouble(p["eyeHeight"])-.48)<1e-8,mode+" scale and eye published to cameras");
            double level=5*Math.PI/180;
            m.game.Input(m.tokens[slot],0,0,0,true,false,low,level);
            int elapsed=0;
            double x=startX;
            while(x<startX+32-.0001 && elapsed<90) {
                m.Advance(1.0/60);
                elapsed++;
                var balls=(object[])m.State()["balls"];
                if(balls.Length!=1)throw new Exception("Token did not travel through the open "+mode+" lane");
                var ball=Dict(balls[0]);
                x=Convert.ToDouble(ball["x"]);
                if(elapsed==1) {
                    var camera=m.Player(slot);
                    double eye=Convert.ToDouble(camera["y"])+Convert.ToDouble(camera["eyeHeight"]);
                    Check(Math.Abs(Convert.ToDouble(ball["y"])-eye)<1e-6,mode+" level token starts at the visible camera height");
                    m.game.Input(m.tokens[slot],1,0,0,false,false,false,level);
                }
            }
            Check(elapsed==20,"32 board units in 20 ticks");
            Console.WriteLine("{0} token: {1}, 32 board units, {2} ticks ({3:F3}s)",mode,low?"low":"standing",elapsed,elapsed/60.0);
            if(low) continue;
            // Keep the horizontal input unchanged and look up for the next token.
            m.Advance(3);
            m.game.Input(m.tokens[slot],2,0,0,true,false,false,level+.3);
            m.Advance(1.0/60);
            var raised=(object[])m.State()["balls"];
            Check(raised.Length==1 && Convert.ToDouble(Dict(raised[0])["y"])>
                Convert.ToDouble(p["y"])+Convert.ToDouble(p["eyeHeight"])+.02,mode+" token follows upward camera tilt");
        }
    }
    private static void League(ArenaTerrain terrain)
    {
        Check(terrain.ClearBall(7.1,3,.21) && terrain.ClearBall(8.7,3,.21),"both sides of narrow scenery are clear");
        double hit=terrain.FirstTokenContact(7.1,.21,3,1.6,0,0);
        Check(hit>0 && hit<1,"league token stops at the intervening scenery cell");
        Room m=new Room("league",terrain,4);
        Check(m.Counter("scores",0)==600 && m.Zones.Length==3,"league initial scoreboard");
        m.Advance(1);
        for(int s=0;s<4;s++) {
            Check((bool)m.Player(s)["atSupply"],"league spawn can exchange");
            m.game.Shop(m.tokens[s],"ammo",1);
            m.game.Shop(m.tokens[s],"ammo",1);
            Check((int)m.Player(s)["ammo"]==(s<2 ? 1 : 10),"exchange is idempotent");
        }
        Check(m.Counter("coins",0)==180 && m.Counter("coins",1)==180,"team shared wallet");
        m.Place(2,50,30);m.Advance(4.99);
        Check((int)Dict(m.Zones[1])["owner"]==-1,"five second threshold");
        m.Advance(.02);
        Check((int)Dict(m.Zones[1])["owner"]==0,"red holds center");
        m.Advance(1); Check(m.Counter("scores",1)<600 && m.Counter("scores",0)==600,"zone drains opponent");
        m.Place(3,50,30);m.Advance(1);Check((bool)Dict(m.Zones[1])["contested"],"contest pauses");
        m.Place(2,12.22,9.14);m.Place(3,87.78,50.86);
        m.Advance(7.1);Check((int)Dict(m.Zones[1])["owner"]==-1,"zone vacated");
        m.Place(3,50,30); int before=m.Counter("scores",1);
        m.DealFinalPoint(3);
        Check(m.Counter("scores",1)==before-10 && m.Counter("damage",0)==1,"casualty and capped effective damage");
        m.Advance(4.9);Check((int)m.Player(3)["hp"]==0,"ordinary revive wait");
        m.Advance(.11);Check((int)m.Player(3)["hp"]==70 && (bool)m.Player(3)["weak"],"20 percent and weak");
        m.Advance(30.1);Check((bool)m.Player(3)["weak"] && !(bool)m.Player(3)["invincible"],"weakness survives protection expiry");
        m.Place(3,87.78,50.86);m.Advance(.1);Check(!(bool)m.Player(3)["weak"],"return restores controls");
        m.Place(3,50,30);m.DealFinalPoint(3);
        Check(Convert.ToDouble(m.Player(3)["respawn"])==10,"second death wait");
        m.Advance(300-m.now);
        Check((string)m.State()["phase"]=="ended" && ((string)m.State()["result"]).Contains("红方"),"5-minute result");
        Check((string)m.State(3)["result"]==(string)m.State(0)["result"],"shared league result");
        m.game.Restart(m.tokens[0]);Check(m.Counter("scores",1)==600 && m.Counter("damage",0)==0,"new round resets");
        Room six=new Room("league",terrain,6);
        Check((int)six.Player(5)["ammo"]==750 && (int)six.Player(4)["maxHp"]==400,"manual sentinels");
    }

    private static void HeatAndWallet(ArenaTerrain terrain)
    {
        Room m=new Room("league",terrain,4);m.Advance(1);
        for(int n=0;n<23;n++) {
            try{m.game.Shop(m.tokens[n%2==0?2:0],"ammo",n);}catch(InvalidOperationException){}
        }
        Check(m.Counter("coins",0)==0,"shared budget cannot be overspent");
        Check((int)m.Player(2)["ammo"]==100 && (int)m.Player(0)["ammo"]==10,"20 purchases total");
        for(int n=0;n<15;n++){m.game.Input(m.tokens[2],n,0,0,true);m.Advance(.12);}
        Check((bool)m.Player(2)["heatLocked"],"room records overheat");
        m.game.Input(m.tokens[2],16,0,0,false);m.Advance(5);
        Check(!(bool)m.Player(2)["heatLocked"] && Convert.ToDouble(m.Player(2)["heat"])==0,"cooled to actual zero");
        ((int[])Field(m.game,"controls").GetValue(m.game))[0]=195;
        m.Advance(.1);Check(m.Counter("coins",0)==400,"two comeback grants");
        m.Advance(1);Check(m.Counter("coins",0)==400,"no duplicate grants");
    }

    private static void ConcurrentPurchase(ArenaTerrain terrain)
    {
        Room m=new Room("league",terrain,4);
        m.Advance(1);
        for(int i=0;i<19;i++) m.game.Shop(m.tokens[0],"ammo",i);
        int bought=0;
        Parallel.ForEach(new[]{0,2}, s=>{
            try {
                m.game.Shop(m.tokens[s],"ammo",20,10,1);
                Interlocked.Increment(ref bought);
            } catch(InvalidOperationException) { }
        });
        Check(bought==1 && m.Counter("coins",0)==0,"concurrent exchanges share final 10 coins");
        int heavy=(int)m.Player(0)["ammo"],light=(int)m.Player(2)["ammo"];
        Check(heavy==20 && light==0 || heavy==19 && light==10,"exactly one bundle delivered");
    }

    private static void BulkExchange(ArenaTerrain terrain)
    {
        Room m = new Room("outpost",terrain,6);
        m.Advance(1);
        Check((int)m.Player(0)["maxAmmoPacks"]==80,"menu reflects starting wallet");
        m.game.Shop(m.tokens[0],"ammo",0,50,1,5);
        m.game.Shop(m.tokens[0],"ammo",0,50,1,5);
        Check(m.Counter("coins",0)==750 && (int)m.Player(0)["ammo"]==5,
            "retry for five heavy tokens charged once");
        m.game.Shop(m.tokens[2],"ammo",0,30,1,3);
        Check(m.Counter("coins",0)==720 && (int)m.Player(2)["ammo"]==30,
            "three light packs deliver thirty tokens");

        int seq = 1;
        foreach(int size in new[]{0,-1,Int32.MaxValue,73}) {
            bool denied=false;
            try {m.game.Shop(m.tokens[0],"ammo",seq++,-1,1,size);}
            catch(InvalidOperationException) {denied=true;}
            catch(ArgumentException) {denied=true;}
            Check(denied && (int)m.Player(0)["ammo"]==5 && m.Counter("coins",0)==720,
                "invalid or unaffordable bulk request leaves wallet and inventory alone");
        }
        bool wrongTotal=false;
        try {m.game.Shop(m.tokens[0],"ammo",seq++,10,1,5);}
        catch(InvalidOperationException) {wrongTotal=true;}
        Check(wrongTotal && m.Counter("coins",0)==720,"quotation must match full purchase");

        ((int[])Field(m.game,"boughtLight").GetValue(m.game))[0]=970;
        Check((int)m.Player(2)["maxAmmoPacks"]==3 && (int)m.Player(4)["maxAmmoPacks"]==3,
            "teammates share three remaining packs");
        int accepted=0;
        Parallel.ForEach(new[]{2,4},slot=>{
            try {
                m.game.Shop(m.tokens[slot],"ammo",10,20,1,2);
                Interlocked.Increment(ref accepted);
            } catch(InvalidOperationException) {}
        });
        Check(accepted==1 && m.Counter("coins",0)==700 &&
            (int)m.Player(2)["ammo"]+(int)m.Player(4)["ammo"]==50,
            "concurrent requests cannot partially fill or exceed the team's remaining quota");
        m.game.Shop(m.tokens[4],"ammo",11,10,1);
        Check((int)m.Player(2)["maxAmmoPacks"]==0 && (int)m.Player(0)["maxAmmoPacks"]==69,
            "last light pack consumed; heavy wallet unaffected by light quota");
    }

    private static void Cup(ArenaTerrain terrain)
    {
        foreach(int seats in new[]{2,4,6,8}) {
            Room room=new Room("outpost",terrain,seats);
            Check((int)room.State()["duration"]==420 && room.Zones.Length==2,"outpost room sizes");
            for(int s=0;s<seats;s++)Check((bool)room.Player(s)["atSupply"],"outpost start reachable");
        }
        Room m=new Room("outpost",terrain,4);m.Advance(1);
        m.Place(0,61,15.5);m.Advance(2);
        m.Place(1,53.6,32.3);m.Advance(2);
        Check((bool)Dict(m.Zones[1])["contested"],"two pads of one territory conflict");
        m.Place(1,93.5,6);m.Advance(3);
        Check((int)Dict(m.Zones[1])["owner"]==0,"temporary outpost");
        m.Advance(2);Check(m.Counter("scores",0)>0,"both outposts earn points");
        m.Place(0,6.5,54);m.Advance(5);
        Check((int)Dict(m.Zones[1])["owner"]==1,"home regains vacated outpost");
        m.Place(3,61,15.5);m.MarkDead(3,10);
        int balance=m.Counter("coins",1);
        bool stale=false;
        try {m.game.Shop(m.tokens[3],"revive",0,20,1);} catch(InvalidOperationException){stale=true;}
        Check(stale && m.Counter("coins",1)==balance,"reject stale quoted price");
        int price=(int)m.Player(3)["buybackCost"];
        m.game.Shop(m.tokens[3],"revive",1,price,1);m.game.Shop(m.tokens[3],"revive",1,price,1);
        Check((int)m.Player(3)["hp"]==200 && m.Counter("coins",1)==balance-price,"paid revive charged once");
        m.Advance(3.01);Check(!(bool)m.Player(3)["weak"],"paid protection ends");
        m.MarkDead(3,10);m.Advance(10.01);Check((int)m.Player(3)["hp"]==20,"normal 10-percent revive");
        m.Advance(420-m.now);Check((string)m.State()["phase"]=="ended","seven-minute finish");
    }

    public static void Main(string[] args)
    {
        if(args.Length!=2) throw new ArgumentException("SeasonTest.exe league.mesh light.mesh");
        ArenaTerrain ul=new ArenaTerrain(args[0],true),uc=new ArenaTerrain(args[1]);
        TokenFlight("league",ul);
        foreach(string mode in new[]{"outpost","duel","coop"}) TokenFlight(mode,uc);
        League(ul); LeagueHighlandJump(ul); HeatAndWallet(ul); ConcurrentPurchase(ul); Cup(uc); BulkExchange(uc);
        Console.WriteLine("PASS {0} checks: league 4/6 seats, outpost 2/4/6/8, 300s and 420s game clock, capture contest, death, heat, coins and both respawns.",checks);
    }
}
