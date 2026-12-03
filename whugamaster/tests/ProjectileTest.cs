using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text;
using System.Web.Script.Serialization;

// No room server or browser is started. Production Game advances on a test clock.
internal static class ProjectileTest
{
    private static int checks;
    private const double Gravity=9.7833, Speed=22, Dt=1.0/60;
    private const BindingFlags Fields=BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic;
    private static readonly JavaScriptSerializer Json=new JavaScriptSerializer();
    private static void Check(bool condition,string label) { if(!condition)throw new Exception(label);checks++; }
    private static void Near(double actual,double expected,string label) { Check(Math.Abs(actual-expected)<1e-8,label+": "+actual+" != "+expected); }
    private static void Set(object item,string name,object value) { item.GetType().GetField(name,Fields).SetValue(item,value); }
    private static object Get(object item,string name) { return item.GetType().GetField(name,Fields).GetValue(item); }
    private static Dictionary<string,object> Dict(object value) { return (Dictionary<string,object>)value; }

    private static string Mesh(string directory,bool wall)
    {
        string file=Path.Combine(directory,wall?"wall.mesh":"flat.mesh");
        double[][] points={new[]{-14.5,0.0,-8.5},new[]{14.5,0.0,-8.5},new[]{14.5,0.0,8.5},new[]{-14.5,0.0,8.5},
            new[]{-1.0,0.0,-1.5},new[]{-1.0,2.0,-1.5},new[]{-1.0,2.0,1.5},new[]{-1.0,0.0,1.5}};
        int[] faces=wall?new[]{0,1,2,0,2,3,4,5,6,4,6,7}:new[]{0,1,2,0,2,3};
        using(var writer=new BinaryWriter(File.Create(file))) {
            writer.Write(Encoding.ASCII.GetBytes("RMUF27V1"));writer.Write(points.Length);writer.Write(faces.Length);writer.Write(1);writer.Write(1);
            foreach(var point in points) {foreach(double value in point)writer.Write((short)Math.Round(value*1024));writer.Write((short)0);writer.Write(0L);}
            foreach(int index in faces)writer.Write(index);writer.Write(0);
        }
        return file;
    }

    private sealed class Room
    {
        internal readonly Game game;
        internal readonly ArenaTerrain terrain;
        internal readonly string[] tokens;
        internal readonly object[] players;
        private double clock;
        private int sequence;
        internal Room(string mesh,bool league,int role=3,bool friendly=false,bool? inherit=null) {
            terrain=new ArenaTerrain(mesh,league);
            game=new Game(league?"league":friendly?"coop":"duel",()=>clock,terrain,league?4:2,
                inherit.HasValue?GameSimulation.Current.WithShooterMotion(inherit.Value):null);
            tokens=new string[league?4:2];
            for(int i=0;i<tokens.Length;i++)tokens[i]=game.Join(league?(i<2?1:3):(i==0?role:friendly && role==3?4:3),friendly?0:i%2);
            players=(object[])Get(game,"players");
            for(int i=0;i<players.Length;i++)Place(i,i==0?-4:3,i==0?0:2+i*.3);
            // League's first seat is normally heavy; role selection itself is
            // covered elsewhere. This physics fixture also exercises sentry rules.
            Set(players[0],"Role",role);Set(players[0],"Ammo",20);
        }
        internal void Place(int slot,double x,double z,double yaw=0) {
            Set(players[slot],"X",50+x/terrain.MetresX);Set(players[slot],"Z",30+z/terrain.MetresZ);
            Set(players[slot],"Y",0.0);Set(players[slot],"Yaw",yaw);Set(players[slot],"BodyYaw",yaw);
        }
        internal void Step(int count=1) {
            for(int i=0;i<count;i++) {clock+=Dt;foreach(string token in tokens)game.State(token);}
        }
        internal Dictionary<string,object> State() {return Dict(Json.DeserializeObject(Json.Serialize(game.State(tokens[0]))));}
        internal Dictionary<string,object>[] Balls() {return Array.ConvertAll((object[])State()["balls"],Dict);}
        internal void Fire(double yaw=0,double elevation=0,int keys=0) {
            game.Input(tokens[0],++sequence,keys,yaw,true,false,false,elevation+5*Math.PI/180);Step();
            game.Input(tokens[0],++sequence,keys,yaw,false,false,false,elevation+5*Math.PI/180);
        }
    }

