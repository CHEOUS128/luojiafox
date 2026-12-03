using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;
using System.Web.Script.Serialization;

// The former floating proxy boxes are replaced by the shared source mesh.
public sealed partial class Game
{
    private object[] CupStructureView()
    {
        return CupActualStructureView();
    }

    private int CupTokenContact(Ball b,ref double nearest)
    {
        lastCupContact=TraceCupBuildings(b,nearest);
        if(lastCupContact==null)return -1;nearest=lastCupContact.Fraction;return lastCupContact.Index;
    }
}

// Static geometry is shared verbatim with the browser. No world state from
// this catalog is an inference-worker input.
public sealed partial class Game
{
    internal sealed class CupAssetCatalog
    {
        internal byte[] Bytes;internal string MeshSha;
        internal readonly List<CupAssetBuilding> Buildings=new List<CupAssetBuilding>();
        internal static CupAssetCatalog Parse(byte[] bytes) {
            var root=CAObject(new JavaScriptSerializer {MaxJsonLength=128*1024*1024,RecursionLimit=128}.DeserializeObject(Encoding.UTF8.GetString(bytes)));
            if(CAText(root,"schema","")!="whuga-building-assets-v1")throw new InvalidDataException("建筑资产协议不正确。");
            var result=new CupAssetCatalog {Bytes=(byte[])bytes.Clone(),MeshSha=CAText(root,"staticMeshSha256","").ToLowerInvariant()};
            foreach(object raw in CAList(root,"buildings")) {
                var b=CAObject(raw);var building=new CupAssetBuilding {Id=CAText(b,"id",""),Kind=CAText(b,"kind",""),Home=(int)CANumber(b,"home",-1),Origin=CAVector(b,"origin",null)};
                if(building.Id.Length==0 || building.Home<0 || building.Home>1 || !new[]{"base","outpost"}.Contains(building.Kind))throw new InvalidDataException("建筑身份错误。");
                object value;if(b.TryGetValue("motionGroups",out value)) {
                    var groups=CAObject(value);if(groups.TryGetValue("outpostRotor",out value)) {
                        var rotor=CAObject(value);building.Axis=CAUnit(CAVector(rotor,"axis",new[]{0.0,1.0,0.0}));building.Pivot=CAVector(rotor,"pivot",new[]{0.0,0.0,0.0});
                    }
                }
                foreach(object pr in CAList(b,"parts")) {
                    var p=CAObject(pr);var part=new CupAssetPart {Id=CAText(p,"id",""),Group=CAText(p,"motionGroup","static"),Solid=CAFlag(p,"solid",true),
                        Vertices=CAList(p,"vertices").Cast<object>().Select(CAVector).ToArray(),Faces=CAList(p,"faces").Cast<object>().Select(CAIndices).ToArray(),Bind=CAMatrix(p,"bindMatrix")};
                    if(part.Id.Length==0 || building.Parts.Any(x=>x.Id==part.Id) || !new[]{"static","outpostRotor","baseArmor","dartSlide"}.Contains(part.Group))throw new InvalidDataException("建筑部件错误。");
                    foreach(var f in part.Faces)if(f.Length!=3 || f.Any(i=>i<0 || i>=part.Vertices.Length))throw new InvalidDataException("建筑三角面越界。");
                    if(p.TryGetValue("motion",out value)&&value!=null)part.OpenTranslation=CAVector(CAObject(value),"translation",null);
                    if(part.Group=="baseArmor" && part.OpenTranslation==null)throw new InvalidDataException("基地开甲缺少明确的游戏近似位移。");
                    part.RotorRadius=part.Vertices.Length==0?0:part.Vertices.Max(v=>Math.Sqrt(CADot(CACross(CASub(v,building.Pivot),building.Axis),CACross(CASub(v,building.Pivot),building.Axis))));
                    part.Bvh=CupBvh.Build(part,Enumerable.Range(0,part.Faces.Length).ToArray());building.Parts.Add(part);
                }
                foreach(object sr in CAList(b,"surfaces")) {
                    var s=CAObject(sr);var surface=new CupAssetSurface {Id=CAText(s,"id",""),Kind=CAText(s,"kind",""),Normal=CAUnit(CAVector(s,"normal",null)),OneSided=CAFlag(s,"oneSided",true)};
                    var part=building.Parts.FirstOrDefault(x=>x.Id==CAText(s,"partId",""));
                    if(part==null || surface.Id.Length==0 || !new[]{"armorSide","armorTop","dartDetector","guideLight","dartSensor"}.Contains(surface.Kind))throw new InvalidDataException("建筑受弹面错误。");
                    foreach(object fi in CAList(s,"faceIndices")) {int face=Convert.ToInt32(fi,CultureInfo.InvariantCulture);if(face<0 || face>=part.Faces.Length || part.Surfaces.ContainsKey(face))throw new InvalidDataException("受弹面三角索引错误。");part.Surfaces.Add(face,surface);}
                }
                if(result.Buildings.Any(x=>x.Kind==building.Kind && x.Home==building.Home))throw new InvalidDataException("建筑重复。");result.Buildings.Add(building);
            }
            if(result.Buildings.Count!=4)throw new InvalidDataException("需要两座基地和两座前哨站。");return result;
        }
    }
    internal sealed class CupAssetBuilding {internal string Id,Kind;internal int Home;internal double[] Origin,Axis=new[]{0.0,1.0,0.0},Pivot=new[]{0.0,0.0,0.0};internal readonly List<CupAssetPart> Parts=new List<CupAssetPart>();}
    internal sealed class CupAssetPart {internal string Id,Group;internal bool Solid;internal double[][] Vertices;internal int[][] Faces;internal double[] Bind,OpenTranslation;internal double RotorRadius;internal CupBvh Bvh;internal readonly Dictionary<int,CupAssetSurface> Surfaces=new Dictionary<int,CupAssetSurface>();}
    internal sealed class CupAssetSurface {internal string Id,Kind;internal double[] Normal;internal bool OneSided;}
    private static readonly object cupAssetLock=new object();private static CupAssetCatalog sharedCupCatalog;
    private readonly CupAssetCatalog cupAssetOverride;
    private CupAssetCatalog CupCatalog {get{return cupAssetOverride??LoadCupCatalog();}}
    private static CupAssetCatalog LoadCupCatalog() {
        lock(cupAssetLock) {
            if(sharedCupCatalog!=null)return sharedCupCatalog;byte[] bytes;
            using(var input=Assembly.GetExecutingAssembly().GetManifestResourceStream("buildings-v1.json")) {
                if(input!=null)using(var output=new MemoryStream()){input.CopyTo(output);bytes=output.ToArray();}
                else {string file=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"arena","buildings-v1.json");if(!File.Exists(file))throw new FileNotFoundException("缺少同源建筑资产 buildings-v1.json。",file);bytes=File.ReadAllBytes(file);}
            }
            return sharedCupCatalog=CupAssetCatalog.Parse(bytes);
        }
    }
    internal static byte[] CupAssetBytes(){return (byte[])LoadCupCatalog().Bytes.Clone();}
    internal static string CupStaticMeshSha256(){return LoadCupCatalog().MeshSha;}
    private sealed class CupBuildingRuntime
    {
        internal CupAssetBuilding Asset;internal double Phase,PreviousPhase,StopTarget,OpenAmount,PreviousOpenAmount,DetectorOffset,PreviousDetectorOffset;
        internal bool StopLatched;internal string StopReason="";internal int OpenStart=-1,MinimumHp;
        internal string OpenReason="",DetectorMode="fixed";internal int WindowEnd=-1,DetectionHoldUntil=-1,ReleaseAt=-1,FirstReleaseAt=-1,DetectorMoveStart=-1,DetectorMoveEnd=-1;
        internal double DetectorFrom,DetectorTo;internal bool DetectorWandering;internal int DartHits;
        internal readonly Dictionary<string,double> LastDetected=new Dictionary<string,double>();
    }
    private CupBuildingRuntime[] cupRuntime;
    private int cupRotationDirection=1;
    private int[] cupFortressProgress,cupFortressLastActive;
    private readonly int[] cupHomeFortressSlot={-1,-1};
    private readonly Random cupRandom=new Random();
    private readonly HashSet<string> cupReceiverEvents=new HashSet<string>();
    private CupBuildingContact lastCupContact;
    private sealed class CupBuildingContact {internal int Index,Face;internal string PartId,PanelId,Kind;internal double Fraction,NormalSpeed;internal bool Front;}
    private void ResetCupStructures()
    {
        if(mode!="outpost"){cupRuntime=null;return;}
        cupRotationDirection=cupRandom.Next(2)==0?-1:1;
        cupRuntime=new CupBuildingRuntime[4];
        for(int i=0;i<4;i++)cupRuntime[i]=new CupBuildingRuntime {Asset=CupCatalog.Buildings.Single(b=>b.Home==i%2&&b.Kind==(i<2?"outpost":"base")),MinimumHp=i<2?1000:10000};
        cupFortressProgress=new int[players.Length];cupFortressLastActive=Enumerable.Repeat(-100000,players.Length).ToArray();
        cupHomeFortressSlot[0]=cupHomeFortressSlot[1]=-1;
        cupReceiverEvents.Clear();
    }
    private void EnsureCupStructures(){if(mode=="outpost"&&cupRuntime==null)ResetCupStructures();}
    private static double CupRotationIntegral(double t){return t<=5?.08*Math.PI*t*t:2*Math.PI+.8*Math.PI*(t-5);}
    private void LatchCupStop(int home,string reason)
    {
        EnsureCupStructures();var state=cupRuntime[home];if(state.StopLatched)return;
        // Unequal source plate heights rule out a threefold 120-degree shortcut.
        state.StopLatched=true;state.StopReason=reason;double period=2*Math.PI;
        state.StopTarget=(cupRotationDirection>0?Math.Ceiling(state.Phase/period-1e-10):Math.Floor(state.Phase/period+1e-10))*period;
    }
    private void OpenCupArmor(int home,string reason)
    {EnsureCupStructures();var state=cupRuntime[2+home];if(state.OpenStart>=0)return;state.OpenStart=tick;state.OpenReason=reason;LatchCupStop(1-home,"opponent_base_armor");}
    private double CupLambda(int team){return mode=="outpost"?1-(10000-Math.Max(0,zones[2+team].BuildingHp))/20000.0:1;}
    private object[] CupLogisticsView(){return mode!="outpost"?new object[0]:Enumerable.Range(0,2).Select(team=>(object)new {team,coefficient=CupLambda(team),baseHp=zones[2+team].BuildingHp,baseMinHp=cupRuntime[2+team].MinimumHp}).ToArray();}
    private bool CupDefense(int index)
    {if(index<2)return false;Zone zone=zones[index],outpost=zones[zone.Home];return outpost.FullOwner==zone.Home&&outpost.Owner==zone.Home&&outpost.BuildingHp>0;}
    private bool CupFortressEligible(Player p,int home)
    {
        if(mode!="outpost"||p.Token==null||p.Hp<=0||p.Weak||zones[home].Owner==home)return false;
        return OnCupFloor(p,zones[2+home].Pads[1])&&(p.Team==home||tick>=180*Hz&&zones[home].Owner==p.Team);
    }
    // This is player-facing referee feedback, never an observation-worker input.
    // An inactive fortress still needs its own name and its missing prerequisite.
    private object CupObjectiveView(Player p)
    {
        if(mode!="outpost")return null;EnsureCupStructures();
        int pointZone=-1;string pointName="";
        for(int i=0;i<zones.Length;i++)foreach(var pad in zones[i].Pads)
            if(OnCupFloor(p,pad)){pointZone=i;pointName=pad.Name;}
        int enemy=1-p.Team;var armor=cupRuntime[2+enemy];
        bool atEnemyFortress=pointZone==2+enemy&&pointName=="堡垒";
        bool active=CupFortressEligible(p,enemy)&&armor.OpenStart<0;
        double progress=cupFortressProgress[p.Slot]/(double)Hz;
        int hold=Math.Max(0,3*Hz-(tick-cupFortressLastActive[p.Slot]));
        string status=armor.OpenAmount>=1?"open":armor.OpenStart>=0?"opening":
            p.Hp<=0||p.Weak?"unavailable":tick<180*Hz?"before_three_minutes":
            zones[enemy].Owner!=p.Team?"need_enemy_outpost":active?"activating":
            progress>0&&hold>0?"paused":"go_to_enemy_fortress";
        return new {pointZone,pointName,atEnemyFortress,status,progressSeconds=progress,
            remainingSeconds=Math.Max(0,10-progress),holdSeconds=hold/(double)Hz,
            unlockSeconds=Math.Max(0,180-tick/(double)Hz)};
    }
    private bool CupHomeBuff(Player p){return mode=="outpost"&&cupHomeFortressSlot[p.Team]==p.Slot&&CupFortressEligible(p,p.Team);}
    private bool CupEnemyVulnerable(Player p){return mode=="outpost"&&CupFortressEligible(p,1-p.Team)&&cupRuntime[3-p.Team].OpenAmount<1;}
    private int CupCoolingBonus(Player p){return CupHomeBuff(p)?Math.Min(75,(10000-cupRuntime[2+p.Team].MinimumHp)/80):0;}
    private int CupReserveCap(int team){return Math.Min(500,100+(10000-cupRuntime[2+team].MinimumHp)/15);}
    private void TickCupStructures()
    {
        if(mode!="outpost")return;EnsureCupStructures();
        for(int i=0;i<4;i++) {
            var state=cupRuntime[i];state.PreviousPhase=state.Phase;state.PreviousOpenAmount=state.OpenAmount;state.PreviousDetectorOffset=state.DetectorOffset;
            state.MinimumHp=Math.Min(state.MinimumHp,zones[i].BuildingHp);
            if(i<2) {
                if(tick>=180*Hz)LatchCupStop(i,"three_minutes");
                double delta=cupRotationDirection*(CupRotationIntegral(tick/(double)Hz)-CupRotationIntegral((tick-1)/(double)Hz));
                if(!state.StopLatched)state.Phase+=delta;
                else if(cupRotationDirection*(state.StopTarget-state.Phase)>1e-10)state.Phase=cupRotationDirection>0?Math.Min(state.StopTarget,state.Phase+delta):Math.Max(state.StopTarget,state.Phase+delta);
            }else state.OpenAmount=state.OpenStart<0?0:Math.Min(1,Math.Max(0,(tick-state.OpenStart)/(double)Hz));
            TickCupDetector(state);
        }
        for(int home=0;home<2;home++) {
            int slot=cupHomeFortressSlot[home];
            if(slot<0||!CupFortressEligible(players[slot],home))cupHomeFortressSlot[home]=players.Where(p=>p.Team==home&&CupFortressEligible(p,home)).Select(p=>p.Slot).DefaultIfEmpty(-1).First();
        }
        foreach(Player p in players) {
            if(tick-cupFortressLastActive[p.Slot]>=3*Hz)cupFortressProgress[p.Slot]=0;
            if(CupFortressEligible(p,1-p.Team)&&cupRuntime[3-p.Team].OpenStart<0) {
                cupFortressProgress[p.Slot]=Math.Min(10*Hz,cupFortressProgress[p.Slot]+1);cupFortressLastActive[p.Slot]=tick;
                if(cupFortressProgress[p.Slot]>=10*Hz)OpenCupArmor(1-p.Team,"enemy_fortress_ten_seconds");
            }else if(tick-cupFortressLastActive[p.Slot]>=3*Hz)cupFortressProgress[p.Slot]=0;
        }
    }
    private void StartCupDetectorMove(CupBuildingRuntime s,double target,int delay)
    {s.DetectorFrom=s.DetectorOffset;s.DetectorTo=Math.Max(-.28,Math.Min(.28,target));s.DetectorMoveStart=tick+delay;s.DetectorMoveEnd=s.DetectorMoveStart+36;}
    private double CupNewDetectorTarget(CupBuildingRuntime s)
    {double target;do{target=cupRandom.NextDouble()*.56-.28;}while(Math.Abs(target-s.DetectorOffset)<.02);return target;}
    private void TickCupDetector(CupBuildingRuntime s)
    {
        if(s.WindowEnd>=0&&tick>=s.WindowEnd){s.WindowEnd=-1;s.DetectorWandering=false;s.ReleaseAt=s.FirstReleaseAt=-1;StartCupDetectorMove(s,0,0);}
        if(s.DetectorMoveEnd>=0&&tick>=s.DetectorMoveStart) {
            double f=Math.Min(1,(tick-s.DetectorMoveStart)/36.0);s.DetectorOffset=s.DetectorFrom+(s.DetectorTo-s.DetectorFrom)*f;
            if(f>=1){s.DetectorMoveEnd=-1;if(s.DetectorWandering)StartCupDetectorMove(s,CupNewDetectorTarget(s),0);}
        }
        if(s.FirstReleaseAt>=0&&tick>=s.FirstReleaseAt+10*Hz&&(s.DetectorMode=="random-moving"||s.DetectorMode=="end-moving")) {
            s.ReleaseAt=s.FirstReleaseAt=-1;s.DetectorWandering=true;StartCupDetectorMove(s,CupNewDetectorTarget(s),0);
        }
    }
    // Receiver-only internal events. There is no dart/aerial seat, flight,
    // external trigger route or firing controller in this feature.
    internal object CupReceiverEvent(string action,int home,string kind,string targetMode,int attackingTeam,string eventId)
    {
        lock(gate) {
            if(mode!="outpost"||home<0||home>1||(kind!="base"&&kind!="outpost"))throw new ArgumentException("建筑事件目标错误。");
            EnsureCupStructures();int index=home+(kind=="base"?2:0);var s=cupRuntime[index];
            if(phase!="playing")return new {accepted=false,reason="not_playing"};
            if(attackingTeam!=1-home)return new {accepted=false,reason="wrong_attacking_team"};
            if(String.IsNullOrEmpty(eventId)||eventId.Length>128)throw new ArgumentException("建筑接收事件需要唯一编号。");
            if(!cupReceiverEvents.Add(eventId))return new {accepted=false,reason="duplicate_event"};
            if(action=="aerialImpact")return new {accepted=false,reason="aerial_contact_requirements_not_defined"};
            if(!new[]{"fixed","random-fixed","random-moving","end-moving"}.Contains(targetMode))throw new ArgumentException("飞镖接收目标模式错误。");
            if(kind=="outpost"&&targetMode!="fixed")throw new ArgumentException("前哨接收目标固定。");
            if(action=="gateOpening") {
                s.DetectorMode=targetMode;s.ReleaseAt=s.FirstReleaseAt=-1;s.DetectorWandering=targetMode=="random-moving"||targetMode=="end-moving";
                if(targetMode=="fixed"){s.DetectorMoveEnd=-1;s.DetectorOffset=0;s.PreviousDetectorOffset=0;}
                if(targetMode!="fixed")StartCupDetectorMove(s,CupNewDetectorTarget(s),0);
            }else if(action=="windowOpened"){s.WindowEnd=tick+40*Hz;s.DetectionHoldUntil=tick;}
            else if(action=="released") {
                if(s.WindowEnd<0||tick>=s.WindowEnd)return new {accepted=false,reason="window_closed"};
                s.ReleaseAt=tick;if(s.FirstReleaseAt<0)s.FirstReleaseAt=tick;s.DetectorWandering=false;
                if(s.DetectorMode=="random-moving"||s.DetectorMode=="end-moving")StartCupDetectorMove(s,CupNewDetectorTarget(s),s.DetectorMode=="end-moving"?72:0);
            }else if(action=="hit") {
                if(attackingTeam!=1-home||zones[index].FullOwner==attackingTeam||zones[index].BuildingHp<=0||s.WindowEnd<0||tick>=s.WindowEnd||tick<s.DetectionHoldUntil)return new {accepted=false,reason="inactive_receiver"};
                if(s.DetectorMode!="fixed"&&(s.DetectorMoveEnd>=0||s.DetectorWandering))return new {accepted=false,reason="receiver_moving"};
                int value=kind=="outpost"?1000:s.DetectorMode=="fixed"?200:s.DetectorMode=="random-fixed"?300:s.DetectorMode=="random-moving"?800:1250;
                if(!ApplyCupDamage(index,attackingTeam,value))return new {accepted=false,reason="damage_rejected"};
                s.DartHits++;s.DetectionHoldUntil=tick+2*Hz;zones[index].GainDisabledUntil=tick+30*Hz;
                if(kind=="base"&&(s.DetectorMode=="random-moving"||s.DetectorMode=="end-moving"||s.DartHits>=4))OpenCupArmor(home,"dart_receiver");
                if(s.DetectorMode=="random-fixed")StartCupDetectorMove(s,CupNewDetectorTarget(s),0);
                if(s.DetectorMode=="random-moving"||s.DetectorMode=="end-moving"){s.DetectorWandering=true;s.ReleaseAt=s.FirstReleaseAt=-1;StartCupDetectorMove(s,CupNewDetectorTarget(s),0);}
            }else throw new ArgumentException("未知建筑事件。");
            return new {accepted=true,receiverOnly=true};
        }
    }
    private double[] CupPartMatrix(int index,CupAssetPart part,double fraction)
    {
        var s=cupRuntime[index];double phase=s.PreviousPhase+(s.Phase-s.PreviousPhase)*fraction;
        double opened=s.PreviousOpenAmount+(s.OpenAmount-s.PreviousOpenAmount)*fraction;
        double slide=s.PreviousDetectorOffset+(s.DetectorOffset-s.PreviousDetectorOffset)*fraction;
        double[] motion=part.Group=="outpostRotor"?CARotate(s.Asset.Axis,s.Asset.Pivot,phase):part.Group=="baseArmor"?CATranslate(CAScale(part.OpenTranslation,opened)):
            part.Group=="dartSlide"?CATranslate(new[]{0.0,0.0,slide}):CAIdentity();
        return CAMultiply(CATranslate(s.Asset.Origin),CAMultiply(motion,part.Bind));
    }
    private object[] CupActualStructureView()
    {
        if(mode!="outpost")return new object[0];EnsureCupStructures();
        return Enumerable.Range(0,4).Select(i=>{
            var s=cupRuntime[i];var z=zones[i];bool rotating=i<2&&Math.Abs(s.Phase-s.PreviousPhase)>1e-12;
            return (object)new {id=s.Asset.Id,kind=s.Asset.Kind,home=z.Home,team=z.FullOwner,hp=z.BuildingHp,maxHp=z.IsBase?10000:z.DestroyedOnce?500:1000,
                alive=z.BuildingHp>0,@protected=CupDefense(i),defenseActive=CupDefense(i),armorOpen=s.OpenAmount>=1,armorOpening=s.OpenStart>=0&&s.OpenAmount<1,armorProgress=s.OpenAmount,
                armorReason=s.OpenReason,phaseYaw=s.Phase,rotationActive=rotating,rotationDirection=cupRotationDirection,rotationStopLatched=s.StopLatched,rotationStopReason=s.StopReason,
                reserveCapacityDiagnostic=z.IsBase?CupReserveCap(z.Home):0,reserveAmmoImplemented=false,
                detector=new {mode=s.DetectorMode,offset=s.DetectorOffset,moving=s.DetectorMoveEnd>=0&&tick>=s.DetectorMoveStart&&tick<s.DetectorMoveEnd,
                    waitingMove=s.DetectorMoveEnd>=0&&tick<s.DetectorMoveStart,windowOpen=s.WindowEnd>tick&&tick>=s.DetectionHoldUntil,
                    windowRemaining=Math.Max(0,s.WindowEnd-tick)/(double)Hz,receiverOnly=true},
                parts=s.Asset.Parts.Select(p=>new {id=p.Id,matrix=CupPartMatrix(i,p,1),visible=true,solid=p.Solid,damageable=z.BuildingHp>0&&p.Surfaces.Any(x=>x.Value.Kind=="armorSide"||x.Value.Kind=="armorTop")}).ToArray(),boxes=new object[0]};
        }).ToArray();
    }
    private CupBuildingContact TraceCupBuildings(Ball b,double maximum)
    {
        if(mode!="outpost")return null;EnsureCupStructures();CupBuildingContact best=null;
        var start=new[]{(b.X-50)*terrain.MetresX,b.Y,(b.Z-30)*terrain.MetresZ};
        var delta=new[]{b.Dx*terrain.MetresX,b.Dy,b.Dz*terrain.MetresZ};double limit=Math.Min(1,maximum);
        for(int index=0;index<4;index++) {
            var state=cupRuntime[index];
            foreach(var part in state.Asset.Parts) {
                if(part.Bvh==null||!part.Solid&&part.Surfaces.Count==0)continue;
                double travel=part.Group=="outpostRotor"?Math.Abs(state.Phase-state.PreviousPhase)*part.RotorRadius:
                    part.Group=="baseArmor"?Math.Abs(state.OpenAmount-state.PreviousOpenAmount)*Math.Sqrt(CADot(part.OpenTranslation,part.OpenTranslation)):
                    part.Group=="dartSlide"?Math.Abs(state.DetectorOffset-state.PreviousDetectorOffset):0;
                int pieces=Math.Max(1,Math.Min(256,(int)Math.Ceiling(travel/.001)));
                for(int piece=0;piece<pieces;piece++) {
                    double a=piece/(double)pieces,z=(piece+1)/(double)pieces;if(a>limit)break;
                    var m0=CupPartMatrix(index,part,a);var m1=CupPartMatrix(index,part,z);
                    var p0=CATransform(CAInverse(m0),CAAdd(start,CAScale(delta,a)));
                    var p1=CATransform(CAInverse(m1),CAAdd(start,CAScale(delta,z)));
                    double nearest=Math.Min(1,(limit-a)/(z-a));int face=-1;
                    part.Bvh.Trace(part,p0,CASub(p1,p0),ref nearest,ref face);if(face<0)continue;
                    double fraction=a+(z-a)*nearest;if(fraction>limit+1e-10)continue;
                    CupAssetSurface surface;part.Surfaces.TryGetValue(face,out surface);
                    var contact=new CupBuildingContact {Index=index,Face=face,PartId=part.Id,PanelId=surface==null?"":surface.Id,Kind=surface==null?"body":surface.Kind,Fraction=fraction};
                    if(surface!=null) {
                        var local=CAAdd(p0,CAScale(CASub(p1,p0),nearest));var matrix=CupPartMatrix(index,part,fraction);
                        var tri=part.Faces[face];var localNormal=CAUnit(CACross(CASub(part.Vertices[tri[1]],part.Vertices[tri[0]]),CASub(part.Vertices[tri[2]],part.Vertices[tri[0]])));
                        if(CADot(localNormal,surface.Normal)<0)localNormal=CAScale(localNormal,-1);
                        var normal=CANormal(matrix,localNormal);
                        var targetVelocity=CAScale(CASub(CATransform(m1,local),CATransform(m0,local)),Hz/(z-a));
                        var bulletVelocity=new[]{delta[0]*Hz,b.Vy+simulation.gravity*(1-fraction)/Hz,delta[2]*Hz};
                        contact.NormalSpeed=-CADot(CASub(bulletVelocity,targetVelocity),normal);contact.Front=!surface.OneSided||contact.NormalSpeed>0;
                    }
                    best=contact;limit=fraction;
                }
            }
        }
        return best;
    }
    private bool HitCupContact(CupBuildingContact hit,Ball ball)
    {
        if(hit==null)return false;
        ball.StructureId=cupRuntime[hit.Index].Asset.Id;ball.ReceiverId=hit.PanelId;ball.ContactNormalSpeed=hit.NormalSpeed;ball.ContactFraction=hit.Fraction;
        ball.BuildingReason="building_body";
        if(hit.Kind=="dartDetector"){ball.BuildingReason="dart_receiver_ignores_projectile";return false;}
        if(hit.Kind!="armorSide"&&hit.Kind!="armorTop")return false;
        if(!hit.Front){ball.BuildingReason="building_back_face";return false;}
        int diameter=ball.Diameter>0?ball.Diameter:(ball.Owner>=0&&ball.Owner<players.Length&&players[ball.Owner].Role==1?42:17);
        if(diameter!=17&&diameter!=42){ball.BuildingReason="unsupported_projectile";return false;}
        double threshold=diameter==42?8:12;
        if(hit.NormalSpeed<=threshold+1e-9){ball.BuildingReason="building_normal_speed";return false;}
        var state=cupRuntime[hit.Index];string detector=hit.PanelId+"/"+diameter;double now=(tick-1+hit.Fraction)/(double)Hz,last;
        if(state.LastDetected.TryGetValue(detector,out last)&&now-last<(diameter==42?.2:.05)-1e-10){ball.BuildingReason="building_detector_cooldown";return false;}
        state.LastDetected[detector]=now;
        if(zones[hit.Index].FullOwner==ball.Team){ball.BuildingReason="friendly_building";return false;}
        if(CupDefense(hit.Index)){ball.BuildingReason="building_defense";return false;}
        bool scored=ApplyCupDamage(hit.Index,ball.Team,diameter==42?200:20);ball.BuildingReason=scored?"armor":"destroyed_building";return scored;
    }
    private static Dictionary<string,object> CAObject(object value){var result=value as Dictionary<string,object>;if(result==null)throw new InvalidDataException("建筑对象不正确。");return result;}
    private static IList CAList(Dictionary<string,object> d,string key){object v;if(!d.TryGetValue(key,out v)||!(v is IList))throw new InvalidDataException("缺少建筑数组 "+key);return (IList)v;}
    private static string CAText(Dictionary<string,object> d,string key,string fallback){object v;return d.TryGetValue(key,out v)?Convert.ToString(v,CultureInfo.InvariantCulture):fallback;}
    private static double CANumber(Dictionary<string,object> d,string key,double fallback){object v;return d.TryGetValue(key,out v)?CAFinite(v):fallback;}
    private static double CAFinite(object v){double n=Convert.ToDouble(v,CultureInfo.InvariantCulture);if(double.IsNaN(n)||double.IsInfinity(n))throw new InvalidDataException("非有限建筑参数。");return n;}
    private static bool CAFlag(Dictionary<string,object> d,string key,bool fallback){object v;return d.TryGetValue(key,out v)?Convert.ToBoolean(v,CultureInfo.InvariantCulture):fallback;}
    private static double[] CAVector(object v){var list=v as IList;if(list==null || list.Count!=3)throw new InvalidDataException("建筑向量必须三项。");return list.Cast<object>().Select(CAFinite).ToArray();}
    private static double[] CAVector(Dictionary<string,object> d,string key,double[] fallback){object v;return d.TryGetValue(key,out v)?CAVector(v):fallback;}
    private static int[] CAIndices(object v){var list=v as IList;if(list==null)throw new InvalidDataException("建筑索引错误。");return list.Cast<object>().Select(x=>Convert.ToInt32(x,CultureInfo.InvariantCulture)).ToArray();}
    private static double[] CAMatrix(Dictionary<string,object> d,string key){object v;if(!d.TryGetValue(key,out v))return CAIdentity();var list=v as IList;if(list==null||list.Count!=16)throw new InvalidDataException("建筑矩阵必须16项。");return list.Cast<object>().Select(CAFinite).ToArray();}
    private static double[] CAIdentity(){return new[]{1.0,0.0,0.0,0.0,0.0,1.0,0.0,0.0,0.0,0.0,1.0,0.0,0.0,0.0,0.0,1.0};}
    private static double[] CAAdd(double[] a,double[] b){return new[]{a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
    private static double[] CASub(double[] a,double[] b){return new[]{a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
    private static double[] CAScale(double[] a,double s){return new[]{a[0]*s,a[1]*s,a[2]*s};}
    private static double CADot(double[] a,double[] b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    private static double[] CACross(double[] a,double[] b){return new[]{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
    private static double[] CAUnit(double[] v){if(v==null)throw new InvalidDataException("缺少建筑法向。");double n=Math.Sqrt(CADot(v,v));if(n<1e-12||double.IsNaN(n)||double.IsInfinity(n))throw new InvalidDataException("建筑法向错误。");return CAScale(v,1/n);}
    private static double[] CATransform(double[] m,double[] p){return new[]{m[0]*p[0]+m[4]*p[1]+m[8]*p[2]+m[12],m[1]*p[0]+m[5]*p[1]+m[9]*p[2]+m[13],m[2]*p[0]+m[6]*p[1]+m[10]*p[2]+m[14]};}
    private static double[] CAMultiply(double[] a,double[] b){var r=new double[16];for(int c=0;c<4;c++)for(int row=0;row<4;row++)for(int k=0;k<4;k++)r[c*4+row]+=a[k*4+row]*b[c*4+k];return r;}
    private static double[] CATranslate(double[] v){var m=CAIdentity();m[12]=v[0];m[13]=v[1];m[14]=v[2];return m;}
    private static double[] CARotate(double[] axis,double[] pivot,double angle){double x=axis[0],y=axis[1],z=axis[2],c=Math.Cos(angle),s=Math.Sin(angle),v=1-c;var m=new[]{x*x*v+c,y*x*v+z*s,z*x*v-y*s,0.0,x*y*v-z*s,y*y*v+c,z*y*v+x*s,0.0,x*z*v+y*s,y*z*v-x*s,z*z*v+c,0.0,0.0,0.0,0.0,1.0};var moved=CATransform(m,pivot);m[12]=pivot[0]-moved[0];m[13]=pivot[1]-moved[1];m[14]=pivot[2]-moved[2];return m;}
    private static double[] CAInverse(double[] m){double a=m[0],b=m[4],c=m[8],d=m[1],e=m[5],f=m[9],g=m[2],h=m[6],i=m[10],det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);if(Math.Abs(det)<1e-12)throw new InvalidDataException("建筑矩阵不可逆。");var n=new[]{(e*i-f*h)/det,(f*g-d*i)/det,(d*h-e*g)/det,0.0,(c*h-b*i)/det,(a*i-c*g)/det,(b*g-a*h)/det,0.0,(b*f-c*e)/det,(c*d-a*f)/det,(a*e-b*d)/det,0.0,0.0,0.0,0.0,1.0};var t=CATransform(n,new[]{m[12],m[13],m[14]});n[12]=-t[0];n[13]=-t[1];n[14]=-t[2];return n;}
    private static double[] CANormal(double[] m,double[] v){var n=CAInverse(m);return CAUnit(new[]{n[0]*v[0]+n[1]*v[1]+n[2]*v[2],n[4]*v[0]+n[5]*v[1]+n[6]*v[2],n[8]*v[0]+n[9]*v[1]+n[10]*v[2]});}
    internal sealed class CupBvh
    {
        internal double[] Min,Max;internal CupBvh Left,Right;internal int[] Faces;
        internal static CupBvh Build(CupAssetPart p,int[] faces){if(faces.Length==0)return null;var points=faces.SelectMany(i=>p.Faces[i].Select(v=>p.Vertices[v])).ToArray();var n=new CupBvh {Min=new[]{points.Min(v=>v[0]),points.Min(v=>v[1]),points.Min(v=>v[2])},Max=new[]{points.Max(v=>v[0]),points.Max(v=>v[1]),points.Max(v=>v[2])}};if(faces.Length<=8){n.Faces=faces;return n;}int axis=0;for(int k=1;k<3;k++)if(n.Max[k]-n.Min[k]>n.Max[axis]-n.Min[axis])axis=k;var sorted=faces.OrderBy(i=>p.Faces[i].Average(v=>p.Vertices[v][axis])).ToArray();n.Left=Build(p,sorted.Take(sorted.Length/2).ToArray());n.Right=Build(p,sorted.Skip(sorted.Length/2).ToArray());return n;}
        private bool Bounds(double[] p,double[] d,double maximum){double lo=0,hi=Math.Min(1,maximum);for(int k=0;k<3;k++){if(Math.Abs(d[k])<1e-14){if(p[k]<Min[k]-1e-8||p[k]>Max[k]+1e-8)return false;continue;}double a=(Min[k]-p[k])/d[k],b=(Max[k]-p[k])/d[k];lo=Math.Max(lo,Math.Min(a,b));hi=Math.Min(hi,Math.Max(a,b));if(lo>hi+1e-10)return false;}return true;}
        internal void Trace(CupAssetPart p,double[] start,double[] delta,ref double nearest,ref int face){if(!Bounds(start,delta,nearest))return;if(Faces==null){if(Left!=null)Left.Trace(p,start,delta,ref nearest,ref face);if(Right!=null)Right.Trace(p,start,delta,ref nearest,ref face);return;}foreach(int i in Faces){var f=p.Faces[i];var a=p.Vertices[f[0]];var e1=CASub(p.Vertices[f[1]],a);var e2=CASub(p.Vertices[f[2]],a);var h=CACross(delta,e2);double det=CADot(e1,h);if(Math.Abs(det)<1e-12)continue;double inv=1/det;var from=CASub(start,a);double u=CADot(from,h)*inv;if(u< -1e-8||u>1+1e-8)continue;var q=CACross(from,e1);double v=CADot(delta,q)*inv;if(v< -1e-8||u+v>1+1e-8)continue;double hit=CADot(e2,q)*inv;if(hit< -1e-9||hit>nearest+1e-10||hit>1)continue;nearest=Math.Max(0,hit);face=i;}}
    }
}
