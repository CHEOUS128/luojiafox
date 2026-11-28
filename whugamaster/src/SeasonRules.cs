using System;
using System.Collections.Generic;
using System.Linq;

// All scores and clocks belong to a single room. Coordinates below refer to the
// game's floor plan (100 by 60); the two arenas use different scales.
public sealed partial class Game
{
    private sealed class Marker
    {
        internal readonly double X, Z;
        internal Marker(double x, double z) { X = x; Z = z; }
    }

    private sealed class Zone
    {
        internal string Name;
        internal int Home, Owner;
        internal Marker[] Pads;
        internal double Radius;
        internal bool Contested;
        internal readonly int[] Charge = new int[2];
        internal readonly int[] LastSeen = new int[2];
        internal void Reset()
        {
            Owner = Home;
            Charge[0] = Charge[1] = 0;
            LastSeen[0] = LastSeen[1] = -10 * Hz;
            Contested = false;
        }
    }

    private sealed class Impact
    {
        internal double X, Y, Z;
        internal bool Scored;
        internal int Until;
    }

    private readonly List<Impact> impacts = new List<Impact>();
    private readonly string[] resultReasons = {"控制度","全队有效伤害","全队余血"};
    private readonly int[] roles, coins = new int[2], controls = new int[2], damage = new int[2];
    private readonly int[] catchupTiers = new int[2], boughtLight = new int[2], boughtHeavy = new int[2];
    private readonly Zone[] zones;
    private readonly Marker[] supplies;
    private bool IsSeason { get { return mode == "league" || mode == "outpost"; } }

    private static Zone[] CreateZones(string mode)
    {
        if (mode == "league") return new[] {
            new Zone{Name="红方高地",Home=-1,Pads=new[]{new Marker(30.2,24.36)}, Radius=1.5},
            new Zone{Name="中央控制区",Home=-1,Pads=new[]{new Marker(50,30)}, Radius=1.5},
            new Zone{Name="蓝方高地",Home=-1,Pads=new[]{new Marker(69.8,35.52)}, Radius=1.5}
        };
        if (mode == "outpost") return new[] {
            new Zone{Name="R 前哨阵地",Home=0,Pads=new[]{new Marker(39,44.5),new Marker(46.4,27.7)},Radius=.85},
            new Zone{Name="B 前哨阵地",Home=1,Pads=new[]{new Marker(61,15.5),new Marker(53.6,32.3)},Radius=.85}
        };
        return new Zone[0];
    }

    public object Info()
    {
        lock(gate) {
            Advance();
            return new {mode,seats=players.Length,phase,roles=roles.ToArray(),players=players.Select(p =>
                new {slot=p.Slot,team=p.Team,role=p.Role,online=p.Token!=null}).ToArray()};
        }
    }

    private double Surface(double x, double z)
    {
        double y = terrain.Ground(x,z);
        return double.IsInfinity(y) ? 0 : y;
    }

    private object ZoneView(Zone z)
    {
        bool cup = mode == "outpost";
        double[] progress = { z.Charge[0]/(double)Hz, z.Charge[1]/(double)Hz };
        if (cup) {
            progress[1-z.Home] = z.Charge[1-z.Home]/(double)Hz;
            progress[z.Home] = 5 - progress[1-z.Home];
        }
        return new { name=z.Name,x=z.Pads[0].X,z=z.Pads[0].Z,r=z.Radius/terrain.MetresX,
            rx=z.Radius/terrain.MetresX,rz=z.Radius/terrain.MetresZ,shape=cup ? "ellipse" : "rect",
            points=z.Pads.Select(m=>new {x=m.X,z=m.Z,y=Surface(m.X,m.Z)}).ToArray(),
            owner=z.Owner,progress,contested=z.Contested };
    }

    private static Marker[] CreateSupplies(string mode)
    {
        double x=mode=="league" ? 12.22 : 6.5, z=mode=="league" ? 9.14 : 54;
        return new[]{new Marker(x,z),new Marker(100-x,60-z)};
    }

    private const double SupplyRadius = 1.35;

    private object SupplyView(int team)
    {
        Marker m=supplies[team];
        return new {x=m.X,z=m.Z,y=Surface(m.X,m.Z),r=SupplyRadius/terrain.MetresX,
            rx=SupplyRadius/terrain.MetresX,rz=SupplyRadius/terrain.MetresZ,team};
    }

    private bool ContainsPad(Player p, Marker m, double radius, bool rect=false)
    {
        double dx=(p.X-m.X)*terrain.MetresX, dz=(p.Z-m.Z)*terrain.MetresZ;
        if (rect) return Math.Abs(dx)<=radius && Math.Abs(dz)<=radius;
        return dx*dx+dz*dz<=radius*radius;
    }

