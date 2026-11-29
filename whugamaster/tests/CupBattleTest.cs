using System;
using System.Collections.Generic;
using System.Reflection;
using System.Web.Script.Serialization;

// Board and scoring tests for the LAN game. Fixtures place the seats on
// published pads and apply a fixed building-score event. The host owns
// countdowns, ownership, protection, points and the end of the round.
internal static class CupBattleTest
{
    private const BindingFlags Instance = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
    private static readonly JavaScriptSerializer Json = new JavaScriptSerializer();
    private static int checks;

    private static void Check(bool ok, string message)
    {
        if (!ok) throw new Exception(message);
        checks++;
    }

    private static FieldInfo Field(object obj, string name)
    {
        var field = obj.GetType().GetField(name, Instance);
        if (field == null) throw new Exception("Missing fixture field: " + name);
        return field;
    }

    private static class Item
    {
        internal static Dictionary<string, object> At(Dictionary<string, object> state, string key, int index)
        {
            return (Dictionary<string, object>)((object[])state[key])[index];
        }
        internal static int Count(Dictionary<string, object> state, string key, int team)
        {
            return Convert.ToInt32(((object[])state[key])[team]);
        }
    }

    private sealed class Room
    {
        internal readonly Game Game;
        internal readonly string[] Tokens = new string[4];
        private readonly object[] players;
        private readonly ArenaTerrain terrain;
        private readonly double[,] spawns = new double[4, 3];
        private int elapsed;

        internal Room(ArenaTerrain field)
        {
            terrain = field;
            Game = new Game("outpost", () => elapsed / 60.0, field, 4);
            for (int i = 0; i < 4; i++) Tokens[i] = Game.Join(i < 2 ? 1 : 3, i % 2);
            players = (object[])Field(Game, "players").GetValue(Game);
            for (int i = 0; i < 4; i++)
            {
                var spawn = Item.At(State(), "players", i);
                spawns[i, 0] = Convert.ToDouble(spawn["x"]);
                spawns[i, 1] = Convert.ToDouble(spawn["y"]);
                spawns[i, 2] = Convert.ToDouble(spawn["z"]);
            }
        }

        internal Dictionary<string, object> State()
        {
            return (Dictionary<string, object>)Json.DeserializeObject(Json.Serialize(Game.State(Tokens[0])));
        }
        internal Dictionary<string, object> Building(int index) { return Item.At(State(), "structures", index); }
        internal Dictionary<string, object> Zone(int index) { return Item.At(State(), "zones", index); }

        internal void PlaceOnPad(int seat, int zone, int pad = 0)
        {
            var point = Item.At(Zone(zone), "points", pad);
            double x = Convert.ToDouble(point["x"]), z = Convert.ToDouble(point["z"]);
            double y = terrain.Ground(x, z);
            if (double.IsInfinity(y)) throw new Exception("Unreachable pad in fixture for zone " + zone);
            Place(seat, x, y, z);
        }
        private void Place(int seat, double x, double y, double z)
        {
            Field(players[seat], "X").SetValue(players[seat], x);
            Field(players[seat], "Y").SetValue(players[seat], y);
            Field(players[seat], "Z").SetValue(players[seat], z);
        }
        internal void LeavePad(int seat) { Place(seat, spawns[seat, 0], spawns[seat, 1], spawns[seat, 2]); }
        internal void Step(int frames)
        {
            while (frames > 0)
            {
                int count = Math.Min(frames, 8 * 60);
                elapsed += count;
                frames -= count;
                foreach (string token in Tokens) Game.State(token);
            }
        }
        internal void Ownership(int index, int owner, bool full, string label)
        {
            var zone = Zone(index);
            Check(Convert.ToInt32(zone["owner"]) == owner && Convert.ToBoolean(zone["full"]) == full, label);
        }
        internal void BuildingEvent(int index, int team, int value)
        {
            var ballType = typeof(Game).GetNestedType("Ball", BindingFlags.NonPublic);
            var score = Activator.CreateInstance(ballType, true);
            Field(score, "Team").SetValue(score, team);
            Field(score, "Owner").SetValue(score, team);
            Field(score, "Value").SetValue(score, value);
            var hit = typeof(Game).GetMethod("HitCupBuilding", Instance);
            if (hit == null) throw new Exception("Missing host building event handler");
            hit.Invoke(Game, new object[] { index, score });
        }
        internal void Hp(int index, int hp, bool alive, string label)
        {
            var b = Building(index);
            Check(Convert.ToInt32(b["hp"]) == hp && Convert.ToBoolean(b["alive"]) == alive, label);
        }
    }