    private static void Profiles()
    {
        var config=GameSimulation.Current;
        Check(config.schema=="whuga-game-simulation-v1" && config.model=="vacuum","embedded model/version");
        Near(config.gravity,Gravity,"gravity");Near(config.lifetimeSeconds,3,"lifetime");Check(config.tickHz==60,"fixed clock");
        Check(config.inheritShooterMotion,"current game explicitly enables shooter-motion inheritance");
        var off=config.WithShooterMotion(false);
        Check(!off.inheritShooterMotion && config.inheritShooterMotion,"independent rule override does not mutate shared profile");
        foreach(int role in new[]{1,3,4,7})Near(config.ForRole(role).speedMetresPerSecond,Speed,"role speed "+role);
        var data=Dict(Json.DeserializeObject(Json.Serialize(config)));
        // The published profile contains role identifiers as metadata; the file
        // deliberately stores only each role's configurable speed.
        var roles=Dict(data["roles"]);
        foreach(string role in new[]{"1","3","4","7"})Dict(roles[role]).Remove("role");
        Dict(roles["1"])["speedMetresPerSecond"]=17;
        var independent=GameSimulation.Parse(Json.Serialize(data));
        Check(independent.inheritShooterMotion,"explicit inheritance survives parsing");
        data.Remove("inheritShooterMotion");
        Check(!GameSimulation.Parse(Json.Serialize(data)).inheritShooterMotion,"legacy profile omission defaults to no inheritance");
        data["inheritShooterMotion"]="true";
        bool badFlag=false;try{GameSimulation.Parse(Json.Serialize(data));}catch(InvalidDataException){badFlag=true;}
        Check(badFlag,"inheritance flag does not accept truthy strings");
        data["inheritShooterMotion"]=true;
        Near(independent.ForRole(1).speedMetresPerSecond,17,"heavy profile is independently read");
        Near(independent.ForRole(3).speedMetresPerSecond,22,"heavy profile does not overwrite infantry");
        roles.Remove("7");
        bool missing=false;try{GameSimulation.Parse(Json.Serialize(data));}catch(InvalidDataException){missing=true;}
        Check(missing,"missing role has no silent fallback");
    }

    private static void Flight(string flat,bool league,int role,double yaw,double elevation)
    {
        var room=new Room(flat,league,role);
        var context=room.game.AimContext(room.tokens[0]);
        Check(context.role==role && context.projectile.role==role && context.active,"own role/context");
        var packet=Dict(Json.DeserializeObject(Json.Serialize(context)));
        Check(packet.Count==8 && !packet.ContainsKey("cameraPosition") && !packet.ContainsKey("players") && !packet.ContainsKey("targets"),"inference context contains public rules without engine positions");
        room.Fire(yaw,elevation);
        for(int n=1;n<=12;n++) {
            if(n>1)room.Step();
            var balls=room.Balls();Check(balls.Length==1,"clear analytic flight remains visible");
            Check(Convert.ToInt32(balls[0]["diameter"])==(role==1?42:17),"snapshot preserves fired caliber for sphere rendering");
            double time=n*Dt;
            Near((Convert.ToDouble(balls[0]["x"])-50)*room.terrain.MetresX,-4+Speed*Math.Cos(elevation)*Math.Cos(yaw)*time,"metric flight X");
            Near((Convert.ToDouble(balls[0]["z"])-30)*room.terrain.MetresZ,Speed*Math.Cos(elevation)*Math.Sin(yaw)*time,"metric flight Z");
            Near(Convert.ToDouble(balls[0]["y"]),.48+Speed*Math.Sin(elevation)*time-.5*Gravity*time*time,"exact gravity flight Y");
            Near(room.game.AimContext(room.tokens[0]).time,time,"context uses authoritative tick clock");
        }
    }

