using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net.NetworkInformation;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

// Optional fixture only. Loads the current production assembly without changing
// it, and never sends a request to any normal room. Only port 47929 is allowed.
internal static class IntegrationRoom
{
    private const int Port = 47929;
    private const BindingFlags Instance = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
    private static readonly JavaScriptSerializer Json = new JavaScriptSerializer();
    private static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    private static readonly string Tests = Path.Combine(Root, "tests");
    private static readonly string ModeFile = Path.Combine(Tests, "integration-bot-mode.txt");
    private static readonly string StopFile = Path.Combine(Tests, "integration-room.stop");
    private static readonly string EventFile = Path.Combine(Tests, "integration-room-events.jsonl");
    private static volatile bool stopped;
    private static StreamWriter events;

    private static FieldInfo Field(object item, string name)
    {
        FieldInfo field = item.GetType().GetField(name, Instance);
        if (field == null) throw new MissingFieldException(item.GetType().FullName, name);
        return field;
    }
    private static object Get(object item, string name) { return Field(item, name).GetValue(item); }
    private static void Set(object item, string name, object value) { Field(item, name).SetValue(item, value); }
    private static double Number(object item, string name) { return Convert.ToDouble(Get(item, name), CultureInfo.InvariantCulture); }
    private static MethodInfo Method(object item, string name, params Type[] arguments)
    {
        MethodInfo method = item.GetType().GetMethod(name, Instance, null, arguments, null);
        if (method == null) throw new MissingMethodException(item.GetType().FullName, name);
        return method;
    }
    private static void Log(object value)
    {
        string line = Json.Serialize(value);
        Console.WriteLine(line);
        if (events != null) events.WriteLine(line);
    }
    private static string Sha256(string file)
    {
        using (Stream input = File.OpenRead(file))
        using (SHA256 sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "").ToLowerInvariant();
    }
    private static byte[] Floor()
    {
        // The whole map is a floor: no occluding wall between the two vehicles.
        double[][] points = { new[] { -14.5, 0.0, -8.5 }, new[] { 14.5, 0.0, -8.5 },
            new[] { 14.5, 0.0, 8.5 }, new[] { -14.5, 0.0, 8.5 } };
        int[] indices = { 0, 2, 1, 0, 3, 2 };
        using (MemoryStream memory = new MemoryStream())
        using (BinaryWriter writer = new BinaryWriter(memory))
        {
            writer.Write(Encoding.ASCII.GetBytes("RMUF27V1"));
            writer.Write(points.Length); writer.Write(indices.Length); writer.Write(1); writer.Write(1);
            foreach (double[] point in points)
            {
                foreach (double value in point) writer.Write((short)Math.Round(value * 1024));
                writer.Write((short)0); writer.Write(new byte[] { 145, 158, 164, 255 }); writer.Write(0);
            }
            foreach (int index in indices) writer.Write(index);
            writer.Write(new byte[] { 255, 255, 255, 255 });
            return memory.ToArray();
        }
    }

    private sealed class Fixture
    {
        internal readonly object Game;
        internal readonly object[] Players;
        internal readonly MethodInfo State;
        internal readonly string Bot;
        private readonly double metresX, metresZ;
        private bool placed;
        private int placedRound = -1;
        private string mode = "stationary";

