using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;

// Test-only accessors are not compiled into the normal game. State-event unit
// checks and actual Input -> EmitToken -> MoveBalls tests are counted separately.
public sealed partial class Game
{
    internal void BTicks(int n){for(int i=0;i<n;i++)Step();}
    internal int BTick {get{return tick;}}
    internal void BSetTick(int value){tick=value;}
    internal void BPlace(int slot,int zone,int pad){var m=zones[zone].Pads[pad];players[slot].X=m.X;players[slot].Z=m.Z;players[slot].Y=TopSupport(m.X,m.Z);players[slot].Weak=false;players[slot].Hp=MaxHp(players[slot]);players[slot].Keys=0;}
    internal void BLeave(int slot){PlaceAtStart(players[slot]);players[slot].Y=Surface(players[slot].X,players[slot].Z);}
    internal int BProgress(int slot){return cupFortressProgress[slot];}
    internal void BOwner(int index,int owner){zones[index].Owner=zones[index].FullOwner=owner;zones[index].Charge[0]=zones[index].Charge[1]=0;}
    internal void BTemporary(int index,int owner){zones[index].Owner=owner;zones[index].Charge[owner]=5*Hz;}
    internal int BHp(int index){return zones[index].BuildingHp;}
    internal bool BRuleDamage(int index,int team,int value){return HitCupBuilding(index,new Ball {Team=team,Owner=team,Value=value});}
    internal bool BReceiver(int index,string panel,int diameter,double speed,bool front,string kind){return HitCupContact(new CupBuildingContact {Index=index,PanelId=panel,PartId=panel,Kind=kind,Fraction=.5,Front=front,NormalSpeed=speed},new Ball {Team=1-zones[index].FullOwner,Owner=1-zones[index].FullOwner,Diameter=diameter});}
    internal double BPhase(int index){return cupRuntime[index].Phase;}
    internal bool BStopped(int index){return cupRuntime[index].StopLatched;}
    internal double BOpen(int home){return cupRuntime[2+home].OpenAmount;}
    internal void BOpenBase(int home){OpenCupArmor(home,"test-constructed-event");}
    internal double[] BMatrix(int index,string part){return CupPartMatrix(index,cupRuntime[index].Asset.Parts.Single(p=>p.Id==part),1);}
    internal void BDead(int slot){players[slot].Hp=0;players[slot].ReviveNeeded=100000;players[slot].ReviveProgress=0;}
    internal void BAlive(int slot){players[slot].Hp=MaxHp(players[slot]);players[slot].Weak=false;}
    internal int BCooling(int slot){return Cooling(players[slot]);}
    internal int BReserve(int team){return CupReserveCap(team);}
    internal int BAmmo(int slot){return players[slot].Ammo;}
    internal void BSupplyHp(int slot,int hp){var p=players[slot];p.X=supplies[p.Team].X;p.Z=supplies[p.Team].Z;p.Y=TopSupport(p.X,p.Z);p.Hp=hp;p.CupHealRemainder=0;}
    internal int BPlayerHp(int slot){return players[slot].Hp;}
    internal int BReviveTarget(int slot,int nominal){players[slot].ReviveNeeded=nominal;return ReviveTarget(players[slot]);}
    internal bool BReads(int slot,int zone,int pad){return CupReader(players[slot],zones[zone],zones[zone].Pads[pad]);}
    internal void BDisable(int zone,int until){zones[zone].GainDisabledUntil=until;}
    internal bool BVulnerable(int slot){return CupEnemyVulnerable(players[slot]);}
    internal bool BHomeBuff(int slot){return CupHomeBuff(players[slot]);}
    internal void BShotSetup(int slot,double x,double z,double yaw){var p=players[slot];p.X=50+x/terrain.MetresX;p.Y=0;p.Z=30+z/terrain.MetresZ;p.Yaw=yaw;p.BodyYaw=yaw;p.Weak=false;p.Ammo=10;p.Hp=MaxHp(p);p.ProtectionUntil=0;}
    internal double BDetectorOffset(int index){return cupRuntime[index].DetectorOffset;}
    internal bool BDetectorWandering(int index){return cupRuntime[index].DetectorWandering;}
    internal int BFirstRelease(int index){return cupRuntime[index].FirstReleaseAt;}
    internal bool BDetectorSettled(int index){return cupRuntime[index].DetectorMoveEnd<0&&!cupRuntime[index].DetectorWandering;}
}

