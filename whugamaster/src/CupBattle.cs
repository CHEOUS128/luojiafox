using System;
using System.Linq;

// Game-board coordinates. The outlined floor tiles are traced from RMUC 2027 figure 5-23.
// Each polygon is in metres relative to the centre, red at left, positive z toward the bottom.
public sealed partial class Game
{
    private Marker[] CupOutline(int side, params double[] xz)
    {
        double sign=side==0 ? 1 : -1;
        var result=new Marker[xz.Length/2];
        for(int i=0;i<result.Length;i++)
            result[i]=new Marker(50+sign*xz[2*i]/terrain.MetresX,30+sign*xz[2*i+1]/terrain.MetresZ);
        return result;
    }

    private Marker CupPad(int side,string name,double x,double z,double[] outline,params double[] hole)
    {
        Marker p=CupOutline(side,x,z)[0];
        p.Name=name;
        p.Outline=CupOutline(side,outline);
        p.Hole=CupOutline(side,hole);
        return p;
    }

    private Zone[] CupZones()
    {
        var result=new Zone[4];
        for(int side=0;side<2;side++) {
            string prefix=side==0 ? "R " : "B ";
            // The sample position of each tile is inside the playable coloured region.
            var station=CupPad(side,"前哨站",-2.45,3.75,new double[]{-3.11,3.88,-2.76,3.83,-2.74,3.57,-2.91,3.44,-3.22,3.44,-3.44,2.97,-2.47,2.97,-2.15,3.48,-2.15,4.25,-2.69,4.83,-3.51,4.83,-3.13,4.27});
            var high=CupPad(side,"中央高地",-3.18,0,new double[]{-3.66,-1.91,-1.59,-4.87,-1.38,-4.87,-1.38,-3.63,-2.78,-1.62,-2.78,2.07,-2.47,2.86,-3.44,2.86,-3.66,2.37});
            var home=CupPad(side,"基地",-10.1,0,new double[]{-13.19,-1.16,-11.8,-1.96,-9.78,-.87,-9.78,.89,-11.8,2.04,-13.19,1.23},
                -12.35,-.50,-11.58,-.98,-10.75,-.54,-10.75,.50,-11.60,.96,-12.35,.54);
            var fort=CupPad(side,"堡垒",-7.41,0,new double[]{-8.55,.03,-8,-1.05,-6.83,-1.05,-6.28,.03,-6.83,1.09,-8,1.09});
            result[side]=new Zone{Name=prefix+"前哨阵地",Home=side,Pads=new[]{station,high}};
            result[2+side]=new Zone{Name=prefix+"基地阵地",Home=side,IsBase=true,Pads=new[]{home,fort}};
        }
        return result;
    }

    private static bool InsideOutline(double x,double z,Marker[] ring)
    {
        bool inside=false;
        for(int i=0,j=ring.Length-1;i<ring.Length;j=i++) {
            Marker a=ring[j], b=ring[i];
            if((a.Z>z)!=(b.Z>z) && x < (b.X-a.X)*(z-a.Z)/(b.Z-a.Z)+a.X) inside=!inside;
        }
        return inside;
    }

    private bool OnCupFloor(Player p,Marker m)
    {
        if(!InsideOutline(p.X,p.Z,m.Outline) || InsideOutline(p.X,p.Z,m.Hole)) return false;
        return !p.Air && !p.OnRoof && p.Y==TopSupport(p.X,p.Z);
    }

    private object CupZoneView(Zone z)
    {
        int other=1-z.FullOwner;
        double[] progress=new double[2];
        progress[other]=z.Charge[other]/(double)Hz;
        progress[z.FullOwner]=5-progress[other];
        return new {name=z.Name,home=z.Home,owner=z.Owner,full=z.Owner==z.FullOwner && (z.IsBase||z.BuildingHp>0),
            contested=z.Contested,progress,x=z.Pads[0].X,z=z.Pads[0].Z,shape="polygon",points=z.PadViews};
    }

    private object CupPadView(Marker m)
    {
        return new {x=m.X,z=m.Z,y=TopSupport(m.X,m.Z),name=m.Name,
            outline=m.Outline.Select(v=>new {x=v.X,z=v.Z}).ToArray(),hole=m.Hole.Select(v=>new {x=v.X,z=v.Z}).ToArray()};
    }

