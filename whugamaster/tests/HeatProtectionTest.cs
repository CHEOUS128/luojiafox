using System;
using System.IO;
using System.Reflection;
using System.Text;

// Real Game input, ticks, cooling and projectile creation, on an isolated floor.
// The long-hold cases do not implement a second heat model or call EmitToken.
internal static class HeatProtectionTest
{
    private static int checks;
    private const double Dt=1.0/60;
    private static FieldInfo Field(object o,string name){return o.GetType().GetField(name,BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.Instance);}
    private static object Get(object o,string name){return Field(o,name).GetValue(o);}
    private static void Set(object o,string name,object value){Field(o,name).SetValue(o,value);}
    private static void Check(bool ok,string what){checks++;if(!ok)throw new Exception(what);}
    private sealed class Room
    {
        internal readonly Game game;
        internal readonly object player;
        internal readonly string[] tokens;
        internal int shots,sequence;
        internal double now;
        internal Room(ArenaTerrain terrain,string mode,int role,bool burst=false)
        {
            int seats=mode=="league"?6:2;
            game=new Game(mode,()=>now,terrain,seats);tokens=new string[seats];
            tokens[0]=game.Join(role,0,burst?"burst":"cooling");
            for(int i=1;i<seats;i++)tokens[i]=game.Join();
            var players=(object[])Get(game,"players");player=players[0];
            for(int i=0;i<seats;i++){
                Set(players[i],"X",8.0+i*12);Set(players[i],"Z",8.0+(i%2)*40);
                Set(players[i],"Y",0.0);Set(players[i],"Ammo",100000);
            }
            game.ShotEventSink=e=>{if(e.kind=="fired"&&e.owner==0){shots++;Check(Math.Abs(e.speed-22)<1e-12,"thermal limiting retains 22m/s");}};
        }
        internal void Input(bool held){game.Input(tokens[0],++sequence,0,.25,held,false,false,1.2);}
        internal void Step(int count=1){for(int i=0;i<count;i++){now+=Dt;foreach(string token in tokens)game.State(token);}}
        internal int Heat {get{return (int)Get(player,"HeatTenths");}}
        internal bool Locked {get{return (bool)Get(player,"HeatLocked");}}
    }
    private static string Floor()
    {
        string path=Path.Combine(Path.GetTempPath(),"whuga-heat-"+Guid.NewGuid().ToString("N")+".mesh");
        using(var writer=new BinaryWriter(File.Create(path))){
            writer.Write(Encoding.ASCII.GetBytes("RMUF27V1"));writer.Write(4);writer.Write(6);writer.Write(1);writer.Write(1);
            foreach(var p in new[]{new[]{-14.0,0.0,-8.0},new[]{14.0,0.0,-8.0},new[]{14.0,0.0,8.0},new[]{-14.0,0.0,8.0}}){
                foreach(double v in p)writer.Write((short)Math.Round(v*1024));writer.Write((short)0);writer.Write(new byte[8]);}
            foreach(int index in new[]{0,2,1,0,3,2})writer.Write(index);writer.Write(new byte[4]);
        }
        return path;
    }
    private static void LongHold(ArenaTerrain floor,string mode,int role,bool burst)
    {
        Room r=new Room(floor,mode,role,burst);
        int limit=role==1?(mode=="league"?250:300):role==7?260:mode=="league"?(burst?230:88):(burst?260:120);
        bool waited=false,resumed=false;int before=r.shots;
        for(int i=0;i<7200;i++){
            if(i%12==0)r.Input(true);
            r.Step();
            Check(r.Heat<=limit*10,"120s hold never exceeds "+mode+" role "+role+" limit");
            Check(!r.Locked,"normal held fire never enters exceptional overheat");
            if((string)typeof(Game).GetMethod("FireWaitReason",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(r.game,new[]{r.player})=="heat")waited=true;
            if(waited&&r.shots>before)resumed=true;
            before=r.shots;
        }
        Check(waited&&resumed,"held intent waits and resumes without releasing the button");
        Check((bool)Get(r.player,"FireHeld"),"thermal wait retains held input");
        r.Input(false);before=r.shots;r.Step(35);Check(r.shots==before,"release stops new projectiles");
        Console.WriteLine("120s {0} role {1} {2}: {3} emitted, heat {4:F1}/{5}",mode,role,burst?"burst":"cooling",before,r.Heat/10.0,limit);
    }
    private static void Boundaries(ArenaTerrain floor)
    {
        Room r=new Room(floor,"outpost",3);Set(r.player,"HeatTenths",1100);r.Input(true);r.Step();
        Check(r.Heat==1200&&r.shots==1,"a shot exactly reaching the limit is allowed");
        int next=(int)Get(r.player,"NextBall"),ammo=(int)Get(r.player,"Ammo");r.Step(7);
        Check(r.shots==1&&!r.Locked,"next shot is prevented before crossing the limit");
        Check((int)Get(r.player,"NextBall")==next&&(int)Get(r.player,"Ammo")==ammo,"thermal wait consumes no cadence or ammo");
        r.Step(16);Check(r.shots==2,"cooling enough for one shot resumes automatically");
        r.Input(false);Set(r.player,"HeatTenths",1210);Set(r.player,"HeatLocked",false);r.Step(60);
        Check(r.Locked&&r.Heat>0&&r.Heat<1200,"externally forced overheat stays locked below limit");
        r.Step(240);Check(!r.Locked&&r.Heat==0,"exceptional lock clears at zero");

        Room empty=new Room(floor,"outpost",3);Set(empty.player,"Ammo",0);empty.Input(true);empty.Step(20);
        Check(empty.shots==0&&empty.Heat==0,"no ammunition means no emission or heat");
        Room timed=new Room(floor,"duel",7);timed.Input(true);timed.Step(40);int count=timed.shots;timed.Step(30);
        Check(!(bool)Get(timed.player,"FireHeld")&&timed.shots==count,"input timeout releases held fire");
        Room dead=new Room(floor,"duel",3);dead.Input(true);
        Type ballType=typeof(Game).GetNestedType("Ball",BindingFlags.NonPublic);object ball=Activator.CreateInstance(ballType,true);
        Set(ball,"Team",1);Set(ball,"Value",100000);
        typeof(Game).GetMethod("ApplyHit",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(dead.game,new[]{dead.player,ball,"front"});
        Check(!(bool)Get(dead.player,"FireHeld"),"normal death releases held fire");
        dead.Step(30);Check(dead.shots==0,"dead player does not emit");
    }
    public static int Main()
    {
        string mesh=Floor();
        try{
            var cup=new ArenaTerrain(mesh);var league=new ArenaTerrain(mesh,true);
            foreach(string mode in new[]{"duel","coop","outpost","league"})foreach(int role in new[]{1,3,4,7}){
                if(mode=="league"&&role==4)continue;
                LongHold(mode=="league"?league:cup,mode,role,false);
                if(role==3||role==4)LongHold(mode=="league"?league:cup,mode,role,true);
            }
            Boundaries(cup);Console.WriteLine("PASS {0} heat-protection assertions",checks);return 0;
        }catch(Exception error){Console.Error.WriteLine(error.Message);return 1;}
        finally{File.Delete(mesh);}
    }
}