    private bool AtSupply(Player p) { return IsSeason && ContainsPad(p,supplies[p.Team],SupplyRadius); }

    private void PlaceAtStart(Player p)
    {
        Marker s=supplies[0];
        double x=s.X,z=s.Z;
        if(mode=="league") {
            if(p.Role==1) { x=12.22;z=8.37; }
            else if(p.Role==3) { x=18.1;z=11.16; }
            else { x=6.27;z=15.49; }
        } else {
            x+= (p.Slot/2%2)*2.5; z-= (p.Slot/4)*3;
        }
        if (p.Team==1) {x=100-x;z=60-z;}
        // Some seats are around rails on the supplied mesh. Use the nearest
        // playable floor inside the team's supply so everyone can buy on arrival.
        for (int ring=0;ring<=9;ring++) for(int dz=-ring;dz<=ring;dz++) for(int dx=-ring;dx<=ring;dx++) {
            if(Math.Max(Math.Abs(dx),Math.Abs(dz))!=ring) continue;
            p.X=x+dx*.5;p.Z=z+dz*.5;
            if(!AtSupply(p)) continue;
            double foot=terrain.Ground(p.X,p.Z), landing;
            if(!double.IsInfinity(foot) && terrain.CanStand(p.X,p.Z,foot,out landing)) return;
        }
        throw new InvalidOperationException("场馆补给区没有可通行的出生位置。");
    }

    private int MaxHp(Player p)
    {
        if (!IsSeason) return 100;
        if (p.Role==1) return mode=="league" ? 450 : 600;
        if (p.Role==7) return 400;
        return mode=="league" ? 350 : 200;
    }
    private int HeatLimit(Player p)
    {
        if (p.Role==7) return 260;
        if (p.Role==1) return mode=="league" ? 250 : 300;
        return mode=="league" ? 88 : 40;
    }
    private int Cooling(Player p)
    {
        if (p.Role==7) return 30;
        if (p.Role==1) return mode=="league" ? 66 : 100;
        return mode=="league" ? 24 : 12;
    }

    private void EmitToken(Player p)
    {
        if(IsSeason && (p.HeatLocked || p.Weak || p.Ammo==0)) return;
        bool heavy=p.Role==1;
        // These are arcade input repeat intervals. All colour tokens follow the
        // same straight game-space path. They have no physical model.
        p.NextBall=tick+(!IsSeason ? Hz/3 : heavy ? Hz*3/4 : Hz/8);
        if(IsSeason) {
            p.Ammo--;
            p.LastCombat=tick;
            p.HeatTenths+=heavy ? 1000 : 100;
            p.HeatLocked=p.HeatTenths>10*HeatLimit(p);
        }
        // The same camera offset and board-relative animation apply to every room.
        double pitch=p.Pitch-5*Math.PI/180;
        const double speed=96.0/Hz;
        double planar=speed*Math.Cos(pitch);
        balls.Add(new Ball{X=p.X,Y=p.Y+p.Eye,Z=p.Z,
            Dx=planar*Math.Cos(p.Yaw),Dz=planar*Math.Sin(p.Yaw)*terrain.MetresX/terrain.MetresZ,
            Dy=speed*terrain.MetresX*Math.Sin(pitch),
            Owner=p.Slot,Team=p.Team,TicksLeft=3*Hz,Value=IsSeason ? (heavy ? 200 : 20) : 25});
    }

    private void AdvancePlayer(Player p)
    {
        if(tick%(Hz/10)==0) {
            p.HeatTenths=Math.Max(0,p.HeatTenths-Cooling(p));
            if(p.HeatTenths==0) p.HeatLocked=false;
        }
        if(p.PaidWeakUntil>0 && tick>=p.PaidWeakUntil) { p.Weak=false;p.PaidWeakUntil=0; }
        bool supply=AtSupply(p);
        if(p.Weak && p.PaidWeakUntil==0 && (supply || mode=="outpost" &&
            zones.Any(z=>z.Owner==p.Team && ContainsPad(p,z.Pads[0],z.Radius)))) {
            p.Weak=false;
            p.ProtectionUntil=mode=="league" ? tick : Math.Min(p.ProtectionUntil,Math.Max(tick,p.RevivedAt+10*Hz));
        }
        if(tick%Hz!=0) return;
        if(mode=="outpost" && p.Role==7 && supply) {
            int allowance=tick/(Hz*60)*100;
            p.Ammo+=allowance-p.SupplyAllowance;
            p.SupplyAllowance=allowance;
        }
        if(supply && p.Hp<MaxHp(p)) {
            int gap=controls[1-p.Team]-controls[p.Team];
            int percent=mode=="outpost" ? (tick>=240*Hz && tick-p.LastCombat>=6*Hz ? 25 : 10) :
                (gap>=400 ? 50 : gap>=200 ? 33 : 25);
            p.Hp=Math.Min(MaxHp(p),p.Hp+MaxHp(p)*percent/100);
        }
    }