        internal Fixture(Assembly assembly, string mesh)
        {
            Type gameType = assembly.GetType("Game", true);
            Game = Activator.CreateInstance(gameType, new object[] { "duel", mesh, 2 });
            Players = (object[])Get(Game, "players");
            object terrain = Get(Game, "terrain");
            metresX = Number(terrain, "MetresX"); metresZ = Number(terrain, "MetresZ");
            State = Method(Game, "State", typeof(string));
            // This wrapper preserves the real clock. The first state/input in
            // each round sees the fixture before serialization, so the browser
            // receives the intended initial camera rather than a race.
            Func<double> originalClock = (Func<double>)Get(Game, "clock");
            Set(Game, "clock", new Func<double>(() => { PlaceOnce(); return originalClock(); }));
            Bot = (string)Method(Game, "Join", typeof(int), typeof(int), typeof(string), typeof(string))
                .Invoke(Game, new object[] { 3, 1, "cooling", "hp" });
        }
        private void Place(object player, double x, double z, double yaw)
        {
            Set(player, "X", 50 + x / metresX); Set(player, "Z", 30 + z / metresZ);
            Set(player, "Y", 0.0); Set(player, "Yaw", yaw); Set(player, "BodyYaw", yaw);
            Set(player, "Pitch", 5 * Math.PI / 180); Set(player, "Lift", 0.0);
            Set(player, "Keys", 0); Set(player, "FireHeld", false); Set(player, "FireTap", false);
            Set(player, "Low", false); Set(player, "Air", false);
            Set(player, "Spinning", false); Set(player, "Realigning", false);
        }
        private void PlaceOnce()
        {
            int round = Convert.ToInt32(Get(Game, "round"));
            if (placedRound == round || !Equals(Get(Game, "phase"), "playing") || Players.Any(p => Get(p, "Token") == null)) return;
            placed = true;
            placedRound = round;
            Place(Players[0], -3, 0, 0);
            Place(Players[1], 1, 0, Math.PI);
            Log(new { kind = "placed", utc = DateTime.UtcNow.ToString("o"), round, distanceMetres = 4,
                red = new[] { -3.0, 0.0, 0.0 }, blue = new[] { 1.0, 0.0, 0.0 },
                cameraPitchDegrees = 5, blueBodyYaw = Math.PI });
        }
        internal object Tick()
        {
            string wanted = mode;
            try { if (File.Exists(ModeFile)) wanted = File.ReadAllText(ModeFile).Trim().ToLowerInvariant(); }
            catch (IOException) { }
            if (wanted != "stationary" && wanted != "moving" && wanted != "spinning") wanted = "stationary";
            if (wanted != mode)
            {
                mode = wanted;
                Log(new { kind = "mode", utc = DateTime.UtcNow.ToString("o"), mode });
            }
            // Keep only this fixture's two seats alive. The red seat remains
            // empty until the real browser joins it; no token leaves this process.
            object latest = State.Invoke(Game, new object[] { Bot });
            foreach (object player in Players)
            {
                string token = Get(player, "Token") as string;
                if (token != null && token != Bot) State.Invoke(Game, new object[] { token });
            }
            if (placed && Equals(Get(Game, "phase"), "playing") && Convert.ToInt32(Get(Players[1], "Hp")) > 0)
            {
                object blue = Players[1];
                Set(blue, "Keys", 0); Set(blue, "FireHeld", false); Set(blue, "FireTap", false);
                Set(blue, "Yaw", Math.PI); Set(blue, "Pitch", 5 * Math.PI / 180);
                Set(blue, "Spinning", mode == "spinning"); Set(blue, "Realigning", false);
                if (mode != "spinning") Set(blue, "BodyYaw", Math.PI);
                // Only bot motion is a controlled test fixture. Collisions and
                // projectiles remain the real Game's code. No target truth is
                // supplied to the observation worker.
                double time = Convert.ToInt32(Get(Game, "tick")) / 60.0;
                Set(blue, "Z", 30 + (mode == "moving" ? .5 * Math.Sin(time * 2 * Math.PI / 6) : 0) / metresZ);
            }
            return latest;
        }
        internal object Snapshot()
        {
            return new { kind = "state", utc = DateTime.UtcNow.ToString("o"), mode,
                phase = Get(Game, "phase"), round = Get(Game, "round"), tick = Get(Game, "tick"), placed, placedRound,
                players = Players.Select(p => new { team = Get(p, "Team"), hp = Get(p, "Hp"),
                    x = (Number(p, "X") - 50) * metresX, y = Get(p, "Y"), z = (Number(p, "Z") - 30) * metresZ,
                    yaw = Get(p, "Yaw"), pitch = Get(p, "Pitch"), bodyYaw = Get(p, "BodyYaw"),
                    inputs = new { seq = Get(p, "Sequence"), keys = Get(p, "Keys"), fire = Get(p, "FireHeld"),
                        lastInput = Get(p, "LastInput"), spinning = Get(p, "Spinning") },
                    online = Get(p, "Token") != null, lifeId = Get(p, "LifeId") }).ToArray() };
        }
        internal void SelfTest()
        {
            string red = (string)Method(Game, "Join", typeof(int), typeof(int), typeof(string), typeof(string))
                .Invoke(Game, new object[] { 3, 0, "cooling", "hp" });
            State.Invoke(Game, new object[] { red });
            if (!placed || Math.Abs((Number(Players[0], "X") - 50) * metresX + 3) > 1e-9 ||
                Math.Abs((Number(Players[1], "X") - 50) * metresX - 1) > 1e-9 ||
                Math.Abs(Number(Players[0], "Pitch") - 5 * Math.PI / 180) > 1e-9)
                throw new InvalidOperationException("The test fixture initial state is incorrect.");
            // A second round must be placed again, while subsequent state calls
            // in that round must preserve the browser's own position and view.
            Set(Game, "phase", "ended");
            Method(Game, "Restart", typeof(string)).Invoke(Game, new object[] { red });
            State.Invoke(Game, new object[] { red });
            if (placedRound != Convert.ToInt32(Get(Game, "round")) || placedRound != 2 ||
                Math.Abs((Number(Players[0], "X") - 50) * metresX + 3) > 1e-9 ||
                Math.Abs((Number(Players[1], "X") - 50) * metresX - 1) > 1e-9)
                throw new InvalidOperationException("The second test round was not placed.");
            Set(Players[0], "Pitch", .25);
            State.Invoke(Game, new object[] { red });
            if (Math.Abs(Number(Players[0], "Pitch") - .25) > 1e-9)
                throw new InvalidOperationException("Repeated state unexpectedly reset the browser camera.");
            Log(new { kind = "self-test", passed = true, rounds = 2, preservesCameraWithinRound = true });
        }
    }

