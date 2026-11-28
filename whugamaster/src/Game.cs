using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;

// One in-memory match per room. Only the game host owns this state.
public sealed partial class Game
{
    private const int Hz = 60;
    private readonly int matchSeconds;
    private const int Goal = 60;
    private const int ExpirySeconds = 20;
    private const double InputHoldSeconds = 0.5;
    private const double RunSpeed = 10.0;
    private const double CenterX = 50, CenterZ = 39, RingRadius = 4;
    private const double MaxPitch = Math.PI * 75.0 / 180.0;
    private const int Width = 100;
    private const int Depth = 60;

    private sealed class Player
    {
        public readonly int Slot;
        public readonly int Team;
        public readonly double BodyScale;
        public string Token;
        public double LastSeen, LastInput, X, Y, Z, Yaw, Pitch, Lift;
        public int Sequence, Keys, Hp, RespawnUntil, NextBall, Role;
        public int Ammo, Deaths, Buybacks, ReviveNeeded, ReviveProgress, ProtectionUntil, PaidWeakUntil;
        public int LastShop, LastCombat, FlashUntil, RevivedAt, SupplyAllowance;
        public int HeatTenths;
        public bool HeatLocked, Weak;
        public string FlashPanel = "";
        public string LastShopError;
        public bool FireHeld, FireTap, Low, Air, BlockedStand;
        public double StandingHeight { get { return ArenaTerrain.StandingHeight * BodyScale; } }
        public double Height { get { return Low ? ArenaTerrain.LowHeight * BodyScale : StandingHeight; } }
        public double Eye { get { return (Low ? .14 : .72) * BodyScale; } }
        public Player(int slot, int team, double bodyScale) { Slot = slot; Team = team; BodyScale = bodyScale; }
    }

    private sealed class Ball
    {
        public double X, Y, Z, Dx, Dy, Dz;
        public int Team, TicksLeft, Owner, Value;
    }

    private readonly object gate = new object();
    private readonly string mode;
    private readonly ArenaTerrain terrain;
    private readonly Func<double> clock;
    private readonly Player[] players;
    private readonly List<Ball> balls = new List<Ball>();
    // Fractions of a point carry over when a player steps out of the ring.
    private readonly int[] scoreTicks = new int[2];
    private string phase = "waiting", result = "";
    private int round, tick;
    private double start;

    public Game(string mode, string meshPath) : this(mode, meshPath, 2) { }
    public Game(string mode, string meshPath, int seats)
        : this(mode, MakeClock(), new ArenaTerrain(meshPath, mode == "league"), seats) { }

    internal Game(string mode, Func<double> seconds, ArenaTerrain terrain, int seats = 2)
    {
        if (!(mode == "league" && (seats == 4 || seats == 6) ||
              mode == "outpost" && seats >= 2 && seats <= 8 && seats % 2 == 0 ||
              (mode == "duel" || mode == "coop") && seats == 2))
            throw new ArgumentException("人数与玩法不符。");
        this.mode = mode;
        this.terrain = terrain;
        clock = seconds;
        matchSeconds = mode == "league" ? 300 : mode == "outpost" ? 420 : 240;
        players = Enumerable.Range(0, seats).Select(i => new Player(i, mode == "coop" ? 0 : i % 2, ArenaTerrain.BodyScale)).ToArray();
        roles = mode == "league" ? (seats == 4 ? new[]{1,3} : new[]{1,3,7}) : new[]{3,4,1,7};
        zones = CreateZones(mode);
        supplies = CreateSupplies(mode);
        ResetBoard();
    }

    private static Func<double> MakeClock()
    {
        Stopwatch watch = Stopwatch.StartNew();
        return () => watch.Elapsed.TotalSeconds;
    }

    public string Join()
    {
        return Join(0, -1);
    }

    public string Join(int role)
    {
        if (role != 1 && role != 3 && role != 4 && role != 7)
            throw new ArgumentException("请选择重装 1、步兵 3、步兵 4 或哨兵 7。");
        return Join(role, -1);
    }