    private void ApplyHit(Player target, Ball b, string panel)
    {
        target.FlashPanel=panel;target.FlashUntil=tick+Hz/3;
        int lost=Math.Min(target.Hp,b.Value);
        target.Hp-=lost;
        target.LastCombat=tick;
        damage[b.Team]+=lost;
        if(target.Hp!=0) return;
        target.Keys=0;target.FireHeld=target.FireTap=false;
        target.HeatTenths=0;target.HeatLocked=false;
        target.Deaths++;target.ReviveProgress=0;
        if(!IsSeason) {target.RespawnUntil=tick+3*Hz;return;}
        if(mode=="league") {
            controls[target.Team]=Math.Max(0,controls[target.Team]-10);
            target.ReviveNeeded=5*target.Deaths*Hz;
        } else {
            int remaining=10+(int)Math.Round(tick/(double)(10*Hz),MidpointRounding.AwayFromZero)+20*target.Buybacks;
            target.ReviveNeeded=remaining*Hz;
        }
    }

    private int ReviveTarget(Player p)
    {
        if (mode!="league") return p.ReviveNeeded;
        int gap=controls[1-p.Team]-controls[p.Team];
        int percent=gap>=400 ? 50 : gap>=200 ? 67 : 100;
        return (p.ReviveNeeded*percent+99)/100;
    }
    private double SecondsToRevive(Player p)
    {
        if (p.Hp>0) return 0;
        if (!IsSeason) return Math.Max(0,p.RespawnUntil-tick)/(double)Hz;
        int speed=mode=="outpost" && AtSupply(p) ? 4 : 1;
        return Math.Max(0,ReviveTarget(p)-p.ReviveProgress)/(double)(speed*Hz);
    }
    private int BuybackCost() {return mode=="outpost" ? 80*((tick+60*Hz-1)/(60*Hz))+20 : 0;}
    private void AdvanceRevive(Player p)
    {
        p.ReviveProgress+=mode=="outpost" && AtSupply(p) ? 4 : 1;
        if(p.ReviveProgress>=ReviveTarget(p)) Revive(p,false);
    }
    private void Revive(Player p,bool bought)
    {
        p.Hp=bought ? MaxHp(p) : MaxHp(p)/(mode=="league" ? 5 : 10);
        p.ProtectionUntil=tick+(bought ? 3 : 30)*Hz;
        p.RevivedAt=tick;
        p.Weak=true;p.PaidWeakUntil=bought ? p.ProtectionUntil : 0;
        p.LastCombat=tick;p.HeatTenths=0;p.HeatLocked=false;
        p.Keys=0;p.FireHeld=p.FireTap=false;
        if(bought) p.Buybacks++;
    }

    private const int PackPrice = 10;

    private int PacksLeftInRound(Player p)
    {
        if(mode!="outpost") return Int32.MaxValue;
        return p.Role==1 ? 100-boughtHeavy[p.Team] : (1000-boughtLight[p.Team])/10;
    }

    private int MaxAmmoPacks(Player p, bool atSupply)
    {
        if(!IsSeason || phase!="playing" || p.Token==null || p.Hp==0 || !atSupply ||
            (mode=="league" && p.Role==7)) return 0;
        return Math.Min(coins[p.Team]/PackPrice,PacksLeftInRound(p));
    }

    public void Shop(string token,string item,int seq, int quotedCost = -1, int quotedRound = -1, int packs = 1)
    {
        lock(gate) {
            Player p=Touch(token,Advance());
            if(seq<0) throw new ArgumentException("购买编号无效。");
            if(seq<p.LastShop) throw new InvalidOperationException("该请求已过期，请刷新当前房间。");
            if(seq==p.LastShop) {
                if(p.LastShopError!=null) throw new InvalidOperationException(p.LastShopError);
                return;
            }
            p.LastShop=seq;
            p.LastShopError=null;
            try { Exchange(p,item,quotedCost,quotedRound,packs); }
            catch(InvalidOperationException denied) { p.LastShopError=denied.Message; throw; }
            catch(ArgumentException invalid) { p.LastShopError=invalid.Message; throw; }
        }
    }