    private static int Main(string[] args)
    {
        object room = null;
        try
        {
            Directory.SetCurrentDirectory(Root); Directory.CreateDirectory(Tests);
            string assemblyPath = Path.Combine(Root, "whugamaster.next.exe");
            Assembly assembly = Assembly.LoadFrom(assemblyPath);
            byte[] geometry = Floor();
            string mesh = Path.Combine(Tests, "integration-room-flat.mesh");
            File.WriteAllBytes(mesh, geometry);
            if (args.Length == 1 && args[0] == "--self-test")
            {
                new Fixture(assembly, mesh).SelfTest(); return 0;
            }
            if (args.Length != 0) throw new ArgumentException("No port overrides are accepted. This fixture only uses port 47929.");
            if (File.Exists(StopFile)) throw new InvalidOperationException("Remove tests/integration-room.stop before starting this optional fixture.");
            if (IPGlobalProperties.GetIPGlobalProperties().GetActiveTcpListeners().Any(ep => ep.Port == Port))
                throw new InvalidOperationException("Port 47929 is occupied. The fixture will not reuse, stop or replace its owner.");
            events = new StreamWriter(EventFile, false, new UTF8Encoding(false)) { AutoFlush = true };
            if (!File.Exists(ModeFile)) File.WriteAllText(ModeFile, "stationary\n", new UTF8Encoding(false));
            Type roomType = assembly.GetType("RoomServer", true);
            room = Activator.CreateInstance(roomType, Instance, null, new object[] { "duel", Port, 2 }, CultureInfo.InvariantCulture);
            object gameLock = Get(room, "gameLock");
            Fixture fixture;
            lock (gameLock)
            {
                fixture = new Fixture(assembly, mesh);
                Set(room, "game", fixture.Game);
                ((IDictionary)Get(room, "files"))["/arena/light.mesh"] = geometry;
            }
            Console.CancelKeyPress += (sender, e) => { e.Cancel = true; stopped = true; };
            var ready = new { kind = "ready", utc = DateTime.UtcNow.ToString("o"),
                address = "http://127.0.0.1:47929/", pid = Process.GetCurrentProcess().Id,
                loadedAssembly = assemblyPath, assemblySha256 = Sha256(assemblyPath),
                botTeam = "blue", browserTeam = "red", botModeFile = ModeFile, stopFile = StopFile,
                mesh, productionFilesChanged = false };
            File.WriteAllText(Path.Combine(Tests, "integration-room-status.json"), Json.Serialize(ready), new UTF8Encoding(false));
            Log(ready);
            Stopwatch reporting = Stopwatch.StartNew();
            while (!stopped && !File.Exists(StopFile))
            {
                lock (gameLock)
                {
                    fixture.Tick();
                    if (reporting.ElapsedMilliseconds >= 1000) { reporting.Restart(); Log(fixture.Snapshot()); }
                }
                Thread.Sleep(20);
            }
            Log(new { kind = "stopped", utc = DateTime.UtcNow.ToString("o"), port = Port });
            return 0;
        }
        catch (Exception error)
        {
            Exception detail = error is TargetInvocationException && error.InnerException != null ? error.InnerException : error;
            Console.Error.WriteLine(detail.ToString()); return 1;
        }
        finally
        {
            if (room is IDisposable) ((IDisposable)room).Dispose();
            if (events != null) events.Dispose();
        }
    }
}