internal static class CupBuildingRulesTest
{
    private static readonly JavaScriptSerializer Json=new JavaScriptSerializer {MaxJsonLength=32*1024*1024};
    private static int checks,physicsChecks;
    private static readonly List<object> projectileEvents=new List<object>();
    private static void Check(bool value,string label){if(!value)throw new Exception(label);checks++;}
    private static void Near(double a,double b,string label,double tolerance=1e-7){Check(Math.Abs(a-b)<tolerance,label+": "+a+" != "+b);}
    private static string Flat(string folder){string file=Path.Combine(folder,"flat.mesh");using(var w=new BinaryWriter(File.Create(file))){w.Write(Encoding.ASCII.GetBytes("RMUF27V1"));w.Write(4);w.Write(6);w.Write(1);w.Write(1);foreach(var p in new[]{new[]{-14.5,0.0,-8.5},new[]{14.5,0.0,-8.5},new[]{14.5,0.0,8.5},new[]{-14.5,0.0,8.5}}){foreach(double n in p)w.Write((short)Math.Round(n*1024));w.Write((short)0);w.Write(0L);}foreach(int i in new[]{0,2,1,0,3,2})w.Write(i);w.Write(0);}return file;}
    private static object Part(string id,string group,double x,double y,double z,object motion){return new {id,motionGroup=group,solid=true,bindMatrix=new[]{1.0,0.0,0.0,0.0,0.0,1.0,0.0,0.0,0.0,0.0,1.0,0.0,0.0,0.0,0.0,1.0},vertices=new[]{new[]{x,y+.12,z-.12},new[]{x,y+.12,z+.12},new[]{x,y-.12,z+.12},new[]{x,y-.12,z-.12}},faces=new[]{new[]{0,1,2},new[]{0,2,3}},motion};}
    private static object Surface(string id,string part,string kind){return new {id,partId=part,kind,normal=new[]{-1.0,0.0,0.0},oneSided=true,faceIndices=new[]{0,1}};}
    private static Game.CupAssetCatalog Fixture(bool cover=false)
    {
        var buildings=new List<object>();
        for(int i=0;i<4;i++) {
            bool isBase=i>=2;int home=i%2;var parts=new List<object>();var surfaces=new List<object>();
            int count=isBase?6:3;for(int n=0;n<count;n++){string id="panel-"+n;parts.Add(Part(id,isBase?"static":"outpostRotor",0,.48+n*.4,0,null));surfaces.Add(Surface(id,id,isBase&&n>=3?"armorTop":"armorSide"));}
            parts.Add(Part("detector","dartSlide",0,3.3,0,null));surfaces.Add(Surface("detector","detector","dartDetector"));
            if(cover&&i==1)parts.Add(Part("solid-cover","static",-.08,.48,0,null));
            parts.Add(Part("opening-cover","baseArmor",0,4,0,new {translation=new[]{0.0,0.0,.18},source="synthetic-test-game-approximation"}));
            double x=i==0?-5:i==1?5:i==2?-10:10;double z=i==0?4:0;
            buildings.Add(new {id=(home==0?"red-":"blue-")+(isBase?"base":"outpost"),kind=isBase?"base":"outpost",home,origin=new[]{x,0.0,z},parts,surfaces,motionGroups=new {outpostRotor=new {axis=new[]{0.0,.9996573,.0261769},pivot=new[]{0.0,0.0,0.0}}}});
        }
        return Game.CupAssetCatalog.Parse(Encoding.UTF8.GetBytes(Json.Serialize(new {schema="whuga-building-assets-v1",staticMeshSha256=new string('a',64),buildings})));
    }
    private sealed class Room
    {
        internal readonly Game G;internal readonly string[] Tokens=new string[4];
        internal Room(string mesh,bool cover=false){G=new Game("outpost",()=>0,new ArenaTerrain(mesh),4,null,Fixture(cover));for(int i=0;i<4;i++)Tokens[i]=G.Join(i<2?1:3,i%2);}
        internal Dictionary<string,object> State(){return (Dictionary<string,object>)Json.DeserializeObject(Json.Serialize(G.State(Tokens[0])));}
    }
    private static Dictionary<string,object> Dict(object value){return (Dictionary<string,object>)value;}
    private static void Rotation(string mesh)
    {
        var r=new Room(mesh);var initial=r.G.BMatrix(0,"panel-1");
        r.G.BTicks(300);Near(Math.Abs(r.G.BPhase(0)),2*Math.PI,"five-second linear acceleration integrates to one turn");Near(r.G.BPhase(0),r.G.BPhase(1),"both outposts same signed direction");
        r.G.BTicks(60);double before=r.G.BPhase(0);r.G.BTemporary(0,1);Check(r.G.BRuleDamage(0,1,1000),"destroy first outpost rule event");Check(r.G.BHp(0)==500,"captured destroyed outpost rebuilds at 500");Check(r.G.BStopped(0),"first destruction latches stop");
        r.G.BTicks(240);double stopped=r.G.BPhase(0);Check(stopped*before>=0&&Math.Abs(stopped)>=Math.Abs(before),"return preserves original rotation direction");Near(stopped/(2*Math.PI),Math.Round(stopped/(2*Math.PI)),"full assembly returns to 2pi phase");
        var final=r.G.BMatrix(0,"panel-1");for(int k=0;k<16;k++)Near(final[k],initial[k],"unequal-height part matrix returns "+k);
        r.G.BTicks(300);Near(r.G.BPhase(0),stopped,"rebuilt outpost cannot rotate again");
        var time=new Room(mesh);time.G.BTicks(180*60+180);Check(time.G.BStopped(0)&&time.G.BStopped(1),"three-minute permanent stop");
        var armor=new Room(mesh);armor.G.BTicks(63);armor.G.BOpenBase(1);Check(armor.G.BStopped(0)&&!armor.G.BStopped(1),"opponent armor stops corresponding outpost only");
    }
    private static void ReceiverBoundaries(string mesh)
    {
        var r=new Room(mesh);r.G.BOwner(0,1);
        Check(!r.G.BReceiver(2,"side-a",17,12,true,"armorSide"),"12m/s equality is not above threshold");Check(r.G.BReceiver(2,"side-a",17,12.00001,true,"armorSide"),"17mm above threshold accepted");
        Check(!r.G.BReceiver(2,"side-a",17,22,true,"armorSide"),"same plate 17mm cooldown");Check(r.G.BReceiver(2,"side-b",17,22,true,"armorSide"),"other plate independent detector");
        r.G.BTicks(2);Check(!r.G.BReceiver(2,"side-a",17,22,true,"armorSide"),"under50ms rejected");r.G.BTicks(1);Check(r.G.BReceiver(2,"side-a",17,22,true,"armorSide"),"50ms accepts");
        Check(!r.G.BReceiver(2,"side-a",42,8,true,"armorSide"),"42mm equality rejected");Check(r.G.BReceiver(2,"side-a",42,8.00001,true,"armorSide"),"42mm detector separate from17mm");
        r.G.BTicks(11);Check(!r.G.BReceiver(2,"side-a",42,22,true,"armorSide"),"under200ms rejected");r.G.BTicks(1);Check(r.G.BReceiver(2,"side-a",42,22,true,"armorSide"),"200ms accepts");
        int hp=r.G.BHp(2);Check(!r.G.BReceiver(2,"back",17,22,false,"armorSide"),"back face no damage");Check(!r.G.BReceiver(2,"detector",42,22,true,"dartDetector"),"projectile cannot damage dart receiver");Check(!r.G.BReceiver(2,"light",17,22,true,"guideLight"),"guide light not armor");Check(r.G.BHp(2)==hp,"non-damage receivers preserve HP");
        var shield=new Room(mesh);Check(!shield.G.BRuleDamage(2,1,20),"fully owned outpost grants base defense");shield.G.BOwner(0,1);Check(shield.G.BRuleDamage(2,1,20),"closed armor does not add immunity");Near(shield.G.BOpen(0),0,"base still physically closed");shield.G.BOpenBase(0);shield.G.BTicks(30);Near(shield.G.BOpen(0),.5,"one-second nominal opening midpoint");shield.G.BTicks(30);Near(shield.G.BOpen(0),1,"opening completes");shield.G.BOwner(0,0);Check(!shield.G.BRuleDamage(2,1,20),"opened base can regain separate defense");
    }
    private static void FortressAndLogistics(string mesh)
    {
        var r=new Room(mesh);r.G.BTemporary(1,0);r.G.BPlace(2,1,0);r.G.BSetTick(180*60-1);r.G.BPlace(0,3,1);Check(!r.G.BReads(0,3,1),"enemy fortress unavailable before180s");r.G.BTicks(599);Check(r.G.BOpen(1)==0,"single robot requires full10sec");Check(r.G.BVulnerable(0),"attacking robot has100percent vulnerability");r.G.BTicks(1);Check(r.G.BStopped(0),"ten seconds triggers opening and stop");r.G.BTicks(60);Near(r.G.BOpen(1),1,"fortress opening complete");Check(!r.G.BVulnerable(0),"vulnerability ends after armor opens");
        var retain=new Room(mesh);retain.G.BOwner(1,0);retain.G.BSetTick(180*60);retain.G.BPlace(0,3,1);retain.G.BTicks(100);retain.G.BLeave(0);retain.G.BTicks(178);retain.G.BPlace(0,3,1);retain.G.BTicks(1);Check(retain.G.BProgress(0)==101,"reentry before3sec resumes");
        var expire=new Room(mesh);expire.G.BOwner(1,0);expire.G.BSetTick(180*60);expire.G.BPlace(0,3,1);expire.G.BTicks(100);expire.G.BLeave(0);expire.G.BTicks(179);expire.G.BPlace(0,3,1);expire.G.BTicks(1);Check(expire.G.BProgress(0)==1,"reentry at3sec resets before accumulating");
        var death=new Room(mesh);death.G.BOwner(1,0);death.G.BSetTick(180*60);death.G.BPlace(0,3,1);death.G.BTicks(80);death.G.BDead(0);death.G.BTicks(179);Check(death.G.BProgress(0)==80,"death pauses within3sec");death.G.BTicks(1);Check(death.G.BProgress(0)==0,"death expiry resets at3sec");
        var separate=new Room(mesh);separate.G.BOwner(1,0);separate.G.BSetTick(180*60);separate.G.BPlace(0,3,1);separate.G.BTicks(300);separate.G.BLeave(0);separate.G.BPlace(2,3,1);separate.G.BTicks(300);Check(separate.G.BOpen(1)==0&&separate.G.BProgress(2)==300,"two robots cannot add five seconds each into one opening timer");
        var log=new Room(mesh);log.G.BOwner(0,1);Check(log.G.BRuleDamage(2,1,5000),"base loses5000");var data=Dict(((object[])log.State()["logistics"])[0]);Near(Convert.ToDouble(data["coefficient"]),.75,"lambda follows current lost HP");Check(log.G.BReviveTarget(2,600)==800,"revival progress target divided bylambda");log.G.BSupplyHp(2,100);log.G.BTicks(60);Check(log.G.BPlayerHp(2)==130,"supply healing multiplied bylambda");
        log.G.BRuleDamage(2,1,3000);log.G.BPlace(2,2,1);log.G.BTicks(1);Check(log.G.BHomeBuff(2),"first own robot gets fortress buff");Check(log.G.BCooling(2)==105,"cold120 profile30+75 fortress bonus");Check(log.G.BReserve(0)==500,"reserve diagnosticcap500");int ammo=log.G.BAmmo(2);log.G.BTicks(60);Check(log.G.BAmmo(2)==ammo,"diagnostic reserve does not invent usable ammo");
        log.G.BPlace(0,2,1);log.G.BTicks(1);Check(log.G.BHomeBuff(2)&&!log.G.BHomeBuff(0),"existing first own activator retained");
        var pad=new Room(mesh);pad.G.BPlace(0,1,0);pad.G.BDisable(1,1000);Check(!pad.G.BReads(0,1,0),"dart disables corresponding outpost gainpoint");pad.G.BPlace(0,1,1);Check(pad.G.BReads(0,1,1),"central highland is not disabled by outpost dart event");
    }
    private static bool Event(Game g,string action,string kind,string mode,string id){return (bool)Dict(Json.DeserializeObject(Json.Serialize(g.CupReceiverEvent(action,1,kind,mode,0,id))))["accepted"];}
    private static void DartReceiver(string mesh)
    {
        var r=new Room(mesh);Check(Event(r.G,"gateOpening","base","fixed","open"),"trusted gate notification");Check(Event(r.G,"windowOpened","base","fixed","window"),"40sec window starts");Check(Event(r.G,"hit","base","fixed","hit1"),"fixed receiver damage bypasses defense");Check(r.G.BHp(3)==9800,"fixed event200 damage");Check(!Event(r.G,"hit","base","fixed","hit1"),"duplicate event id rejected");Check(!Event(r.G,"hit","base","fixed","hit2"),"2sec hold rejects next hit");r.G.BTicks(120);Check(Event(r.G,"hit","base","fixed","hit3"),"2sec boundary opens receiver");r.G.BTicks(2280);Check(!Event(r.G,"hit","base","fixed","late"),"40sec expiry stays closed");
        var moving=new Room(mesh);Event(moving.G,"gateOpening","base","random-moving","g");moving.G.BTicks(36);Event(moving.G,"windowOpened","base","random-moving","w");Event(moving.G,"released","base","random-moving","r1");moving.G.BTicks(36);Check(Event(moving.G,"hit","base","random-moving","h"),"600ms movement completes then hit valid");Check(moving.G.BHp(3)==9200,"moving target receiver800");moving.G.BTicks(60);Near(moving.G.BOpen(1),1,"moving receiver event opens base");
        var friendly=new Room(mesh);friendly.G.BTemporary(1,0);friendly.G.BRuleDamage(1,0,1000);Event(friendly.G,"gateOpening","outpost","fixed","fg");Event(friendly.G,"windowOpened","outpost","fixed","fw");Check(!Event(friendly.G,"hit","outpost","fixed","fh"),"rebuilt friendly tower rejects old opposing-home dart");
        var first=new Room(mesh);Event(first.G,"gateOpening","base","random-moving","g");first.G.BTicks(36);Event(first.G,"windowOpened","base","random-moving","w");Event(first.G,"released","base","random-moving","r1");int releasedAt=first.G.BTick;first.G.BTicks(300);Event(first.G,"released","base","random-moving","r2");Check(first.G.BFirstRelease(3)==releasedAt,"later release cannot replace first-release clock");first.G.BTicks(299);Check(!first.G.BDetectorWandering(3),"receiver stays settled before first ten-second deadline");first.G.BTicks(1);Check(first.G.BDetectorWandering(3),"wandering resumes at first release plus ten seconds");
        var delayed=new Room(mesh);Event(delayed.G,"gateOpening","base","end-moving","g");delayed.G.BTicks(36);Event(delayed.G,"windowOpened","base","end-moving","w");Event(delayed.G,"released","base","end-moving","r");double held=delayed.G.BDetectorOffset(3);delayed.G.BTicks(71);Near(delayed.G.BDetectorOffset(3),held,"end target does not move during first1.2seconds");Check(!Event(delayed.G,"hit","base","end-moving","early"),"pending target is not falsely declared settled");delayed.G.BTicks(1);Near(delayed.G.BDetectorOffset(3),held,"movement starts continuously at1.2second boundary");delayed.G.BTicks(35);Check(!delayed.G.BDetectorSettled(3),"600ms move not complete one tick early");delayed.G.BTicks(1);Check(delayed.G.BDetectorSettled(3),"end target completes after1.2plus0.6seconds");Check(Event(delayed.G,"hit","base","end-moving","valid"),"settled end target accepts trusted receiver event");Check(delayed.G.BHp(3)==8750,"end target1250 damage");
        Event(delayed.G,"gateOpening","base","fixed","fixed-reset");Near(delayed.G.BDetectorOffset(3),0,"fixed target resets to initial position");Check(delayed.G.BDetectorSettled(3),"fixed target reset is settled");
        var reset=new Room(mesh);Event(reset.G,"gateOpening","base","random-fixed","g");reset.G.BTicks(36);Event(reset.G,"windowOpened","base","random-fixed","w");Check(Math.Abs(reset.G.BDetectorOffset(3))<=.28,"random fixed slide stays in permitted range");reset.G.BTicks(40*60+36);Near(reset.G.BDetectorOffset(3),0,"window expiry returns target to initial position");
    }
    private static void PhysicalProjectiles(string mesh)
    {
        foreach(bool cover in new[]{false,true}) {
            var r=new Room(mesh,cover);var events=new List<Game.ShotEvent>();r.G.ShotEventSink=e=>events.Add(e);
            r.G.BShotSetup(0,4.5,0,0);r.G.BShotSetup(1,-8,-5,0);r.G.BShotSetup(2,-8,5,0);r.G.BShotSetup(3,8,5,0);
            r.G.Input(r.Tokens[0],1,0,0,true,false,false,5*Math.PI/180);r.G.BTicks(1);r.G.Input(r.Tokens[0],2,0,0,false,false,false,5*Math.PI/180);r.G.BTicks(4);
            var resolved=events.LastOrDefault(e=>e.kind=="resolved");Check(events.Any(e=>e.kind=="fired")&&resolved!=null,"normal Input emits and resolves actual projectile");
            foreach(var item in events)projectileEvents.Add(new {scenario=cover?"synthetic-source-solid-occlusion":"synthetic-source-open-receiver",testConstructed=true,gameEvent=item});
            Check(resolved.hit==!cover,cover?"same-source solid body occludes receiver":"actual triangle receiver scores");Check(resolved.structureId=="blue-outpost","contact names actual structure");Check(cover||resolved.contactNormalSpeed>8,"actual relative normal speed exported");physicsChecks+=4;
        }
    }
    private static int Main(string[] args)
    {
        Console.OutputEncoding=new UTF8Encoding(false);string folder=Path.Combine(Path.GetTempPath(),"whuga-building-rules-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(folder);
        try {string mesh=Flat(folder);Rotation(mesh);ReceiverBoundaries(mesh);FortressAndLogistics(mesh);DartReceiver(mesh);PhysicalProjectiles(mesh);
            var report=new {passed=true,checks,actualInputProjectileAssertions=physicsChecks,actualProjectilesThisExecution=2,receiverEventsAreNotProjectileEmissions=true,
                scope="Synthetic same-source geometry/state-event unit tests plus actual Game.Input projectile/collision integration. No algorithm worker, building R, dart flight or aerial control.",fixtureFolder=folder};
            if(args.Length>0){Directory.CreateDirectory(args[0]);File.WriteAllText(Path.Combine(args[0],"building-rules-result.json"),Json.Serialize(report),new UTF8Encoding(false));
                File.WriteAllText(Path.Combine(args[0],"building-projectile-events.jsonl"),String.Join("\n",projectileEvents.Select(x=>Json.Serialize(x)))+"\n",new UTF8Encoding(false));}
            Console.WriteLine("PASS "+checks+" building checks; actual Input/projectile assertions="+physicsChecks+"; remaining checks are explicit synthetic geometry/state-event unit tests.");return 0;
        }catch(Exception e){Console.WriteLine("FAIL "+e.GetType().FullName+": "+e.Message);Console.WriteLine(e.StackTrace);return 1;}
    }
}
