using System;

// Floating buttons belong to the Wi-Fi room. Their drawing and contact test
// share these exact boxes, independent of the decorative venue geometry.
public sealed partial class Game
{
    private sealed class CupButton
    {
        // x/z use the game's 100 by 60 floor plan. y and half-extents use scene metres.
        public double x { get; private set; }
        public double y { get; private set; }
        public double z { get; private set; }
        public double hx { get; private set; }
        public double hy { get; private set; }
        public double hz { get; private set; }

        internal CupButton(double x,double y,double z,double halfWidth,double halfHeight)
        {
            this.x=x; this.y=y; this.z=z;
            hx=hz=halfWidth; hy=halfHeight;
        }
    }

    private CupButton[][] cupButtons;

    private CupButton[][] CupButtons()
    {
        if(cupButtons!=null) return cupButtons;
        var result=new CupButton[4][];
        for(int i=0;i<result.Length;i++) {
            bool isBase=i>=2;
            double sign=(i%2==0) ? 1 : -1;
            double cx=50-sign*(isBase?11.589:3.024)/terrain.MetresX;
            double cz=30+sign*(isBase?0:3.900)/terrain.MetresZ;
            // A small triangle of buttons marks an outpost; a base has one larger cube.
            double[] offsetX=isBase ? new[]{0.0} : new[]{-.35,.35,0};
            double[] offsetZ=isBase ? new[]{0.0} : new[]{-.20,-.20,.40};
            double halfWidth=isBase?.31:.16, halfHeight=isBase?.22:.16;
            double top=terrain.Ground(cx,cz);
            // Visit every cell under the complete display so none of the buttons
            // merges into an irregular roof. This only runs once per new room.
            const double sample=.025;
            for(int j=0;j<offsetX.Length;j++)
                for(double dx=-halfWidth;dx<halfWidth+sample;dx+=sample)
                    for(double dz=-halfWidth;dz<halfWidth+sample;dz+=sample)
                        top=Math.Max(top,terrain.Ground(cx+(sign*offsetX[j]+dx)/terrain.MetresX,
                            cz+(sign*offsetZ[j]+dz)/terrain.MetresZ));
            double centerY=top+.11+halfHeight;
            var buttons=new CupButton[offsetX.Length];
            for(int j=0;j<buttons.Length;j++)
                buttons[j]=new CupButton(cx+sign*offsetX[j]/terrain.MetresX,centerY,
                    cz+sign*offsetZ[j]/terrain.MetresZ,halfWidth,halfHeight);
            result[i]=buttons;
        }
        cupButtons=result;
        return result;
    }

    private object[] CupStructureView()
    {
        if(mode!="outpost") return new object[0];
        CupButton[][] buttons=CupButtons();
        var view=new object[zones.Length];
        for(int i=0;i<view.Length;i++) {
            Zone zone=zones[i],outpost=zones[zone.Home];
            bool protectedBase=zone.IsBase && outpost.FullOwner==zone.Home &&
                outpost.Owner==zone.Home && outpost.BuildingHp>0;
            view[i]=new {kind=zone.IsBase?"base":"outpost",home=zone.Home,team=zone.FullOwner,
                hp=zone.BuildingHp,maxHp=zone.IsBase?10000:1000,@protected=protectedBase,
                alive=zone.BuildingHp>0,boxes=buttons[i]};
        }
        return view;
    }

    private static bool CupAxis(double offset,double delta,double half,ref double entry,ref double exit)
    {
        if(delta==0) return Math.Abs(offset)<=half;
        double a=(-half-offset)/delta,b=(half-offset)/delta;
        entry=Math.Max(entry,Math.Min(a,b)); exit=Math.Min(exit,Math.Max(a,b));
        return entry<=exit;
    }

    private int CupTokenContact(Ball b,ref double nearest)
    {
        if(mode!="outpost") return -1;
        CupButton[][] buttons=CupButtons();
        int hit=-1;
        for(int i=0;i<buttons.Length;i++) {
            if(zones[i].BuildingHp<=0) continue;
            foreach(CupButton box in buttons[i]) {
                double entry=0,exit=Math.Min(1,nearest);
                if(CupAxis((b.X-box.x)*terrain.MetresX,b.Dx*terrain.MetresX,box.hx,ref entry,ref exit) &&
                    CupAxis(b.Y-box.y,b.Dy,box.hy,ref entry,ref exit) &&
                    CupAxis((b.Z-box.z)*terrain.MetresZ,b.Dz*terrain.MetresZ,box.hz,ref entry,ref exit) &&
                    entry<nearest) {
                    nearest=entry;
                    hit=i;
                }
            }
        }
        return hit;
    }
}
