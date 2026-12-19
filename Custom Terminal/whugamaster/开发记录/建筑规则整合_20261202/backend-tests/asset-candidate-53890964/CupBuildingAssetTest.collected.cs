using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

public sealed partial class Game
{
    internal static CupAssetCatalog SCatalog(){return LoadCupCatalog();}
    internal void STicks(int count){for(int i=0;i<count;i++)Step();}
    internal double SPhase(int index){return cupRuntime[index].Phase;}
    internal double SStopDistance(int index){return Math.Abs(cupRuntime[index].StopTarget-cupRuntime[index].Phase);}
    internal void SOpen(int home){OpenCupArmor(home,"test-constructed-open-event");}
    internal void SLoseBaseHp(int home,int lost){zones[home].Owner=1-home;zones[home].Charge[1-home]=300;HitCupBuilding(2+home,new Ball {Team=1-home,Owner=1-home,Value=lost});}
    internal void SFirstDestroy(int home){zones[home].Owner=1-home;zones[home].Charge[1-home]=300;HitCupBuilding(home,new Ball {Team=1-home,Owner=1-home,Value=1000});}
    internal double[] SMatrix(int index,CupAssetPart part){return CupPartMatrix(index,part,1);}
    internal void SView(int index)
    {
        var b=cupRuntime[index].Asset;var p=players[0];double offset=index<2?(index==0?-2.5:2.5):(b.Home==0?3.2:-3.2);
        p.X=50+(b.Origin[0]+offset)/terrain.MetresX;p.Z=30+b.Origin[2]/terrain.MetresZ;p.Y=Surface(p.X,p.Z);
        p.Yaw=offset>0?Math.PI:0;p.Pitch=5*Math.PI/180+Math.Atan2(b.Origin[1]+(index<2?.85:.75)-p.Y-p.Eye,Math.Abs(offset));p.BodyYaw=p.Yaw;
    }
    internal object SProbe(int index,CupAssetPart part,int face,double offset)
    {
        var f=part.Faces[face];var a=part.Vertices[f[0]];var b=part.Vertices[f[1]];var c=part.Vertices[f[2]];var receiver=part.Surfaces[face];
        var point=new[]{(a[0]+b[0]+c[0])/3,(a[1]+b[1]+c[1])/3,(a[2]+b[2]+c[2])/3};
        var normal=CAUnit(CACross(CASub(b,a),CASub(c,a)));if(CADot(normal,receiver.Normal)<0)normal=CAScale(normal,-1);
        var matrix=CupPartMatrix(index,part,1);point=CATransform(matrix,point);normal=CANormal(matrix,normal);
        var start=CAAdd(point,CAScale(normal,offset));var velocity=CAScale(normal,-22);double dt=1.0/60;
        // Diagnostic segment on real asset geometry. This does not create a
        // fired projectile or claim independent CAD semantic validation.
        var ball=new Ball {X=50+start[0]/terrain.MetresX,Y=start[1],Z=30+start[2]/terrain.MetresZ,
            Dx=velocity[0]*dt/terrain.MetresX,Dy=velocity[1]*dt-.5*simulation.gravity*dt*dt,Dz=velocity[2]*dt/terrain.MetresZ,
            Vy=velocity[1]-simulation.gravity*dt,Diameter=17,Team=1-zones[index].FullOwner,Owner=1-zones[index].FullOwner};
        var contact=TraceCupBuildings(ball,1);
        return new {expectedStructure=cupRuntime[index].Asset.Id,expectedReceiver=receiver.Id,expectedKind=receiver.Kind,partId=part.Id,face,offset,
            found=contact!=null,actualStructure=contact==null?"":cupRuntime[contact.Index].Asset.Id,
            actualPartId=contact==null?"":contact.PartId,actualFace=contact==null?-1:contact.Face,
            actualReceiver=contact==null?"":contact.PanelId,actualKind=contact==null?"":contact.Kind,
            worldTarget=point,worldOutwardNormal=normal,worldStart=start,worldDelta=new[]{ball.Dx*terrain.MetresX,ball.Dy,ball.Dz*terrain.MetresZ},
            front=contact!=null&&contact.Front,normalSpeed=contact==null?0:contact.NormalSpeed,
            exactReceiver=contact!=null&&contact.Index==index&&contact.PanelId==receiver.Id};
    }
    internal object SGroundVisibility(int index,CupAssetPart part,int face,double radius,double angle,bool low)
    {
        players[0].Low=low;
        var asset=cupRuntime[index].Asset;var tri=part.Faces[face];var a=part.Vertices[tri[0]];var b=part.Vertices[tri[1]];var c=part.Vertices[tri[2]];
        var local=new[]{(a[0]+b[0]+c[0])/3,(a[1]+b[1]+c[1])/3,(a[2]+b[2]+c[2])/3};var matrix=CupPartMatrix(index,part,1);var target=CATransform(matrix,local);
        var receiver=part.Surfaces[face];var localNormal=CAUnit(CACross(CASub(b,a),CASub(c,a)));if(CADot(localNormal,receiver.Normal)<0)localNormal=CAScale(localNormal,-1);
        var normal=CANormal(matrix,localNormal);double x=asset.Origin[0]+radius*Math.Cos(angle),z=asset.Origin[2]+radius*Math.Sin(angle);
        double bx=50+x/terrain.MetresX,bz=30+z/terrain.MetresZ,floor=terrain.Ground(bx,bz),landing;
        bool standable=bx>=0&&bx<=100&&bz>=0&&bz<=60&&!double.IsInfinity(floor)&&terrain.CanStand(bx,bz,floor,players[0].Height,out landing);
        if(standable)standable=CupHasVehicleRoom(new Hull(players[0],bx,bz,floor,players[0].Height,Math.Atan2(target[2]-z,target[0]-x),terrain));
        var start=new[]{x,double.IsInfinity(floor)?0:floor+players[0].Eye,z};bool front=CADot(CASub(target,start),normal)<-1e-8;
        CupBuildingContact contact=null;double terrainContact=1;
        if(standable&&front) {
            // This is a static visibility segment, not a 60Hz ballistic step.
            // Freeze pose endpoints solely inside this test accessor and restore.
            var previous=cupRuntime.Select(s=>new[]{s.PreviousPhase,s.PreviousOpenAmount,s.PreviousDetectorOffset}).ToArray();
            try {
                foreach(var s in cupRuntime){s.PreviousPhase=s.Phase;s.PreviousOpenAmount=s.OpenAmount;s.PreviousDetectorOffset=s.DetectorOffset;}
                var delta=CAScale(CASub(target,start),1.00001);var ball=new Ball {X=bx,Y=start[1],Z=bz,Dx=delta[0]/terrain.MetresX,Dy=delta[1],Dz=delta[2]/terrain.MetresZ,Vy=delta[1]*Hz};
                terrainContact=terrain.FirstTokenContact(ball.X,ball.Y,ball.Z,ball.Dx,ball.Dy,ball.Dz);contact=TraceCupBuildings(ball,terrainContact);
            }finally {for(int i=0;i<cupRuntime.Length;i++){cupRuntime[i].PreviousPhase=previous[i][0];cupRuntime[i].PreviousOpenAmount=previous[i][1];cupRuntime[i].PreviousDetectorOffset=previous[i][2];}}
        }
        return new {test="static-visibility-not-ballistic",expectedStructure=asset.Id,expectedReceiver=receiver.Id,face,radius,angleRadians=angle,
            posture=low?"low":"standing",eyeHeight=players[0].Eye,bodyHeight=players[0].Height,
            standable,front,viewer=start,target,normal,terrainContact=standable&&front&&!double.IsInfinity(terrainContact)?(double?)terrainContact:null,
            actualStructure=contact==null?"":cupRuntime[contact.Index].Asset.Id,actualPartId=contact==null?"":contact.PartId,actualFace=contact==null?-1:contact.Face,
            actualReceiver=contact==null?"":contact.PanelId,actualKind=contact==null?"":contact.Kind,
            visible=contact!=null&&contact.Index==index&&contact.PanelId==receiver.Id&&front};
    }
}