    private void ResetCup(Zone z)
    {
        z.FullOwner=z.Home;z.DestroyedOnce=false;z.BuildingHp=z.IsBase?10000:1000;z.GainDisabledUntil=0;
        foreach(Marker m in z.Pads){m.LastTeam=-1;m.Seen[0]=m.Seen[1]=-10*Hz;}
        if(z.PadViews==null)z.PadViews=z.Pads.Select(CupPadView).ToArray();
    }

    private bool CupReader(Player p,Zone z,Marker pad)
    {
        if(p.Token==null || p.Weak || p.Hp<=0 || !OnCupFloor(p,pad))return false;
        if((pad.Name=="前哨站"||pad.Name=="基地")&&tick<z.GainDisabledUntil)return false;
        return pad.Name!="堡垒" || CupFortressEligible(p,z.Home);
    }

    private int CupPad(Player p)
    {
        if(mode=="outpost")
            for(int i=0;i<zones.Length;i++)
                foreach(Marker m in zones[i].Pads)
                    if(CupReader(p,zones[i],m) && (m.Name!="中央高地" || m.LastTeam==p.Team))return i;
        return -1;
    }

    private void TickCupZone(Zone z)
    {
        int active=0;
        foreach(Marker pad in z.Pads) {
            int entered=0;
            foreach(Player p in players) {
                if(!CupReader(p,z,pad))continue;
                entered|=1<<p.Team;
            }
            // On each continuous central-highland strip only the first team can activate.
            // If both arrive on the same tick with no incumbent, wait for a sole entrant.
            if(pad.Name=="中央高地") {
                if(pad.LastTeam>=0 && tick-pad.Seen[pad.LastTeam]>=2*Hz)pad.LastTeam=-1;
                if(pad.LastTeam<0 && (entered==1 || entered==2))pad.LastTeam=entered==1?0:1;
                entered=pad.LastTeam<0?0:entered & (1<<pad.LastTeam);
            }
            for(int side=0;side<2;side++) {
                if((entered & (1<<side))!=0)pad.Seen[side]=tick;
                if(tick-pad.Seen[side]<2*Hz)active|=1<<side;
            }
        }
        z.Contested=active==3;
        if(z.Contested)return;
        int challenger=1-z.FullOwner;
        bool advancing=z.BuildingHp==0 && !z.IsBase ? (active & (1<<z.FullOwner))==0 : active==(1<<challenger);
        int step=advancing ? 1 : -1;
        z.Charge[challenger]=Math.Max(0,Math.Min(5*Hz,z.Charge[challenger]+step));
        if(z.Charge[challenger]==5*Hz) {
            z.Owner=challenger;
            if(!z.IsBase && z.BuildingHp==0)RebuildCup(z,challenger);
        }else if(z.Charge[challenger]==0)z.Owner=z.FullOwner;
    }

    private void RebuildCup(Zone z,int team)
    {
        z.FullOwner=z.Owner=team;
        z.BuildingHp=500;
        z.Charge[0]=z.Charge[1]=0;
    }

    private bool HitCupBuilding(int index,Ball b)
    {
        // Compatibility rule-event injection used by historical ownership
        // tests. Live projectiles only enter through HitCupContact above.
        if(CupDefense(index))return false;
        return ApplyCupDamage(index,b.Team,b.Value);
    }
    private bool ApplyCupDamage(int index,int attackingTeam,int value)
    {
        Zone z=zones[index];
        if(z.BuildingHp<=0 || z.FullOwner==attackingTeam) return false;
        int lost=Math.Min(z.BuildingHp,value);
        z.BuildingHp-=lost;
        damage[attackingTeam]+=lost;
        EnsureCupStructures();cupRuntime[index].MinimumHp=Math.Min(cupRuntime[index].MinimumHp,z.BuildingHp);
        if(z.BuildingHp>0)return true;
        if(z.IsBase){EndSeason();return true;}
        LatchCupStop(z.Home,"first_destroyed");
        z.DestroyedOnce=true;
        if(z.Owner==attackingTeam)RebuildCup(z,attackingTeam);
        // When the tower falls first its current owner stays temporary. Retain any
        // existing capture progress. A completed capture now rebuilds for the other side.
        return true;
    }
}
