using System;
using System.Collections.Generic;
using System.Linq;
using System.Web.Script.Serialization;

internal static class PingTest
{
    private static readonly JavaScriptSerializer Json = new JavaScriptSerializer();
    private static void Check(bool ok, string description) { if (!ok) throw new Exception(description); }
    private static void Reject(Action action, string description)
    {
        try { action(); }
        catch (InvalidOperationException) { return; }
        catch (ArgumentException) { return; }
        throw new Exception(description);
    }
    private static Dictionary<string,object>[] Marks(Game game, string token)
    {
        var state = (Dictionary<string,object>)Json.DeserializeObject(Json.Serialize(game.State(token)));
        var group = (Dictionary<string,object>)state["teamPings"];
        return ((object[])group["marks"]).Cast<Dictionary<string,object>>().ToArray();
    }
    private static void CheckRoom(string mode, int count, ArenaTerrain venue)
    {
        double now = 0;
        var game = new Game(mode, () => now, venue, count);
        string[] tokens = Enumerable.Range(0,count).Select(i => game.Join()).ToArray();
        bool hasMate = mode != "duel";
        int mate = mode == "coop" ? 1 : 2;
        game.MapAction(tokens[0],1,1,"place",-1,-1,24.5,32);
        var mark = Marks(game,tokens[0]).Single();
        Check(Convert.ToDouble(mark["x"])==24.5 && (int)mark["z"]==32,"field coordinates");
        if (mode != "coop")
        {
            Check(Marks(game,tokens[1]).Length==0,"other team received marker data");
            Reject(()=>game.MapAction(tokens[1],1,1,"ack",0,1,0,0),"enemy acknowledgement");
            Reject(()=>game.MapAction(tokens[1],1,1,"display",0,1,0,0),"enemy display receipt");
        }
        if (hasMate)
        {
            Check(Marks(game,tokens[mate]).Length==1,"mate missing mark");
            Check(((object[])Marks(game,tokens[0])[0]["displayed"]).Length==0 &&
                ((object[])Marks(game,tokens[0])[0]["received"]).Length==0,"snapshot is not a receipt");
            game.MapAction(tokens[mate],1,1,"display",0,1,0,0);
            game.MapAction(tokens[mate],1,1,"display",0,1,0,0);
            Check(((object[])Marks(game,tokens[0])[0]["displayed"]).Cast<int>().SequenceEqual(new[]{mate}) &&
                ((object[])Marks(game,tokens[0])[0]["received"]).Length==0,"display is not acknowledgement");
            if(count>=6) Check(((object[])Marks(game,tokens[4])[0]["displayed"]).Cast<int>().SequenceEqual(new[]{mate}) &&
                ((object[])Marks(game,tokens[4])[0]["received"]).Length==0,"each teammate sees independent delivery state");
            game.MapAction(tokens[mate],1,2,"ack",0,1,0,0);
            game.MapAction(tokens[mate],1,2,"ack",0,1,0,0);
            Check(((object[])Marks(game,tokens[0])[0]["received"]).Cast<int>().SequenceEqual(new[]{mate}),"receipt retry");
            Reject(()=>game.MapAction(tokens[mate],1,3,"withdraw",0,1,0,0),"other seat removed marker");
        }
        Reject(()=>game.MapAction(tokens[0],1,2,"ack",0,1,0,0),"self acknowledgement");
        Reject(()=>game.MapAction(tokens[0],1,2,"display",0,1,0,0),"self display receipt");
        Reject(()=>game.MapAction(tokens[0],1,2,"place",0,0,Double.NaN,0),"NaN");
        Reject(()=>game.MapAction(tokens[0],1,2,"place",0,0,4,60.001),"out of field");
        game.MapAction(tokens[0],1,2,"place",-1,-1,81,17);
        game.MapAction(tokens[0],1,1,"place",-1,-1,0,0);
        Check(Marks(game,tokens[0]).Length==1 && (int)Marks(game,tokens[0])[0]["id"]==2 &&
            ((object[])Marks(game,tokens[0])[0]["received"]).Length==0 &&
            ((object[])Marks(game,tokens[0])[0]["displayed"]).Length==0,"replacement and delayed retry");
        if(hasMate) {
            Reject(()=>game.MapAction(tokens[mate],1,3,"ack",0,1,0,0),"receipt attached to replacement");
            Reject(()=>game.MapAction(tokens[mate],1,3,"display",0,1,0,0),"display attached to replacement");
        }
        game.MapAction(tokens[0],1,3,"withdraw",0,2,0,0);
        Check(Marks(game,tokens[0]).Length==0,"withdraw");
        game.MapAction(tokens[0],1,4,"place",-1,-1,100,60);
        now=11.98;Check(Marks(game,tokens[0]).Length==1,"early expiry");
        now=12.0;Check(Marks(game,tokens[0]).Length==0,"expired at 12 s");
        game.MapAction(tokens[0],1,5,"place",-1,-1,0,0);
        game.Leave(tokens[1]);
        Check(Marks(game,tokens[0]).Length==0,"leaving keeps prior match");
        tokens[1]=game.Join();
        Reject(()=>game.MapAction(tokens[0],1,6,"place",-1,-1,25,25),"last round");
        if(hasMate) Reject(()=>game.MapAction(tokens[mate],1,9,"display",0,1,0,0),"last-round display receipt");
        game.MapAction(tokens[0],2,1,"place",-1,-1,25,25);
        Console.WriteLine("PASS {0}/{1}: team filtering, receipt, replace, withdraw, 12s expiry and new round",mode,count);
    }
    public static int Main(string[] args)
    {
        var cup = new ArenaTerrain(args[1]);
        CheckRoom("coop",2,cup);CheckRoom("duel",2,cup);CheckRoom("outpost",8,cup);
        CheckRoom("outpost",4,cup);
        var league = new ArenaTerrain(args[0],true);
        CheckRoom("league",4,league);CheckRoom("league",6,league);
        return 0;
    }
}