    private static void Contacts(string flat,string wall)
    {
        var ground=new Room(flat,false);ground.Fire();ground.Step(24);
        Check(ground.Balls().Length==0,"horizontal projectile falls into floor");
        var floorHits=(object[])ground.State()["impacts"];
        Check(floorHits.Length==1 && !(bool)Dict(floorHits[0])["scored"],"floor hit does not score");
        foreach(bool friendly in new[]{false,true}) {
            var room=new Room(flat,false,3,friendly);room.Place(0,-3,0);room.Place(1,1,0,Math.PI);room.Fire();room.Step(12);
            var state=room.State();var target=Dict(((object[])state["players"])[1]);
            Check(Convert.ToInt32(target["hp"])==(friendly?100:75),"front armor scoring respects team");
            Check(room.Balls().Length==0,"both friendly and enemy solids stop projectile");
            var hits=(object[])state["impacts"];
            Check(hits.Length==1 && (bool)Dict(hits[0])["scored"]==!friendly,"only enemy armor scores");
        }
        var blocked=new Room(wall,false);blocked.Place(0,-3,0);blocked.Place(1,1,0,Math.PI);blocked.Fire();blocked.Step(12);
        Check(blocked.Balls().Length==0,"intervening terrain stops projectile");
        Check(Convert.ToInt32(Dict(((object[])blocked.State()["players"])[1])["hp"])==100,"wall preserves target HP");
    }

    private static double Elevation(double distance,double heightDifference)
    {
        double v2=Speed*Speed;
        return Math.Atan((v2-Math.Sqrt(v2*v2-Gravity*(Gravity*distance*distance+2*heightDifference*v2)))/(Gravity*distance));
    }

    private static void RigidArmorContacts(string flat)
    {
        const double scale=2.0/3, lowHeight=.19*scale;
        foreach(int role in new[]{1,3,4,7}) foreach(bool low in new[]{false,true})
        {
            var room=new Room(flat,false);room.Place(0,-3,0);room.Place(1,1,0,Math.PI);
            Set(room.players[1],"Role",role);Set(room.players[1],"Low",low);
            // Aim above the compressed body's roof. A correct rigid frame still
            // receives the shot; the old all-parts-squash model cannot do so.
            double impactY=low?lowHeight+.008:.3007;
            double distance=4-(ArcadeBody.HalfLength(role)+ArcadeBody.PlateExtent)*scale;
            room.Fire(0,Elevation(distance,impactY-.48));room.Step(12);
            var target=Dict(((object[])room.State()["players"])[1]);
            Check(Convert.ToInt32(target["hp"])==75,"role "+role+" armor scores at "+(low?"fixed low-frame height":"standing height"));
            Check(room.Balls().Length==0,"rigid armor stops the projectile");
        }
        foreach(int role in new[]{1,3})
        {
            var room=new Room(flat,false);room.Place(0,-3,.11);room.Place(1,1,0,Math.PI);
            Set(room.players[1],"Role",role);
            double distance=4-(ArcadeBody.HalfLength(role)+ArcadeBody.PlateExtent)*scale;
            room.Fire(0,Elevation(distance,.3007-.48));room.Step(12);
            var target=Dict(((object[])room.State()["players"])[1]);
            Check(Convert.ToInt32(target["hp"])==(role==1?75:100),"removed small-board edge stops scoring while heavy width remains");
            Check(room.Balls().Length==0,"shell or armor remains a solid hit");
        }
    }

    private static void LifetimeAndContext(string flat)
    {
        var room=new Room(flat,false);room.Fire();
        var list=(IList)Get(room.game,"balls");var ball=list[0];
        // Give this one already-born fixture a vertical path so neither the
        // map edge nor the floor can end its flight before the lifetime limit.
        Set(ball,"Dx",0.0);Set(ball,"Dz",0.0);Set(ball,"Vy",Speed-Gravity*Dt);
        Set(ball,"Y",.48+Speed*Dt-.5*Gravity*Dt*Dt);
        room.Step(178);Check(room.Balls().Length==1,"projectile exists just before three seconds");
        room.Step();Check(room.Balls().Length==0,"projectile expires after exactly 180 movement steps");
        Near(room.game.AimContext(room.tokens[0]).time,3,"three-second game clock");
        Set(room.players[0],"Hp",0);Check(!room.game.AimContext(room.tokens[0]).active,"dead seat cannot aim");
        bool denied=false;try{room.game.AimContext("not-a-seat");}catch(UnauthorizedAccessException){denied=true;}
        Check(denied,"unknown seat cannot request a context");
    }