    private void Exchange(Player p,string item,int quotedCost,int quotedRound,int packs)
    {
        if(!IsSeason || phase!="playing") throw new InvalidOperationException("比赛开始后可以使用商店。");
        if(packs<=0 || packs>Int32.MaxValue/PackPrice || (item=="revive" && packs!=1))
            throw new ArgumentException("兑换数量无效。");
        int price=item=="ammo" ? packs*PackPrice : BuybackCost();
        if(quotedRound>=0 && quotedRound!=round) throw new InvalidOperationException("已进入新一局，请重新确认。");
        if(quotedCost>=0 && quotedCost!=price) throw new InvalidOperationException("兑换价格已经更新，请重新确认。");
        if(item=="revive") {
            if(mode!="outpost" || p.Hp!=0) throw new InvalidOperationException("双前哨争夺中，阵亡期间可以兑换立即复活。");
        } else if(item=="ammo") {
            if(p.Hp==0 || !AtSupply(p)) throw new InvalidOperationException("请在存活时回到己方补给区换弹。");
            if(mode=="league" && p.Role==7) throw new InvalidOperationException("联盟赛哨兵使用开局配给的弹量。");
            if(packs>PacksLeftInRound(p))
                throw new InvalidOperationException("所选弹量超过本队本局剩余的兑换额度。");
        } else throw new ArgumentException("没有这个兑换项目。");
        if(coins[p.Team]<price) throw new InvalidOperationException("团队金币不足。");
        coins[p.Team]-=price;
        if(item=="revive") {Revive(p,true); return;}
        int count=p.Role==1 ? packs : packs*10;
        p.Ammo+=count;
        if(p.Role==1) boughtHeavy[p.Team]+=count;else boughtLight[p.Team]+=count;
    }

    private void AdvanceSeason()
    {
        foreach(Zone z in zones) TickZone(z);
        if(tick%Hz==0) {
            int sec=tick/Hz;
            if(sec%60==1) {
                int grant=mode=="league" ? (sec>=181 ? 300 : 200) :
                    (sec==1 ? 800 : sec>=361 ? 300 : 100);
                coins[0]+=grant;coins[1]+=grant;
            }
            if(mode=="league") {
                foreach(Zone z in zones) if(z.Owner>=0) controls[1-z.Owner]=Math.Max(0,controls[1-z.Owner]-1);
            } else if(zones[0].Owner==zones[1].Owner) controls[zones[0].Owner]++;
        }
        if(mode=="league") {
            for(int i=0;i<2;i++) {
                int tiers=Math.Min(2,(controls[1-i]-controls[i])/200);
                if(tiers>catchupTiers[i]) {
                    coins[i]+=(tiers-catchupTiers[i])*200;
                    catchupTiers[i]=tiers;
                }
            }
        }
        if(tick==matchSeconds*Hz || mode=="league" && (controls[0]==0 || controls[1]==0)) EndSeason();
    }

    private void TickZone(Zone zone)
    {
        int active=0;
        foreach(Player p in players) {
            if(p.Hp==0 || p.Weak) continue;
            foreach(Marker m in zone.Pads) {
                if(!ContainsPad(p,m,zone.Radius,mode=="league")) continue;
                active|=1<<p.Team;
                zone.LastSeen[p.Team]=tick;
                break;
            }
        }
        if(mode=="league") {
            for(int i=0;i<2;i++) if(tick-zone.LastSeen[i]<2*Hz) active|=1<<i;
        }
        zone.Contested=active==3;
        if(zone.Contested) return;
        if(mode=="outpost") {
            int other=1-zone.Home;
            int direction=active==(1<<other) ? 1 : -1;
            zone.Charge[other]=Math.Max(0,Math.Min(5*Hz,zone.Charge[other]+direction));
            if(zone.Charge[other]==5*Hz) zone.Owner=other;
            else if(zone.Charge[other]==0) zone.Owner=zone.Home;
            return;
        }
        int team=active==1 ? 0 : active==2 ? 1 : -1;
        if (team>=0 && zone.Charge[1-team]>0) zone.Charge[1-team]--;
        else if(team>=0) zone.Charge[team]=Math.Min(5*Hz,zone.Charge[team]+1);
        else if(zone.Owner>=0) zone.Charge[zone.Owner]--;
        if(zone.Owner>=0 && zone.Charge[zone.Owner]==0) zone.Owner=-1;
        if(team>=0 && zone.Charge[team]==5*Hz) zone.Owner=team;
    }

    private void EndSeason()
    {
        phase="ended";
        int[] hp={0,0};
        foreach(Player p in players) hp[p.Team]+=p.Hp;
        int index=0;
        foreach(int[] pair in new[]{controls,damage,hp}) {
            if(pair[0]!=pair[1]) {
                result=(pair[0]>pair[1] ? "红方" : "蓝方")+"获胜 · "+resultReasons[index]+" "+pair[0]+" : "+pair[1];
                return;
            }
            index++;
        }
        result="平局 · 控制度、有效伤害和全队余血相同";
    }
}