    private static void OpeningAndContest(ArenaTerrain field)
    {
        var m = new Room(field);
        var initial = m.State();
        Check(((object[])initial["zones"]).Length == 4 && ((object[])initial["structures"]).Length == 4, "four objectives and structures");
        for (int i = 0; i < 4; i++)
        {
            var b = m.Building(i);
            m.Ownership(i, i % 2, true, "home owns initial objective " + i);
            Check(Convert.ToInt32(b["home"]) == i % 2 && Convert.ToInt32(b["team"]) == i % 2, "building roster");
            m.Hp(i, i < 2 ? 1000 : 10000, true, "initial health");
            Check(Convert.ToInt32(b["maxHp"]) == Convert.ToInt32(b["hp"]), "full starting health");
            if (i >= 2) Check(Convert.ToBoolean(b["protected"]), "original base protected");
        }
        m.PlaceOnPad(0, 1);
        m.Step(120);
        var before = (object[])m.Zone(1)["progress"];
        m.PlaceOnPad(1, 1, 1);
        m.Step(120);
        var zone = m.Zone(1);
        Check(Convert.ToBoolean(zone["contested"]), "separate pads of one zone are contested");
        var during = (object[])zone["progress"];
        Check(Math.Abs(Convert.ToDouble(before[0]) - Convert.ToDouble(during[0])) < 0.02, "shared contested progress freezes");
        m.LeavePad(1);
        m.Step(298);
        m.Ownership(1, 1, true, "under five seconds of effective progress");
        m.Step(2);
        m.Ownership(1, 0, false, "five uncontested seconds transfer temporary control");
        Check(!Convert.ToBoolean(m.Building(3)["protected"]), "losing full control unprotects home base");
        int score = Item.Count(m.State(), "scores", 0);
        m.Step(120);
        Check(Item.Count(m.State(), "scores", 0) - score == 2, "two outposts give one point per second");
        m.LeavePad(0);
        m.Step(418);
        m.Ownership(1, 0, false, "temporary control held during countdown");
        m.Step(2);
        m.Ownership(1, 1, true, "five seconds without visitors returns original control");
        Check(Convert.ToBoolean(m.Building(3)["protected"]), "base protection returns");
    }

    private static void Rebuilding(ArenaTerrain field, bool captureFirst)
    {
        var m = new Room(field);
        m.BuildingEvent(1, 1, 1000);
        m.Hp(1, 1000, true, "friendly score event does not harm own structure");
        m.BuildingEvent(3, 0, 500);
        m.Hp(3, 10000, true, "protected base holds");
        if (captureFirst)
        {
            m.PlaceOnPad(0, 1);
            m.Step(300);
            m.Ownership(1, 0, false, "visitor temporarily controls before event");
        }
        m.BuildingEvent(1, 0, 1000);
        if (!captureFirst)
        {
            m.Hp(1, 0, false, "original full outpost becomes inactive");
            m.Ownership(1, 1, false, "original team has temporary control of inactive outpost");
            m.PlaceOnPad(0, 1);
            m.Step(300);
        }
        m.Ownership(1, 0, true, "new full outpost owner");
        m.Hp(1, 500, true, "outpost reopens with 500 health");
        Check(Convert.ToInt32(m.Building(1)["team"]) == 0, "rebuilt structure carries winner colour");
        m.LeavePad(0);
        m.Step(420);
        m.Ownership(1, 0, true, "no visitors does not revert rebuilt full ownership");
    }

    private static void UnfinishedCapture(ArenaTerrain field)
    {
        var m = new Room(field);
        m.PlaceOnPad(0, 1);
        m.Step(90);
        m.LeavePad(0);
        m.Step(120); // The reader still counts during the two-second grace.
        double delayed = Convert.ToDouble(((object[])m.Zone(1)["progress"])[0]);
        m.Step(60);
        double falling = Convert.ToDouble(((object[])m.Zone(1)["progress"])[0]);
        Check(delayed > 3.4 && delayed < 3.6, "activation retained for two seconds after leaving");
        Check(Math.Abs(delayed - falling - 1) < .025 && falling > 0, "unfinished progress decays one unit per second");
        m.Step(180);
        Check(Convert.ToDouble(((object[])m.Zone(1)["progress"])[0]) == 0, "empty point clears partial progress");
        m.Ownership(1, 1, true, "unfinished capture leaves original full owner");
    }