internal static class CupBuildingAssetTest
{
    private static readonly JavaScriptSerializer Json=new JavaScriptSerializer {MaxJsonLength=64*1024*1024,RecursionLimit=128};
    private static int checks;
    private static void Check(bool ok,string label){if(!ok)throw new Exception(label);checks++;}
    private static string Hash(byte[] bytes){using(var h=SHA256.Create())return BitConverter.ToString(h.ComputeHash(bytes)).Replace("-","").ToLowerInvariant();}
    private static string HashFile(string file){using(var input=File.OpenRead(file))using(var h=SHA256.Create())return BitConverter.ToString(h.ComputeHash(input)).Replace("-","").ToLowerInvariant();}
    private static Dictionary<string,object> Dict(object value){return (Dictionary<string,object>)value;}
    private static object[] Array(object value){return (object[])value;}
    private sealed class Room
    {
        internal readonly Game G;internal readonly string[] Tokens=new string[4];
        internal Room(string mesh){G=new Game("outpost",()=>0,new ArenaTerrain(mesh),4);for(int i=0;i<4;i++)Tokens[i]=G.Join(i<2?1:3,i%2);}
        internal object State(){return Json.DeserializeObject(Json.Serialize(G.State(Tokens[0])));}
    }
    private static void SaveState(string directory,string name,Room room,string assetSha,string explanation,List<object> entries)
    {
        if(directory==null)return;
        string file=Path.Combine(directory,name+".json");
        var wrapper=new {schema="whuga-constructed-building-state-v1",testConstructed=true,notNaturalMatchMeasurement=true,scenario=name,
            explanation,assetSha256=assetSha,staticMeshSha256=Game.CupStaticMeshSha256(),newProjectileEmissions=0,state=room.State()};
        File.WriteAllText(file,Json.Serialize(wrapper),new UTF8Encoding(false));entries.Add(new {scenario=name,file=Path.GetFileName(file),sha256=HashFile(file),testConstructed=true});
    }
    private static List<object> Snapshots(string mesh,string directory,string assetSha)
    {
        var entries=new List<object>();if(directory!=null)Directory.CreateDirectory(directory);
        var r=new Room(mesh);r.G.SView(0);SaveState(directory,"outpost-0s",r,assetSha,"Actual asset, constructed stationary viewer; initial assembly pose.",entries);
        r.G.STicks(300);r.G.SView(0);SaveState(directory,"outpost-5s",r,assetSha,"Actual asset after five seconds of the production ramp; no inference worker.",entries);
        r.G.STicks(60);var catalog=Game.SCatalog();var building=catalog.Buildings.Single(b=>b.Home==0&&b.Kind=="outpost");
        // Save the true initial target matrices separately: the six-second pose
        // is deliberately not used as the expected stop pose.
        var initial=new Room(mesh);var initialMatrices=building.Parts.ToDictionary(p=>p.Id,p=>initial.G.SMatrix(0,p));
        // The common three-arm support must travel with its plates. Returning
        // to the initial pose alone would not detect an accidentally static
        // support, so also check a non-integral-turn pose at six seconds.
        foreach(var station in catalog.Buildings.Where(b=>b.Kind=="outpost")) {
            int index=station.Home;var frame=station.Parts.SingleOrDefault(p=>p.Id=="rotor-frame");
            Check(frame!=null&&frame.Group=="outpostRotor","common support belongs to the rotor "+station.Id);
            var moved=r.G.SMatrix(index,frame);var start=initial.G.SMatrix(index,frame);
            Check(moved.Zip(start,(a,b)=>Math.Abs(a-b)).Max()>1e-4,"common support actually moves at six seconds "+station.Id);
            foreach(var part in station.Parts.Where(p=>p.Group=="outpostRotor"))
                Check(moved.Zip(r.G.SMatrix(index,part),(a,b)=>Math.Abs(a-b)).Max()<1e-8,"baked rotor parts share one rigid motion "+station.Id+"/"+part.Id);
            foreach(var part in station.Parts.Where(p=>p.Group=="static"))
                Check(r.G.SMatrix(index,part).Zip(initial.G.SMatrix(index,part),(a,b)=>Math.Abs(a-b)).Max()<1e-8,"static outpost component stays fixed "+station.Id+"/"+part.Id);
        }
        SaveState(directory,"outpost-before-stop",r,assetSha,"At six seconds, before an explicitly injected destruction/capture rule event.",entries);
        r.G.SFirstDestroy(0);int count=0;while(r.G.SStopDistance(0)>.06&&count++<300)r.G.STicks(1);
        Check(count<300,"stop returns within one nominal revolution");r.G.SView(0);
        SaveState(directory,"outpost-near-stop",r,assetSha,"Constructed destruction event; still returning in the original direction toward the full 2pi initial assembly phase.",entries);
        r.G.STicks(3);double maximum=0;
        foreach(var part in building.Parts){var actual=r.G.SMatrix(0,part);for(int k=0;k<16;k++)maximum=Math.Max(maximum,Math.Abs(actual[k]-initialMatrices[part.Id][k]));}
        Check(maximum<1e-8,"actual unequal-height tilted assembly returns to initial matrices");r.G.SView(0);
        SaveState(directory,"outpost-stopped",r,assetSha,"Rebuilt 500HP outpost, permanently latched stop. All actual part matrices match original assembly within1e-8.",entries);
        var baseRoom=new Room(mesh);baseRoom.G.SView(2);SaveState(directory,"base-closed",baseRoom,assetSha,"Actual base asset, default closed cover; defense is independently active.",entries);
        baseRoom.G.SOpen(0);baseRoom.G.STicks(30);baseRoom.G.SView(2);SaveState(directory,"base-half-open",baseRoom,assetSha,"Explicit test open event; one-second linear 0.18m radial translation at its midpoint, a declared game approximation.",entries);
        baseRoom.G.STicks(30);baseRoom.G.SView(2);SaveState(directory,"base-open",baseRoom,assetSha,"Cover fully translated; independent defense may still be active. Not an extra immunity switch.",entries);
        baseRoom.G.SLoseBaseHp(0,8000);baseRoom.G.SView(2);SaveState(directory,"low-lambda",baseRoom,assetSha,"Explicit rule-event damage; base2000HP and logistic coefficient0.6. No algorithm or automatic fire.",entries);
        return entries;
    }
    private static List<object> BaseVisibility(string mesh)
    {
        var results=new List<object>();var catalog=Game.SCatalog();
        for(int index=2;index<4;index++)foreach(bool opened in new[]{false,true})foreach(bool low in opened?new[]{false}:new[]{false,true}) {
            var room=new Room(mesh);if(opened){room.G.SOpen(index%2);room.G.STicks(61);}
            var building=catalog.Buildings.Single(b=>b.Kind=="base"&&b.Home==index%2);
            foreach(var part in building.Parts)foreach(var group in part.Surfaces.Where(p=>p.Value.Kind=="armorSide").GroupBy(p=>p.Value.Id)) {
                var rows=new List<object>();var visible=new List<object>();int tested=0,valid=0;
                var faces=group.Select(p=>p.Key).OrderByDescending(f=>{
                    var t=part.Faces[f];var a=part.Vertices[t[0]];var b=part.Vertices[t[1]];var c=part.Vertices[t[2]];
                    var u=new[]{b[0]-a[0],b[1]-a[1],b[2]-a[2]};var v=new[]{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
                    return Math.Pow(u[1]*v[2]-u[2]*v[1],2)+Math.Pow(u[2]*v[0]-u[0]*v[2],2)+Math.Pow(u[0]*v[1]-u[1]*v[0],2);
                }).Take(3).ToArray();
                foreach(double radius in new[]{1.0,1.6,2.4})for(int degrees=0;degrees<360;degrees+=10)foreach(int face in faces) {
                    object row=room.G.SGroundVisibility(index,part,face,radius,degrees*Math.PI/180,low);var data=Dict(Json.DeserializeObject(Json.Serialize(row)));tested++;
                    if((bool)data["standable"]&&(bool)data["front"]){valid++;if(rows.Count<6)rows.Add(row);}
                    if((bool)data["visible"]&&visible.Count<6)visible.Add(row);
                }
                results.Add(new {structure=building.Id,receiver=group.Key,armorOpened=opened,posture=low?"low":"standing",testedViews=tested,standableFrontViews=valid,
                    anyVisible=visible.Count>0,visibleExamples=visible,blockedExamples=rows,
                    limitation="Ground-camera static visibility / first-contact segments; not a hit-rate or ballistic accuracy experiment."});
            }
        }
        return results;
    }
    private static int Main(string[] args)
    {
        Console.OutputEncoding=new UTF8Encoding(false);string output=args.Length>1?args[1]:null;
        try {
            byte[] bytes=Game.CupAssetBytes();string assetSha=Hash(bytes);var raw=Dict(Json.DeserializeObject(Encoding.UTF8.GetString(bytes)));var catalog=Game.SCatalog();
            string mesh=args.Length>0?args[0]:Path.Combine(Environment.CurrentDirectory,"arena","game-cup-static.mesh");
            Check(File.Exists(mesh),"same-source static court exists");Check(HashFile(mesh)==Game.CupStaticMeshSha256(),"static court matches embedded catalog hash");
            var summaries=new List<object>();
            foreach(var building in catalog.Buildings) {
                var surfaces=building.Parts.SelectMany(p=>p.Surfaces.Values).GroupBy(s=>s.Id).Select(g=>g.First()).ToArray();
                Check(surfaces.Count(s=>s.Kind=="armorSide")==3,"three side receivers "+building.Id);
                Check(surfaces.Count(s=>s.Kind=="armorTop")== (building.Kind=="base"?3:0),"top receiver count "+building.Id);
                Check(surfaces.Any(s=>s.Kind=="dartDetector")&&surfaces.Any(s=>s.Kind=="guideLight"),"detector and guide light explicitly separated "+building.Id);
                summaries.Add(new {building.Id,building.Kind,building.Home,parts=building.Parts.Count,surfaces=surfaces.Select(s=>new {s.Id,s.Kind}).ToArray(),axis=building.Axis});
            }
            var sourceParts=new Dictionary<string,Dictionary<string,object>>();
            foreach(object br in Array(raw["buildings"]))foreach(object pr in Array(Dict(br)["parts"]))sourceParts.Add((string)Dict(br)["id"]+"/"+(string)Dict(pr)["id"],Dict(pr));
            var room=new Room(mesh);var probes=new List<object>();var receivers=new List<object>();
            for(int index=0;index<4;index++) {
                var building=catalog.Buildings.Single(b=>b.Home==index%2&&b.Kind==(index<2?"outpost":"base"));
                foreach(var part in building.Parts)foreach(var group in part.Surfaces.GroupBy(p=>p.Value.Id)) {
                    bool near=false,far=false;int[] faces=group.Select(p=>p.Key).ToArray();
                    foreach(int face in faces.Where((f,i)=>i%Math.Max(1,faces.Length/8)==0).Take(9))foreach(double distance in new[]{.005,.25}) {
                        object probe=room.G.SProbe(index,part,face,distance);var data=Dict(Json.DeserializeObject(Json.Serialize(probe)));
                        string hitPart=(string)data["actualStructure"]+"/"+(string)data["actualPartId"];int hitFace=Convert.ToInt32(data["actualFace"]);
                        if(hitFace>=0&&sourceParts.ContainsKey(hitPart)){
                            var sourcePart=sourceParts[hitPart];data["actualMaterialId"]=Array(sourcePart["faceMaterials"])[hitFace];
                            data["actualSourceRecords"]=Array(sourcePart["sourceRecords"]).Where(x=>Convert.ToInt32(Dict(x)["firstFace"])<=hitFace&&hitFace<Convert.ToInt32(Dict(x)["firstFace"])+Convert.ToInt32(Dict(x)["faceCount"])).ToArray();
                        }
                        probes.Add(data);
                        if((bool)data["exactReceiver"]&&(bool)data["front"]){if(distance<.01)near=true;else far=true;}
                    }
                    var receiver=group.First().Value;
                    receivers.Add(new {structure=building.Id,receiver=receiver.Id,kind=receiver.Kind,nearExactReceiver=near,farUnoccludedReceiver=far,
                        meaning="Diagnostic segments on current asset triangles; far blockage is reported, not erased."});
                    if(receiver.Kind=="armorSide"||receiver.Kind=="armorTop")Check(near,"actual armor region has reachable front triangle "+building.Id+"/"+receiver.Id);
                }
            }
            var receiverData=receivers.Select(x=>Dict(Json.DeserializeObject(Json.Serialize(x)))).ToArray();
            bool outpostFarPassed=receiverData.Where(x=>((string)x["structure"]).EndsWith("outpost")&&(string)x["kind"]=="armorSide").All(x=>(bool)x["farUnoccludedReceiver"]);
            var baseVisibility=BaseVisibility(mesh);var baseRows=baseVisibility.Select(x=>Dict(Json.DeserializeObject(Json.Serialize(x)))).ToArray();
            bool baseOpenPassed=baseRows.Where(x=>(bool)x["armorOpened"]).All(x=>(bool)x["anyVisible"]);
            bool baseClosedPassed=baseRows.Where(x=>!(bool)x["armorOpened"]).All(x=>!(bool)x["anyVisible"]);
            var snapshots=Snapshots(mesh,output==null?null:Path.Combine(output,"snapshots"),assetSha);bool passed=outpostFarPassed&&baseOpenPassed&&baseClosedPassed;
            var report=new {passed,checks,outpostFarCoveragePassed=outpostFarPassed,baseOpenVisibilityPassed=baseOpenPassed,baseClosedShieldingPassed=baseClosedPassed,baseVisibility,
                assetSha256=assetSha,assetBytes=bytes.Length,staticMeshSha256=Game.CupStaticMeshSha256(),
                surfaceReviewStatus=raw.ContainsKey("surfaceReviewStatus")?raw["surfaceReviewStatus"]:"not_declared",buildings=summaries,receivers,probes,snapshots,
                newProjectileEmissions=0,algorithmWorkerRuns=0,notNaturalMatchMeasurement=true,
                limitations=new[]{"Current asset metadata supplies surface identities; this is not independent CAD/official dimension validation.",
                    "Probe segments are collision diagnostics, not newly fired projectiles or an accuracy benchmark.","Snapshots are explicitly constructed states for rendering inspection, not natural match captures.","No building R or dart/aerial flight/controller is connected."}};
            if(output!=null){Directory.CreateDirectory(output);File.WriteAllText(Path.Combine(output,"building-asset-detailed-result.json"),Json.Serialize(report),new UTF8Encoding(false));}
            Console.WriteLine((passed?"PASS ":"FAIL ")+checks+" local actual-asset checks; outside outpost="+outpostFarPassed+"; base open="+baseOpenPassed+"; base closed="+baseClosedPassed+"; receiver diagnostic segments="+probes.Count+"; constructed snapshots="+snapshots.Count+"; emitted projectiles=0");return passed?0:1;
        }catch(Exception e){Console.WriteLine("FAIL "+e.GetType().FullName+": "+e.Message);Console.WriteLine(e.StackTrace);return 1;}
    }
}