    public string Join(int role, int team)
    {
        lock (gate)
        {
            double now = Advance();
            if (team < -1 || team > 1 || role != 0 && !roles.Contains(role))
                throw new ArgumentException("这个房间没有所选的阵营或岗位。");
            foreach (Player p in players)
            {
                if (p.Token != null || team >= 0 && team != p.Team) continue;
                int assigned = roles.FirstOrDefault(r => (role == 0 || role == r) &&
                    !players.Any(other => other.Token != null && other.Team == p.Team && other.Role == r));
                if (assigned == 0) continue;
                p.Role = assigned;
                p.Token = Guid.NewGuid().ToString("N");
                p.LastSeen = now;
                p.Sequence = -1;
                p.LastShop = -1;
                p.LastShopError = null;
                Spawn(p);
                if (players.All(seat => seat.Token != null)) Start(now);
                return p.Token;
            }
            throw new InvalidOperationException("所选阵营或岗位已满，请换个位置。");
        }
    }

    private Player Touch(string token, double now)
    {
        foreach (Player p in players)
        {
            if (!String.IsNullOrEmpty(token) && p.Token == token)
            {
                p.LastSeen = now;
                return p;
            }
        }
        throw new UnauthorizedAccessException("座位已释放，请重新加入房间。");
    }

    public void Leave(string token)
    {
        lock (gate)
        {
            Touch(token, Advance()).Token = null;
            ResetBoard();
        }
    }

    public void Restart(string token)
    {
        lock (gate)
        {
            double now = Advance();
            Touch(token, now);
            if (phase != "ended") throw new InvalidOperationException("本局结算后可再来一局。");
            Start(now);
        }
    }

    public void Input(string token, int seq, int keys, double turn, bool fire, bool jump = false, bool crouch = false, double pitch = 0)
    {
        if (Double.IsNaN(turn) || Double.IsInfinity(turn) || Double.IsNaN(pitch) || Double.IsInfinity(pitch) ||
            seq < 0 || keys < 0 || keys > 15)
            throw new ArgumentException("游戏输入无效。");
        lock (gate)
        {
            double now = Advance();
            Player p = Touch(token, now);
            if (seq <= p.Sequence) return;
            p.Sequence = seq;
            if (phase != "playing" || p.Hp == 0) return;
            p.Keys = keys;
            p.Yaw = Math.IEEERemainder(turn, Math.PI * 2);
            p.Pitch = Math.Max(-MaxPitch, Math.Min(MaxPitch, pitch));
            p.LastInput = now;
            p.FireTap |= fire && !p.FireHeld;
            p.FireHeld = fire;
            if (jump && (p.Role == 1 || p.Role == 3) && !p.Air)
            {
                p.Air = true;
                // Both venues have ~20 cm low platforms. At 60 Hz this gives
                // a 24 cm rise, enough to move onto the deck from its edge.
                p.Lift = 2.28;
            }
            if (crouch && (p.Role == 4 || p.Role == 7) && !p.Air)
            {
                p.BlockedStand = p.Low && !terrain.HasRoom(p.X,p.Z,p.Y,p.StandingHeight);
                if (!p.BlockedStand) p.Low = !p.Low;
            }
        }
    }

    public object State(string token)
    {
        lock (gate)
        {
            Player me = Touch(token, Advance());
            return new {
                me = me.Slot, mode, phase, round,
                remaining = matchSeconds - tick / Hz, duration = matchSeconds, seats = players.Length,
                coins = coins.ToArray(), damage = damage.ToArray(), zones = zones.Select(ZoneView).ToArray(),
                supplies = IsSeason ? Enumerable.Range(0,2).Select(SupplyView).ToArray() : new object[0],
                scores = IsSeason ? controls.ToArray() : new[] { scoreTicks[0] / Hz, scoreTicks[1] / Hz }, goal = mode == "coop" ? Goal : 0,
                players = Array.ConvertAll(players, p => new {
                    slot = p.Slot, online = p.Token != null, x = p.X, y = p.Y, z = p.Z, yaw = p.Yaw, pitch = p.Pitch,
                    hp = p.Hp, maxHp = MaxHp(p), respawn = SecondsToRevive(p), team = p.Team,
                    ammo = p.Ammo, heat = p.HeatTenths / 10.0, heatLimit = HeatLimit(p), cooling = Cooling(p),
                    heatLocked = p.HeatLocked, weak = p.Weak, invincible = tick < p.ProtectionUntil,
                    atSupply = AtSupply(p), maxAmmoPacks = MaxAmmoPacks(p,AtSupply(p)),
                    buybackCost = BuybackCost(), flashPanel = tick < p.FlashUntil ? p.FlashPanel : "",
                    role = p.Role, stance = p.Air ? "air" : p.Low ? "low" : "standing",
                    eyeHeight = p.Eye, bodyHeight = p.Height, bodyScale = p.BodyScale, blockedStand = p.BlockedStand
                }),
                balls = balls.ConvertAll(b => new { x = b.X, y = b.Y, z = b.Z, team = b.Team }),
                impacts = impacts.Select(i => new {x=i.X,y=i.Y,z=i.Z,scored=i.Scored}).ToArray(),
                center = new { x = CenterX, y = Surface(CenterX, CenterZ), z = CenterZ, r = RingRadius },
                practice = IsSeason ? new object[0] : new object[] {
                    new { kind="jump", x=31.0, z=30.0, y=terrain.Ground(31,30), label="跃上低台" },
                    new { kind="tunnel", x=44.0, z=8.0, y=terrain.Ground(44,8), label="低姿通道入口" }
                },
                world = new { width = Width, depth = Depth, source = mode == "league" ? "RMUF27V1/league.mesh" : "RMUF27V1/light.mesh" }, result
            };
        }
    }

