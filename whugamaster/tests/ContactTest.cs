using System;
using System.IO;
using System.Reflection;
using System.Text;

// Deterministic room ticks on the two shipped meshes. Test placement deliberately
// starts at contact, so measurements exclude free driving before the bump.
internal static class ContactTest
{
    private static int checks;
    private static void Require(bool condition,string message)
    {
        checks++;
        if(!condition) throw new Exception(message);
    }
    private const BindingFlags Flags=BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic;
    private sealed class Room
    {
        internal Game Game; internal Array Players; internal string[] Tokens;
        internal ArenaTerrain Terrain; internal int N;
        private double now;
        public Room(ArenaTerrain t,int[] roles,string mode)
        {
            Terrain=t; Game=new Game(mode,()=>now,t,roles.Length);
            Tokens=new string[roles.Length];
            for(int i=0;i<roles.Length;i++) Tokens[i]=Game.Join(roles[i],mode=="coop"?0:i%2);
            Players=(Array)typeof(Game).GetField("players",Flags).GetValue(Game);
        }
        public void Set(int i,string field,object value)
        {
            object p=Players.GetValue(i); p.GetType().GetField(field,Flags).SetValue(p,value);
        }
        public T Get<T>(int i,string field)
        {
            object p=Players.GetValue(i); return (T)p.GetType().GetField(field,Flags).GetValue(p);
        }
        public void Place(int i,double x,double z,double y=Double.NaN)
        {
            Set(i,"X",x); Set(i,"Z",z); Set(i,"Y",Double.IsNaN(y)?Terrain.Ground(x,z):y);
            Set(i,"BodyYaw",0.0); Set(i,"Yaw",0.0);
        }
        public double X(int i) {return Get<double>(i,"X");}
        public void Step(int[] keys,bool crouch=false,bool jump=false)
        {
            for(int i=0;i<keys.Length;i++) Game.Input(Tokens[i],N,keys[i],0,false,jump && i==0,crouch && i==0);
            now=(++N)/60.0;
            Game.State(Tokens[0]);
        }
        public double Length(int i) {return ((Get<int>(i,"Role")==1?.39:.35)+.034)*ArenaTerrain.BodyScale;}
        public void Pair(int first,int second,double x,double z)
        {
            Place(first,x,z);
            Place(second,x+(Length(first)+Length(second))/Terrain.MetresX,z);
        }
        public double Depth(int a,int b)
        {
            return Math.Max(0,Length(a)+Length(b)-(X(b)-X(a))*Terrain.MetresX);
        }
    }
    private static double Pair(ArenaTerrain t,int[] roles,int driver,int first,string mode,int secondKeys=0)
    {
        Room r=new Room(t,roles,mode);
        int a=first,b=1-first;
        r.Pair(a,b,20,7);
        int passenger=1-driver; double start=r.X(passenger),worst=0, maxPush=0;
        for(int i=0;i<60;i++) {
            int[] keys=new int[2]; keys[driver]=driver==first?1:2;keys[passenger]=secondKeys;
            double before=r.X(passenger);
            r.Step(keys);
            worst=Math.Max(worst,r.Depth(a,b)); maxPush=Math.Max(maxPush,Math.Abs(r.X(passenger)-before));
        }
        double speed=Math.Abs(r.X(passenger)-start)/10;
        Require(worst<=.005,"pair depth: "+worst);
        Require(maxPush<=10.0/60*.251,"peak push fraction: "+maxPush);
        Require(r.Get<int>(driver,"ContactSeq")==1,"continuous contact should sound once");
        Console.WriteLine("{0} driver={1} roles={2}/{3} one-second push={4:P1} peak penetration={5:F3}mm",
            mode,driver,roles[0],roles[1],speed,worst*1000);
        return speed;
    }
    private static void Push(ArenaTerrain t)
    {
        double heavy=Pair(t,new[]{1,3},0,0,"coop"),light=Pair(t,new[]{3,1},0,0,"coop");
        Require(heavy>light && light>.03,"heavy has more weight");
        double swapped=Pair(t,new[]{3,1},1,1,"duel");
        Require(Math.Abs(heavy-swapped)<.0001,"seat order changes push");
        Require(Pair(t,new[]{3,3},0,0,"duel",2)<.001,"equal head-on drift");
        Room r=new Room(t,new[]{1,3},"coop");r.Pair(0,1,20,7);
        for(int i=0;i<12;i++)r.Step(new[]{9,0});
        Require(r.Get<double>(0,"Z")>8,"side contact slides");
        Require(r.Get<int>(1,"Hp")==100,"bump damages car");
    }
    private static void Chain(ArenaTerrain t)
    {
        Room r=new Room(t,new[]{1,1,3,3,4,4},"outpost");
        r.Pair(0,1,26,30);
        double second=r.X(1);
        r.Pair(1,2,second,30);
        r.Pair(3,4,12,7);
        double side=r.X(4),peak=0,worst=0;
        for(int i=0;i<200;i++) {
            double before=r.X(2);
            r.Step(new[]{1,1,0,1,0,0});
            peak=Math.Max(peak,Math.Abs(r.X(2)-before)*6);
            worst=Math.Max(worst,Math.Max(r.Depth(0,1),r.Depth(1,2)));
        }
        Require(worst<.005,"three-car overlap "+worst);
        Require(peak<=.251,"multiple pushers bypass speed cap: "+peak);
        Require(r.X(2)<33 && r.X(2)>second+.5,"front car reaches but does not cross ledge");
        Require(r.X(4)>side+3,"remote pair stalls when wall group is wedged");
        Console.WriteLine("three cars and concurrent pair: peak push={0:P1}, peak penetration={1:F3}mm, front x={2:F2}, remote pair travel={3:F2}",peak,worst*1000,r.X(2),r.X(4)-side);
    }
    private static void Roof(ArenaTerrain t)
    {
        Room r=new Room(t,new[]{4,3},"coop");r.Place(0,20,7);r.Set(0,"Low",true);
        double ground=r.Get<double>(0,"Y");
        r.Place(1,20,7,ground+.30); r.Set(1,"Air",true); r.Set(1,"Lift",-.20);
        for(int i=0;i<20;i++)r.Step(new[]{0,0});
        Require(r.Get<bool>(1,"OnRoof") && r.Get<bool>(1,"Air"),"roof support cannot reset jump");
        double foot=r.Get<double>(1,"Y");
        r.Game.Input(r.Tokens[0],r.N,0,0,false,false,true);
        Require(r.Get<bool>(0,"BlockedStand") && r.Get<bool>(0,"Low"),"rising into a car");
        r.Game.Input(r.Tokens[1],r.N,0,0,false,true);
        Require(Math.Abs(r.Get<double>(1,"Lift"))<.001,"jumped off another car");
        for(int i=0;i<50;i++)r.Step(new[]{0,1});
        Require(!r.Get<bool>(1,"Air") && r.Get<double>(1,"Y")<foot-.06,"roll off and land");
        r.Place(0,49,30,t.Landing(49,30,.15));r.Place(1,49,30,t.Ground(49,30));
        double gap=r.Get<double>(1,"Y")-r.Get<double>(0,"Y");
        r.Step(new[]{0,0});
        Require(gap>.5 && Math.Abs(r.X(0)-r.X(1))<1e-8,"separated decks collide");
    }
    private static void Revive(ArenaTerrain t)
    {
        Room r=new Room(t,new[]{1,1,3,3},"outpost");
        for(int i=0;i<65;i++)r.Step(new[]{0,0,0,0});
        int[] wallet=(int[])typeof(Game).GetField("coins",Flags).GetValue(r.Game);
        r.Place(0,20,30); r.Place(1,20,30);
        r.Set(0,"Hp",0);r.Set(0,"ReviveNeeded",600); int before=wallet[0];
        r.Game.Shop(r.Tokens[0],"revive",1);
        r.Game.Shop(r.Tokens[0],"revive",1);
        Require(r.Get<int>(0,"Hp")>0 && wallet[0]==before-100,"safe paid relocation charges once");
        Require(Math.Abs(r.X(0)-r.X(1))+Math.Abs(r.Get<double>(0,"Z")-r.Get<double>(1,"Z"))>.5,"occupied revive overlap");
        // No terrain can support a car beyond the edge, including all fallback positions.
        r.Place(0,-20,-20,0);r.Set(0,"Hp",0);before=wallet[0];bool refused=false;
        try{r.Game.Shop(r.Tokens[0],"revive",2);}catch(InvalidOperationException){refused=true;}
        Require(refused && r.Get<bool>(0,"SpaceBlocked") && wallet[0]==before && r.Get<int>(0,"Hp")==0,"blocked paid revive charged");
        r.Place(0,22,30);r.Game.Shop(r.Tokens[0],"revive",3);
        Require(!r.Get<bool>(0,"SpaceBlocked") && wallet[0]==before-100,"retry when space clears");
    }
    private static string TunnelMesh(double ceiling)
    {
        // Select a floor height that puts the 126.7 mm compressed body and the
        // 142.4 mm rigid panel top in distinct 35 mm terrain bands. A 135 mm
        // opening then fits only the body, so this cannot pass on body probes.
        string file=Path.GetTempFileName();
        double floor=.018;
        double[][] points={new[]{-14.0,floor,-8.0},new[]{14.0,floor,-8.0},new[]{14.0,floor,8.0},new[]{-14.0,floor,8.0},
            new[]{-.5,floor+ceiling,-1.0},new[]{1.5,floor+ceiling,-1.0},new[]{1.5,floor+ceiling,1.0},new[]{-.5,floor+ceiling,1.0}};
        int[] indices={0,1,2,0,2,3,4,5,6,4,6,7};
        using(var writer=new BinaryWriter(File.OpenWrite(file))) {
            writer.Write(Encoding.ASCII.GetBytes("RMUF27V1"));writer.Write(points.Length);writer.Write(indices.Length);writer.Write(1);writer.Write(1);
            foreach(double[] p in points) {
                foreach(double v in p)writer.Write((short)Math.Round(v*1024));
                writer.Write((short)0);writer.Write((long)0);
            }
            foreach(int index in indices)writer.Write(index);
            writer.Write((int)-1);
        }
        return file;
    }
    private static void RigidTunnel()
    {
        foreach(double ceiling in new[]{.135,.22}) {
            string file=TunnelMesh(ceiling);
            try {
                var t=new ArenaTerrain(file);
                foreach(int role in new[]{4,7}) {
                    var r=new Room(t,new[]{role,3},"coop");r.Place(0,46,30);r.Place(1,70,45);
                    double foot=r.Get<double>(0,"Y"),low=ArenaTerrain.LowHeight*ArenaTerrain.BodyScale,support;
                    r.Step(new[]{0,0});r.Step(new[]{0,0},true);
                    Require(r.Get<bool>(0,"Low"),"low mode refused in open space");
                    Require(t.CanStand(50,30,foot,low,out support),"fixture must fit the compressed body alone");
                    double rigidHeight=ArcadeBody.CollisionHeight(role,low,ArenaTerrain.BodyScale);
                    Require(rigidHeight>low+.01,"rigid panel disappeared inside the compressed body");
                    if(ceiling<rigidHeight) {
                        for(int i=0;i<90;i++)r.Step(new[]{1,0});
                        Require(r.X(0)<48.2,"rigid panel passed through a lower-than-panel ceiling");
                        Require(Math.Abs(r.Get<double>(0,"Y")-foot)<.002,"low vehicle jumped onto the roof");
                        Console.WriteLine("role {0}: body {1:F4}m, rigid top {2:F4}m, {3:F3}m opening blocked at x={4:F3}",role,low,rigidHeight,ceiling,r.X(0));
                    } else {
                        for(int i=0;i<30;i++)r.Step(new[]{1,0});
                        Require(r.X(0)>49.5 && r.X(0)<55,"rigid vehicle did not enter the clear low tunnel");
                        r.Step(new[]{0,0},true);
                        Require(r.Get<bool>(0,"Low") && r.Get<bool>(0,"BlockedStand"),"C forced the vehicle upright inside a tunnel");
                        for(int i=0;i<60;i++)r.Step(new[]{1,0});
                        r.Step(new[]{0,0},true);
                        Require(!r.Get<bool>(0,"Low") && !r.Get<bool>(0,"BlockedStand"),"vehicle cannot stand after leaving the tunnel");
                        Console.WriteLine("role {0}: {1:F3}m tunnel passed with rigid panels, C blocked under roof and allowed outside",role,ceiling);
                    }
                }
            } finally {File.Delete(file);}
        }
    }
    private static void JumpCeiling()
    {
        string file=TunnelMesh(.72);
        try {
            var t=new ArenaTerrain(file);
            foreach(int role in new[]{1,3}) {
                var r=new Room(t,new[]{role,7},"coop");
                double foot=t.Landing(50,30,.08),highest=foot;
                r.Place(0,50,30,foot);r.Place(1,70,45);
                Require(t.HasRoom(50,30,foot,ArenaTerrain.StandingHeight*ArenaTerrain.BodyScale),"jump fixture must start below a clear ceiling");
                r.Step(new[]{0,0});
                for(int i=0;i<100;i++) {
                    r.Step(new[]{0,0},jump:i==0);
                    highest=Math.Max(highest,r.Get<double>(0,"Y"));
                }
                Require(highest-foot>.035 && highest-foot<.12,"full body failed to stop at low ceiling");
                Require(Math.Abs(r.Get<double>(0,"Y")-foot)<.002 && !r.Get<bool>(0,"Air"),"vehicle did not land after ceiling contact");
                Console.WriteLine("role {0}: valid 0.72m headroom stopped jump at +{1:F3}m and returned to floor",role,highest-foot);
            }
        } finally {File.Delete(file);}
    }
    public static int Main(string[] args)
    {
        try {
            ArenaTerrain cup=new ArenaTerrain(args[1]),league=new ArenaTerrain(args[0],true);
            Push(cup); Chain(cup); Roof(cup); Revive(cup); RigidTunnel(); JumpCeiling();
            Room r=new Room(league,new[]{1,1,3,3},"league");r.Pair(0,1,40,14);
            for(int i=0;i<40;i++) r.Step(new[]{1,0,0,0});
            Require(r.X(1)>44 && r.Depth(0,1)<.005,"league footprint uses league scale");
            Console.WriteLine("PASS {0} checks: weight, seats, both venues, lateral slide, wall chain, roof, respawn and payment",checks);
            return 0;
        } catch(Exception e) {Console.WriteLine("FAIL "+e.Message);return 1;}
    }
}
