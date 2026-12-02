using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text;
using System.Web.Script.Serialization;

// Deliberately simple wall/opening fixtures isolate vehicle exclusion from
// scoring. No sensor or aim input is produced by this test.
internal static class CupVehicleContactTest
{
    private const BindingFlags Flags=BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic;
    private static int checks;
    private static void Check(bool ok,string why){checks++;if(!ok)throw new Exception(why);}
    private static double[][] Wall(double x,double y0,double y1,double z0,double z1)
    {return new[]{new[]{x,y0,z0},new[]{x,y1,z0},new[]{x,y1,z1},new[]{x,y0,z1}};}
    private static object Part(string id,double[][] vertices)
    {return new {id,motionGroup="static",solid=true,vertices,faces=new[]{new[]{0,1,2},new[]{0,2,3}}};}
    private static void Flat(string file)
    {
        using(var w=new BinaryWriter(File.Create(file))) {
            w.Write(Encoding.ASCII.GetBytes("RMUF27V1"));w.Write(4);w.Write(6);w.Write(1);w.Write(1);
            foreach(var p in new[]{new[]{-14,0,-8},new[]{14,0,-8},new[]{14,0,8},new[]{-14,0,8}}){foreach(int v in p)w.Write((short)(v*1024));w.Write((short)0);w.Write((long)0);}
            foreach(int v in new[]{0,2,1,0,3,2})w.Write(v);w.Write(0);
        }
    }
    private static void Main()
    {
        var half=new[]{1.0,1.0,1.0};
        Check(Game.CupTriangleBox(new[]{0.0,0.0,0.0},new[]{2.0,0.0,0.0},new[]{0.0,2.0,0.0},half),"triangle crossing body");
        Check(!Game.CupTriangleBox(new[]{2.0,2.0,0.0},new[]{3.0,2.0,0.0},new[]{2.0,3.0,0.0},half),"triangle outside corner");
        Check(!Game.CupTriangleBox(new[]{0.0,0.0,2.0},new[]{2.0,0.0,2.0},new[]{0.0,2.0,2.0},half),"triangle above box");
        var buildings=new List<object>();
        for(int i=0;i<4;i++)buildings.Add(new {id="fixture-"+i,kind=i<2?"outpost":"base",home=i%2,origin=new[]{i==0?0.0:40+i*10.0,0.0,0.0},
            parts=new[]{Part("left",Wall(0,.01,2,-2,-.7)),Part("right",Wall(0,.01,2,.7,2)),Part("roof",Wall(0,1.5,2,-.7,.7))},surfaces=new object[0]});
        var bytes=Encoding.UTF8.GetBytes(new JavaScriptSerializer().Serialize(new{schema="whuga-building-assets-v1",staticMeshSha256="fixture",buildings}));
        string temp=Path.Combine(Path.GetTempPath(),"whuga-building-vehicle-"+Guid.NewGuid().ToString("N")+".mesh");
        try {
            Flat(temp);var terrain=new ArenaTerrain(temp);var game=new Game("outpost",()=>0,terrain,2,null,Game.CupAssetCatalog.Parse(bytes));
            game.Join(3,0);game.Join(3,1);
            var player=((Array)typeof(Game).GetField("players",Flags).GetValue(game)).GetValue(0);
            Action<string,object> set=(name,value)=>player.GetType().GetField(name,Flags).SetValue(player,value);
            Func<double,double,double,bool> room=(x,y,z)=>{set("X",50+x/terrain.MetresX);set("Y",y);set("Z",30+z/terrain.MetresZ);set("BodyYaw",0.0);
                var hull=typeof(Game).GetMethod("Pose",Flags).Invoke(game,new[]{player});
                return (bool)typeof(Game).GetMethod("CupHasVehicleRoom",Flags).Invoke(game,new[]{hull});};
            Check(!room(.1,0,1.2),"solid wall blocks vehicle");
            Check(room(.6,0,1.2),"nearby free space stays free");
            Check(room(0,0,0),"opening not filled by whole-building box");
            Check(!room(0,1.2,0),"raised body cannot pass through overhead part");
            Check(room(0,0,4),"outside broad bounds remains clear");
            set("Low",true);Check(!room(.1,0,1.2),"lowering does not remove wall collision");
            Check(room(0,0,0),"low vehicle can use opening");
            Console.WriteLine("PASS "+checks+" building vehicle checks: shared triangles, open gaps, height and low posture.");
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
}