    private void Start(double now)
    {
        ResetBoard();
        start = now;
        round++;
        phase = "playing";
    }

    private void ResetBoard()
    {
        phase = "waiting";
        result = "";
        tick = 0;
        scoreTicks[0] = scoreTicks[1] = 0;
        balls.Clear();
        impacts.Clear();
        for (int team=0;team<2;team++) {
            controls[team] = mode == "league" ? 600 : 0;
            damage[team] = coins[team] = catchupTiers[team] = boughtLight[team] = boughtHeavy[team] = 0;
        }
        foreach (Zone z in zones) z.Reset();
        foreach (Player p in players) {
            p.Ammo = p.Role == 7 ? (mode == "league" ? 750 : 300) : 0;
            p.Deaths = p.Buybacks = p.SupplyAllowance = 0;
            Spawn(p);
        }
    }

    private void Spawn(Player p)
    {
        p.X = p.Team == 0 ? 20 : Width - 20;
        p.Z = mode == "duel" ? Depth / 2 : Depth / 2 + (p.Slot == 0 ? -3 : 3);
        if (IsSeason) PlaceAtStart(p);
        p.Y = Surface(p.X, p.Z);
        p.Yaw = p.Team == 0 ? 0 : Math.PI;
        p.Pitch = 0;
        p.Hp = MaxHp(p);
        p.Weak = p.HeatLocked = false;
        p.HeatTenths = p.FlashUntil = p.ProtectionUntil = p.PaidWeakUntil = p.LastCombat = 0;
        p.RespawnUntil = 0;
        p.NextBall = tick;
        p.Keys = 0;
        p.FireHeld = p.FireTap = false;
        p.Low = p.Air = p.BlockedStand = false;
        p.Lift = 0;
    }

    // Step from a monotonic clock, independent of network polling frequency.
    // At most the open seats' timeout interval can be simulated after a long sleep.
    private double Advance()
    {
        double now = clock();
        if (phase == "playing")
        {
            double deadline = players.Min(p => p.LastSeen) + ExpirySeconds;
            double elapsed = Math.Max(0, Math.Min(now, deadline) - start);
            int targetTick = (int)Math.Min(matchSeconds * Hz, Math.Floor(elapsed * Hz + 0.0000001));
            while (tick < targetTick && phase == "playing") Step();
        }
        bool expired = false;
        foreach (Player p in players)
        {
            if (p.Token == null || now - p.LastSeen < ExpirySeconds) continue;
            p.Token = null;
            expired = true;
        }
        if (expired) ResetBoard();
        return now;
    }

    private void Step()
    {
        tick++;
        foreach (Player p in players)
        {
            if (p.Hp == 0)
            {
                if (IsSeason) AdvanceRevive(p);
                else if (tick >= p.RespawnUntil) Spawn(p);
                continue;
            }
            if (start + tick / (double)Hz - p.LastInput > InputHoldSeconds)
            {
                p.Keys = 0;
                p.FireHeld = p.FireTap = false;
            }
            if (p.Air) Vertical(p);
            Move(p);
            if (p.BlockedStand && terrain.HasRoom(p.X,p.Z,p.Y,p.StandingHeight)) p.BlockedStand=false;
            if (IsSeason) AdvancePlayer(p);
            if ((p.FireHeld || p.FireTap) && p.NextBall <= tick) EmitToken(p);
            p.FireTap = false;
        }
        MoveBalls();
        if (IsSeason) { AdvanceSeason(); return; }
        CountRing();
        if (tick == matchSeconds * Hz || (mode == "coop" && scoreTicks[0] >= Goal * Hz))
        {
            phase = "ended";
            int red = scoreTicks[0] / Hz, blue = scoreTicks[1] / Hz;
            if (mode == "coop") result = red >= Goal ? "合作成功" : "时间到，挑战结束";
            else result = red == blue ? "平局" : red > blue ? "红队获胜" : "蓝队获胜";
        }
    }

