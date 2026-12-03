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
        public bool Burst, PowerChassis;
        public bool Infantry { get { return Role==3 || Role==4; } }
        public bool HeatLocked, Weak;
        public string FlashPanel = "";
        public string LastShopError;
        public bool FireHeld, FireTap, Low, Air, BlockedStand;
        public bool SpaceBlocked, OnRoof, Spinning, Realigning;
        public int SpinSequence;
        public int ContactSeq, LandSeq, LifeId, LastTouch = -60;
        public string ContactKind = "";
        public double BodyYaw;
        // Backward finite-difference velocity of the last completed physical
        // MoveVehicles interval, in metres/second. It is never in room State or
        // the observation context. Eye-height/posture changes are not velocity.
        public double PhysicsVx,PhysicsVy,PhysicsVz,PhysicsSampleX,PhysicsSampleY,PhysicsSampleZ;
        public double CupHealRemainder;
        public bool PhysicsSampleValid;
        public double StandingHeight { get { return ArenaTerrain.StandingHeight * BodyScale; } }
        public double LowHeight { get { return ArenaTerrain.LowHeight * BodyScale; } }
        public double Height { get { return Low ? LowHeight : StandingHeight; } }
        public double Eye { get { return (Low ? .14 : .72) * BodyScale; } }
        public Player(int slot, int team, double bodyScale) { Slot = slot; Team = team; BodyScale = bodyScale; }
    }

    private sealed class Ball
    {
        // X/Z and Dx/Dz use board units; Y/Dy are metres, Vy is metres/second.
        public double X, Y, Z, Dx, Dy, Dz, Vy;
        public int Team, TicksLeft, Owner, Value;
        public int Diameter;
        public string StructureId="",ReceiverId="",BuildingReason="";
        public double ContactNormalSpeed,ContactFraction;
        public long ShotId;
        public int ShotTick;
        public object ShotDiagnostic;
    }

    private readonly object gate = new object();
    private readonly string mode;
    private readonly ArenaTerrain terrain;
    private readonly GameSimulationProfile simulation;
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

    internal Game(string mode, Func<double> seconds, ArenaTerrain terrain, int seats = 2,
        GameSimulationProfile simulationOverride = null,CupAssetCatalog buildingAssetsOverride = null)
    {
        if (!(mode == "league" && (seats == 4 || seats == 6) ||
              mode == "outpost" && seats >= 2 && seats <= 8 && seats % 2 == 0 ||
              (mode == "duel" || mode == "coop") && seats == 2))
            throw new ArgumentException("人数与玩法不符。");
        this.mode = mode;
        this.terrain = terrain;
        cupAssetOverride=buildingAssetsOverride;
        simulation=simulationOverride??GameSimulation.Current;
        clock = seconds;
        matchSeconds = mode == "league" ? 300 : mode == "outpost" ? 420 : 240;
        players = Enumerable.Range(0, seats).Select(i => new Player(i, mode == "coop" ? 0 : i % 2, ArenaTerrain.BodyScale)).ToArray();
        motions = new Motion[seats];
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

    public string Join(int role, int team, string heatProfile="cooling", string chassisProfile="hp")
    {
        lock (gate)
        {
            double now = Advance();
            if (team < -1 || team > 1 || role != 0 && !roles.Contains(role))
                throw new ArgumentException("这个房间没有所选的阵营或岗位。");
            if (heatProfile!="cooling" && heatProfile!="burst" || chassisProfile!="hp" && chassisProfile!="power")
                throw new ArgumentException("请选择房间提供的步兵档位。");
            foreach (Player p in players)
            {
                if (p.Token != null || team >= 0 && team != p.Team) continue;
                int assigned = roles.FirstOrDefault(r => (role == 0 || role == r) &&
                    !players.Any(other => other.Token != null && other.Team == p.Team && other.Role == r));
                if (assigned == 0) continue;
                p.Role = assigned;
                p.Burst = p.Infantry && heatProfile=="burst";
                p.PowerChassis = p.Infantry && mode=="league" && chassisProfile=="power";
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

    internal GameAimContext AimContext(string token)
    {
        lock(gate) {
            Player p=Touch(token,Advance());
            return new GameAimContext(phase,round,p.LifeId,p.Role,tick/(double)simulation.tickHz,
                phase=="playing" && p.Hp>0 && !p.HeatLocked,simulation);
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

    public void Input(string token, int seq, int keys, double turn, bool fire, bool jump = false, bool crouch = false,
                      double pitch = 0, int spinSeq = -1, bool spinEnabled = false, int spinRound = -1, int spinLife = -1)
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
            // Only the current life may accept a mode change. Repeated packets carry the same intent.
            bool changedSpin = false;
            if (spinSeq > p.SpinSequence && spinRound == round && spinLife == p.LifeId) {
                p.SpinSequence = spinSeq;
                if (!spinEnabled || (!p.Low && !p.Air)) {
                    changedSpin = p.Spinning != spinEnabled;
                    if (changedSpin) p.Realigning = !spinEnabled;
                    p.Spinning = spinEnabled;
                }
            }
            p.Keys = p.Spinning || changedSpin ? 0 : keys;
            p.Yaw = Math.IEEERemainder(turn, Math.PI * 2);
            p.Pitch = Math.Max(-MaxPitch, Math.Min(MaxPitch, pitch));
            p.LastInput = now;
            p.FireTap |= fire && !p.FireHeld;
            p.FireHeld = fire;
            if (p.Spinning || changedSpin) return;
            if (jump && (p.Role == 1 || p.Role == 3) && !p.Air)
            {
                p.Air = true;
                // Both venues have ~20 cm low platforms. At 60 Hz this gives
                // a 24 cm rise, enough to move onto the deck from its edge.
                p.Lift = 2.28;
            }
            if (crouch && (p.Role == 4 || p.Role == 7) && !p.Air)
            {
                p.BlockedStand = p.Low && !CanRise(p);
                if (p.Low) { if (!p.BlockedStand) p.Low=false; }
                else if (CanLower(p)) p.Low=true;
            }
        }
    }

    public object State(string token)
    {
        lock (gate)
        {
            Player me = Touch(token, Advance());
            return new {
                me = me.Slot, mode, phase, round, tick, simulation,
                teamPings = TeamPingState(me),
                remaining = matchSeconds - tick / Hz, duration = matchSeconds, seats = players.Length,
                structures = mode=="outpost" ? CupStructureView() : new object[0],
                cupObjective = CupObjectiveView(me),
                logistics = CupLogisticsView(),
                coins = coins.ToArray(), damage = damage.ToArray(), zones = zones.Select(ZoneView).ToArray(),
                supplies = IsSeason ? Enumerable.Range(0,2).Select(SupplyView).ToArray() : new object[0],
                scores = IsSeason ? controls.ToArray() : new[] { scoreTicks[0] / Hz, scoreTicks[1] / Hz }, goal = mode == "coop" ? Goal : 0,
                players = Array.ConvertAll(players, p => new {
                    slot = p.Slot, online = p.Token != null, x = p.X, y = p.Y, z = p.Z, yaw = p.Yaw, pitch = p.Pitch,
                    bodyYaw = p.BodyYaw, spinning = p.Spinning, spinSeq = p.SpinSequence,
                    lifeId = p.LifeId, groundY = ShadowFloor(p),
                    contactSeq = p.ContactSeq, contactKind = p.ContactKind, landSeq = p.LandSeq, spaceBlocked = p.SpaceBlocked,
                    hp = p.Hp, maxHp = MaxHp(p), respawn = SecondsToRevive(p), team = p.Team,
                    ammo = p.Ammo, heat = p.HeatTenths / 10.0, heatLimit = HeatLimit(p), cooling = Cooling(p),
                    shotHeat = ShotHeat(p), heatProtection = true, canFireNext = CanFireNext(p), fireWaitReason = FireWaitReason(p),
                    heatProfile = p.Infantry ? InfantryHeat(p.Burst).code : null,
                    chassisProfile = p.Infantry && mode=="league" ? (p.PowerChassis?"power":"hp") : null,
                    level = p.Infantry && mode!="league" ? (int?)10 : null,
                    heatLocked = p.HeatLocked, weak = p.Weak, invincible = tick < p.ProtectionUntil,
                    leaguePad = LeaguePad(p), cupPad = CupPad(p), atSupply = AtSupply(p), maxAmmoPacks = MaxAmmoPacks(p,AtSupply(p)),
                    buybackCost = BuybackCost(), flashPanel = tick < p.FlashUntil ? p.FlashPanel : "",
                    role = p.Role, stance = p.Air ? "air" : p.Low ? "low" : "standing",
                    eyeHeight = p.Eye, bodyHeight = p.Height, bodyScale = p.BodyScale, blockedStand = p.BlockedStand
                }),
                balls = balls.ConvertAll(b => new { x = b.X, y = b.Y, z = b.Z, team = b.Team, diameter = b.Diameter }),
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
        ResetPings();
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
        foreach (Zone z in zones) { z.Reset(); if(mode=="outpost") ResetCup(z); }
        ResetCupStructures();
        foreach (Player p in players) p.Hp = 0;
        foreach (Player p in players) {
            p.Ammo = p.Role == 7 ? (mode == "league" ? 750 : 300) : 0;
            p.Deaths = p.Buybacks = p.SupplyAllowance = 0;
            Spawn(p);
        }
    }

    private void Spawn(Player p)
    {
        ResetShooterMotion(p);
        p.Spinning=false;
        double oldX=p.X, oldY=p.Y, oldZ=p.Z;
        p.BodyYaw = p.Team == 0 ? 0 : Math.PI;
        p.X = p.Team == 0 ? 20 : Width - 20;
        p.Z = mode == "duel" ? Depth / 2 : Depth / 2 + (p.Slot == 0 ? -3 : 3);
        if (IsSeason) PlaceAtStart(p);
        p.Y = Surface(p.X, p.Z);
        if (p.Token != null && !FindClearSpace(p, IsSeason, false)) {
            p.X=oldX; p.Y=oldY; p.Z=oldZ; p.Hp=0; p.SpaceBlocked=true;
            return;
        }
        ResetContact(p);
        p.Yaw = p.BodyYaw;
        p.Pitch = 0;
        p.Hp = MaxHp(p);
        p.Weak = p.HeatLocked = false;
        p.HeatTenths = p.FlashUntil = p.ProtectionUntil = p.PaidWeakUntil = p.LastCombat = 0;
        p.CupHealRemainder=0;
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
        TickCupStructures();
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
        }
        CaptureShotPoses();
        foreach (Player p in players) {
            if (p.Hp == 0) continue;
            AdvancePlayer(p);
            if ((p.FireHeld || p.FireTap) && p.NextBall <= tick) EmitToken(p);
            p.FireTap = false;
        }
        // All new projectiles start at this interval's initial camera pose.
        // Players and balls then advance over the same (tick-1,tick] interval.
        MoveVehicles();
        CapturePhysicalMotion();
        foreach (Player p in players)
            if(p.Hp>0 && p.BlockedStand && CanRise(p)) p.BlockedStand=false;
        MoveBalls();
        if (phase=="ended") return;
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

    private static void ResetShooterMotion(Player p)
    {
        p.PhysicsVx=p.PhysicsVy=p.PhysicsVz=0;
        p.PhysicsSampleValid=false;
    }

    private void CapturePhysicalMotion()
    {
        foreach(Player p in players) {
            Motion movement=motions[p.Slot];
            if(p.Hp<=0 || p.Token==null || !movement.Active) {ResetShooterMotion(p);continue;}
            p.PhysicsVx=(p.X-movement.InitialX)*terrain.MetresX*simulation.tickHz;
            p.PhysicsVy=(p.Y-movement.InitialY)*simulation.tickHz;
            p.PhysicsVz=(p.Z-movement.InitialZ)*terrain.MetresZ*simulation.tickHz;
            p.PhysicsSampleX=p.X;p.PhysicsSampleY=p.Y;p.PhysicsSampleZ=p.Z;
            p.PhysicsSampleValid=true;
        }
    }

    // Emission remains at the interval start. Its inherited velocity is the
    // last completed displacement/dt (at most one tick old), after collisions
    // and push resolution. Starting/stopping/reversing therefore has a documented
    // one-tick sampling transition. Never infer actual velocity from input keys.
    private void ApplyShooterMotion(Player p,Ball ball)
    {
        if(!simulation.inheritShooterMotion)return;
        // Spawn resets this explicitly; also reject stale samples after a test
        // fixture or a future teleport changes the body position discontinuously.
        if(!p.PhysicsSampleValid || Math.Abs(p.X-p.PhysicsSampleX)>1e-9 ||
           Math.Abs(p.Y-p.PhysicsSampleY)>1e-9 || Math.Abs(p.Z-p.PhysicsSampleZ)>1e-9)
            ResetShooterMotion(p);
        double dt=1.0/simulation.tickHz;
        ball.Dx+=p.PhysicsVx*dt/terrain.MetresX;
        ball.Vy+=p.PhysicsVy;
        ball.Dz+=p.PhysicsVz*dt/terrain.MetresZ;
    }

    private void MoveBalls()
    {
        double dt=1.0/simulation.tickHz;
        impacts.RemoveAll(effect => tick >= effect.Until);
        for (int i = balls.Count - 1; i >= 0; i--)
        {
            Ball b = balls[i];
            if (b.TicksLeft-- <= 0)
            {
                ResolveShot(b,false,"expired",null,"");
                balls.RemoveAt(i);
                continue;
            }
            // Exact displacement over this fixed step under constant gravity.
            // All three contact paths below consume this same curved-path chord.
            b.Dy=b.Vy*dt-.5*simulation.gravity*dt*dt;
            b.Vy-=simulation.gravity*dt;
            double nearest=terrain.FirstTokenContact(b.X,b.Y,b.Z,b.Dx,b.Dy,b.Dz);
            int structure=mode=="outpost" ? CupTokenContact(b,ref nearest) : -1;
            Player target=null;
            string panel="";
            foreach (Player p in players)
            {
                if(p.Slot==b.Owner || p.Hp==0 || p.Token==null) continue;
                string face;
                double contact;
                if(TraceShotAgainstPlayer(b,p,out contact,out face) && contact<nearest) {
                    nearest=contact;target=p;panel=face;structure=-1;
                }
            }
            if(nearest<=1) {
                bool scored=target!=null && target.Team!=b.Team && tick>=target.ProtectionUntil && !String.IsNullOrEmpty(panel);
                if(scored) ApplyHit(target,b,panel);
                if(structure>=0) {scored=HitCupContact(lastCupContact,b);panel=b.ReceiverId;}
                ResolveShot(b,scored,scored?"armor":target!=null?(target.Team==b.Team?"friendly":"body_or_protected"):structure>=0?b.BuildingReason:"terrain",target,panel);
                impacts.Add(new Impact{X=b.X+nearest*b.Dx,Y=b.Y+nearest*b.Dy,Z=b.Z+nearest*b.Dz,
                    Scored=scored,Until=tick+Hz/3});
                balls.RemoveAt(i);
                if(phase=="ended")return;
            } else {
                b.X+=b.Dx;b.Y+=b.Dy;b.Z+=b.Dz;
                if(b.TicksLeft==0) { ResolveShot(b,false,"expired",null,"");balls.RemoveAt(i); }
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