    private static List<Game.ShotEvent> Events(Room room)
    {
        var events=new List<Game.ShotEvent>();room.game.ShotEventSink=e=>{if(e.kind=="fired")events.Add(e);};return events;
    }
    private static double Axis(Room room,int axis)
    {
        object p=room.players[0];
        return axis==0?(Convert.ToDouble(Get(p,"X"))-50)*room.terrain.MetresX:
            axis==1?Convert.ToDouble(Get(p,"Y")):(Convert.ToDouble(Get(p,"Z"))-30)*room.terrain.MetresZ;
    }
    private static void Ready(Room room,int keys)
    {
        Set(room.players[0],"Keys",keys);Set(room.players[0],"NextBall",0);
        Set(room.players[0],"FireHeld",false);Set(room.players[0],"FireTap",false);
    }
    private static void MotionInheritance(string flat,string wall)
    {
        foreach(bool league in new[]{false,true})foreach(int keys in new[]{1,2,8,1|8}) {
            var on=new Room(flat,league,3,false,true);var off=new Room(flat,league,3,false,false);
            Ready(on,keys);Ready(off,keys);on.Step();off.Step();
            double[] before={Axis(on,0),Axis(on,1),Axis(on,2)};on.Step();off.Step();
            double[] velocity={ (Axis(on,0)-before[0])/Dt,(Axis(on,1)-before[1])/Dt,(Axis(on,2)-before[2])/Dt };
            var onEvents=Events(on);var offEvents=Events(off);
            double[] origin={Axis(on,0),Axis(on,1)+.48,Axis(on,2)};
            on.Fire(.15,.12,keys);off.Fire(.15,.12,keys);
            var a=onEvents[0];var b=offEvents[0];
            Near(a.speed,Speed,"legacy speed metadata is nominal muzzle speed");Near(a.muzzleSpeed,Speed,"muzzle speed remains22");
            Check(a.isInheritingShooterMotion&&!b.isInheritingShooterMotion,"shot metadata records actual rule");
            double relativeNorm=0;
            for(int axis=0;axis<3;axis++) {
                Near(a.inheritedShooterVelocity[axis],velocity[axis],"inherited vector equals completed actual physical displacement");
                Near(a.initialWorldVelocity[axis]-b.initialWorldVelocity[axis],velocity[axis],"on minus off adds motion exactly once");
                double component=a.initialWorldVelocity[axis]-velocity[axis];relativeNorm+=component*component;
            }
            Near(Math.Sqrt(relativeNorm),Speed,"relative-to-muzzle launch norm is22 after world addition");
            // Both maps use the same metric trajectory. Once emitted, changing
            // the vehicle's next intent cannot keep accelerating that ball.
            Ready(on,0);Ready(off,0);
            for(int n=1;n<=5;n++) {
                if(n>1){on.Step();off.Step();}
                var ball=on.Balls()[0];double t=n*Dt;
                Near((Convert.ToDouble(ball["x"])-50)*on.terrain.MetresX,origin[0]+a.initialWorldVelocity[0]*t,"world X remains inertial after release");
                Near((Convert.ToDouble(ball["z"])-30)*on.terrain.MetresZ,origin[2]+a.initialWorldVelocity[2]*t,"world Z remains inertial after release");
                Near(Convert.ToDouble(ball["y"]),origin[1]+a.initialWorldVelocity[1]*t-.5*Gravity*t*t,"world vertical arc uses inherited initial Vy and one gravity");
            }
        }
        // Defined backward-sample transitions: first motion begins with zero;
        // the first stop/reverse emission uses the prior interval, then refreshes.
        var transition=new Room(flat,false,3,false,true);var log=Events(transition);
        transition.Fire(0,0,8);Near(log[0].inheritedShooterVelocity[2],0,"spawn/first-motion emission has no fabricated prior speed");
        double lateral=10*transition.terrain.MetresZ;
        Ready(transition,0);transition.Fire();Near(log[1].inheritedShooterVelocity[2],lateral,"stop boundary uses exactly one prior interval");
        Ready(transition,0);transition.Fire();Near(log[2].inheritedShooterVelocity[2],0,"stopped vehicle clears prior speed after one completed step");
        Ready(transition,8);transition.Step();
        Ready(transition,4);transition.Fire(0,0,4);Near(log[3].inheritedShooterVelocity[2],lateral,"reverse boundary uses documented prior interval");
        Ready(transition,4);transition.Fire(0,0,4);Near(log[4].inheritedShooterVelocity[2],-lateral,"reverse next interval has actual opposite speed");

        var blocked=new Room(wall,false,3,false,true);blocked.Place(0,-2,0);Ready(blocked,1);blocked.Step(20);
        // The body has reached the wall; input still requests motion, while the
        // actual completed displacement is zero. Intent must not become speed.
        double x=Axis(blocked,0);blocked.Step();Near(Axis(blocked,0),x,"wall blocks actual body displacement");
        var blockedEvents=Events(blocked);blocked.Fire(0,.1,1);
        Near(blockedEvents[0].inheritedShooterVelocity[0],0,"blocked held movement adds no guessed speed");

        var crouch=new Room(flat,false,4,false,true);Ready(crouch,0);crouch.Step();
        Set(crouch.players[0],"Low",true);var crouchEvents=Events(crouch);crouch.Fire();
        Near(crouchEvents[0].inheritedShooterVelocity[1],0,"C eye-height discontinuity is not physical vertical velocity");

        var jumping=new Room(flat,false,3,false,true);Set(jumping.players[0],"Air",true);Set(jumping.players[0],"Lift",2.28);
        double y=Axis(jumping,1);jumping.Step();double vy=(Axis(jumping,1)-y)/Dt;
        var jumpEvents=Events(jumping);jumping.Fire(0,.1);
        Near(jumpEvents[0].inheritedShooterVelocity[1],vy,"jump inherits measured body vertical translation");
        Near(jumpEvents[0].initialWorldVelocity[1],Speed*Math.Sin(.1)+vy,"vertical inheritance is added once at birth");

        var teleport=new Room(flat,false,3,false,true);Ready(teleport,8);teleport.Step(2);teleport.Place(0,-4,1);
        var teleportEvents=Events(teleport);teleport.Fire();
        Near(teleportEvents[0].inheritedShooterVelocity[2],0,"test teleport rejects stale sampled velocity");
        // Restart invokes normal Spawn for all seats and must clear motion.
        Ready(teleport,8);teleport.Step();Set(teleport.game,"phase","ended");teleport.game.Restart(teleport.tokens[0]);
        Check(!(bool)Get(teleport.players[0],"PhysicsSampleValid"),"new round resets physical velocity sample");
        Near(Convert.ToDouble(Get(teleport.players[0],"PhysicsVz")),0,"new round stores no previous velocity");
    }

    internal static void Main()
    {
        string folder=Path.Combine(Path.GetTempPath(),"whuga-projectile-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(folder);
        try {
            string flat=Mesh(folder,false),wall=Mesh(folder,true);Profiles();RigidArmorContacts(flat);
            foreach(bool league in new[]{false,true})foreach(int role in new[]{1,3,4,7}) {
                Flight(flat,league,role,0,0);Flight(flat,league,role,.31,.18);
            }
            Contacts(flat,wall);LifetimeAndContext(flat);
            MotionInheritance(flat,wall);
            Console.WriteLine("PASS {0} projectile checks: shared per-role rules, metric speed on both maps, gravity, camera origin, contacts, lifetime and own-seat context.",checks);
        } finally {File.Delete(Path.Combine(folder,"flat.mesh"));File.Delete(Path.Combine(folder,"wall.mesh"));Directory.Delete(folder);}
    }
}