    private void Move(Player p)
    {
        int forward = ((p.Keys & 1) != 0 ? 1 : 0) - ((p.Keys & 2) != 0 ? 1 : 0);
        int side = ((p.Keys & 8) != 0 ? 1 : 0) - ((p.Keys & 4) != 0 ? 1 : 0);
        if (forward == 0 && side == 0) return;
        double step = RunSpeed / Hz / Math.Sqrt(forward * forward + side * side);
        double dx = (Math.Cos(p.Yaw) * forward - Math.Sin(p.Yaw) * side) * step;
        double dz = (Math.Sin(p.Yaw) * forward + Math.Cos(p.Yaw) * side) * step;
        double y;
        if (p.Air) {
            if (terrain.HasRoom(p.X+dx,p.Z,p.Y,p.Height)) p.X+=dx;
            if (terrain.HasRoom(p.X,p.Z+dz,p.Y,p.Height)) p.Z+=dz;
            return;
        }
        if (terrain.CanStand(p.X + dx, p.Z, p.Y, p.Height, out y)) { p.X += dx; p.Y = y; }
        if (terrain.CanStand(p.X, p.Z + dz, p.Y, p.Height, out y)) { p.Z += dz; p.Y = y; }
    }

    private void Vertical(Player p)
    {
        p.Lift -= 10.0/Hz;
        double next = p.Y + p.Lift/Hz;
        if (p.Lift > 0)
        {
            if (terrain.HasRoom(p.X,p.Z,next,p.Height)) p.Y=next;
            else p.Lift=0;
            return;
        }
        double support = terrain.Landing(p.X,p.Z,p.Y+.025);
        if (next <= support)
        {
            p.Y=support; p.Air=false; p.Lift=0;
        }
        else if (terrain.HasRoom(p.X,p.Z,next,p.Height)) p.Y=next;
        else { p.Air=false; p.Lift=0; }
    }

    private void MoveBalls()
    {
        impacts.RemoveAll(effect => tick >= effect.Until);
        for (int i = balls.Count - 1; i >= 0; i--)
        {
            Ball b = balls[i];
            if (--b.TicksLeft <= 0)
            {
                balls.RemoveAt(i);
                continue;
            }
            double nearest=terrain.FirstTokenContact(b.X,b.Y,b.Z,b.Dx,b.Dy,b.Dz);
            Player target=null;
            string panel="";
            foreach (Player p in players)
            {
                if(p.Slot==b.Owner || p.Hp==0 || p.Token==null) continue;
                double x=(b.X-p.X)*terrain.MetresX, z=(b.Z-p.Z)*terrain.MetresZ, y=b.Y-p.Y;
                string face;
                double contact;
                if(ArcadeBody.Trace(p.Role,p.Height,p.Yaw,x/p.BodyScale,y,z/p.BodyScale,
                    (x+b.Dx*terrain.MetresX)/p.BodyScale,y+b.Dy,(z+b.Dz*terrain.MetresZ)/p.BodyScale,
                    out contact,out face) && contact<nearest) {
                    nearest=contact;target=p;panel=face;
                }
            }
            if(nearest<=1) {
                bool scored=target!=null && target.Team!=b.Team && tick>=target.ProtectionUntil && !String.IsNullOrEmpty(panel);
                if(scored) ApplyHit(target,b,panel);
                impacts.Add(new Impact{X=b.X+nearest*b.Dx,Y=b.Y+nearest*b.Dy,Z=b.Z+nearest*b.Dz,
                    Scored=scored,Until=tick+Hz/3});
                balls.RemoveAt(i);
            } else {
                b.X+=b.Dx;b.Y+=b.Dy;b.Z+=b.Dz;
            }
        }
    }

    private void CountRing()
    {
        int red = 0, blue = 0;
        foreach (Player p in players)
        {
            double dx = p.X - CenterX, dz = p.Z - CenterZ;
            if (p.Hp == 0 || dx * dx + dz * dz > RingRadius * RingRadius) continue;
            if (p.Team == 0) red++; else blue++;
        }
        if (blue == 0) scoreTicks[0] += red;
        if (red == 0) scoreTicks[1] += blue;
    }
}