    private static void EmptyOutpostAfterLoss(ArenaTerrain field)
    {
        var room = new Room(field);
        room.BuildingEvent(1, 0, 1000);
        room.Step(299);
        room.Ownership(1, 1, false, "empty defeated station still belongs to its original side before five seconds");
        room.Hp(1, 0, false, "no early rebuild");
        room.Step(1);
        room.Ownership(1, 0, true, "five seconds with no defenders transfers the empty station");
        room.Hp(1, 500, true, "station reopens even with no challengers on site");
    }

    private static void DefendedOutpostAfterLoss(ArenaTerrain field)
    {
        var room = new Room(field);
        room.PlaceOnPad(1, 1, 0);
        room.Step(1);
        room.BuildingEvent(1, 0, 1000);
        room.Step(360);
        room.Ownership(1, 1, false, "defender stays beyond five seconds and retains temporary ownership");
        room.Hp(1, 0, false, "defended station is still awaiting rebuild");
        room.LeavePad(1);
        room.Step(180); // Reader grace expires, then the empty station begins transitioning.
        room.PlaceOnPad(0, 1, 1);
        room.PlaceOnPad(1, 1, 0);
        room.Step(1);
        var first = room.Zone(1);
        double partial = Convert.ToDouble(((object[])first["progress"])[0]);
        Check((bool)first["contested"] && partial > .8 && partial < 1.2, "contest starts with a partially progressed transfer");
        room.Step(360);
        var last = room.Zone(1);
        Check((bool)last["contested"] && Convert.ToDouble(((object[])last["progress"])[0]) == partial,
            "ongoing contest freezes progress without clearing it or rebuilding");
        room.Ownership(1, 1, false, "contested station retains old temporary ownership");
        room.Hp(1, 0, false, "contested station stays offline");
    }

    private static void ScoresAndWinner(ArenaTerrain field)
    {
        var m = new Room(field);
        m.PlaceOnPad(0, 3);
        m.Step(300);
        m.Ownership(3, 0, false, "visitors can temporarily control base territory");
        int before = Item.Count(m.State(), "scores", 0);
        m.Step(120);
        Check(Item.Count(m.State(), "scores", 0) - before == 6, "two bases yield three points per second");
        m.PlaceOnPad(2, 1);
        m.Step(300);
        before = Item.Count(m.State(), "scores", 0);
        m.Step(120);
        Check(Item.Count(m.State(), "scores", 0) - before == 8, "four territories yield four points per second");
        m.LeavePad(0);
        m.LeavePad(2);
        m.Step(420);
        m.Ownership(3, 1, true, "the original team regains its base territory");
        m.PlaceOnPad(1, 0);
        m.Step(300);
        Check(Item.Count(m.State(), "scores", 0) > Item.Count(m.State(), "scores", 1), "red leads in points");
        m.BuildingEvent(2, 1, 10000);
        m.Step(1);
        var final = m.State();
        Check((string)final["phase"] == "ended" && ((string)final["result"]).Contains("蓝"), "losing red base overrides its lead");
        m.Game.Restart(m.Tokens[0]);
        m.Hp(2, 10000, true, "new round restores base");
        Check(Item.Count(m.State(), "scores", 0) == 0 && Item.Count(m.State(), "scores", 1) == 0, "new round clears points");
        m.Ownership(0, 0, true, "new round restores original outpost");
    }

    private static void TimeLimit(ArenaTerrain field)
    {
        var room = new Room(field);
        room.PlaceOnPad(0, 3);
        room.Step(7 * 60);
        room.LeavePad(0);
        room.Step((420 - 7) * 60);
        var final = room.State();
        Check((string)final["phase"] == "ended" && ((string)final["result"]).Contains("红"), "time limit resolves points with both bases alive");
        Check(Item.Count(final, "scores", 0) > Item.Count(final, "scores", 1), "winner leads accumulated control");
        room.Hp(2, 10000, true, "red base survived timeout");
        room.Hp(3, 10000, true, "blue base survived timeout");
    }

    public static void Main(string[] args)
    {
        if (args.Length != 1) throw new ArgumentException("CupBattleTest.exe light.mesh");
        var field = new ArenaTerrain(args[0]);
        OpeningAndContest(field);
        UnfinishedCapture(field);
        Rebuilding(field, false);
        Rebuilding(field, true);
        EmptyOutpostAfterLoss(field);
        DefendedOutpostAfterLoss(field);
        ScoresAndWinner(field);
        TimeLimit(field);
        Console.WriteLine("PASS {0} cup board checks: contest, building score events, recovery, scoring, victory and restart.", checks);
    }
}
