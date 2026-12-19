using System;
using System.Collections.Generic;

// The house game's miniature tokens. Both WebGL and the room use these same
// convex pieces. Body Y follows the current animation height; rigid board Y uses
// its catalogued reference height and the same lowered mounting transform everywhere.
internal static class ArcadeBody
{
    public sealed class Part
    {
        public double[][] vertices { get; set; }
        public int[][] faces { get; set; }
        public string material { get; set; }
        public string panel { get; set; }
        public int face { get; set; }
        public double rigidMountY { get; set; }
        public double rigidHalfHeight { get; set; }
        public double rigidReferenceHeight { get; set; }
        public double rigidGroundClearance { get; set; }
        internal double[][] Planes;
    }

    private static readonly Dictionary<string, List<Part>> Models = MakeCatalog();
    internal static object Graphics() { return Models; }

    // A prism can be extruded along any of the three local axes.
    private static Part Prism(double[] origin, int axis, double depth, double[][] outline, string mat)
    {
        int count = outline.Length, u = (axis + 1) % 3, v = (axis + 2) % 3;
        var p = new Part { vertices = new double[count * 2][], faces = new int[count + 2][],
            material = mat, panel = "", face = -1 };
        p.faces[0] = new int[count];
        p.faces[1] = new int[count];
        for (int n = 0; n < count; n++)
        {
            int next = (n + 1) % count;
            for (int end = 0; end < 2; end++)
            {
                double[] xyz = (double[])origin.Clone();
                xyz[axis] += (end * 2 - 1) * depth;
                xyz[u] += outline[n][0];
                xyz[v] += outline[n][1];
                p.vertices[n + end * count] = xyz;
            }
            p.faces[0][count - 1 - n] = n;
            p.faces[1][n] = n + count;
            p.faces[n + 2] = new[] { n, next, next + count, n + count };
        }
        p.Planes = new double[p.faces.Length][];
        for (int i = 0; i < p.faces.Length; i++)
        {
            int[] ids = p.faces[i];
            double[] a = p.vertices[ids[0]], b = p.vertices[ids[1]], c = p.vertices[ids[2]];
            double bx = b[0]-a[0], by = b[1]-a[1], bz = b[2]-a[2];
            double cx = c[0]-a[0], cy = c[1]-a[1], cz = c[2]-a[2];
            double x = by*cz-bz*cy, y = bz*cx-bx*cz, z = bx*cy-by*cx;
            double length = Math.Sqrt(x*x+y*y+z*z);
            x /= length; y /= length; z /= length;
            p.Planes[i] = new[] { x,y,z, -(x*a[0]+y*a[1]+z*a[2]) };
        }
        return p;
    }

    private static double[][] Rounded(double a, double b, double trim)
    {
        double k = Math.Min(Math.Min(a,b)*.75,trim);
        return new[] { new[]{-a+k,-b},new[]{a-k,-b},new[]{a,-b+k},new[]{a,b-k},
            new[]{a-k,b},new[]{-a+k,b},new[]{-a,b-k},new[]{-a,-b+k} };
    }
    private static double[][] Disc(double a, double b, int sides)
    {
        var points = new double[sides][];
        for (int i=0;i<sides;i++)
        {
            double angle = i * Math.PI * 2 / sides;
            points[i] = new[]{a*Math.Cos(angle), b*Math.Sin(angle)};
        }
        return points;
    }

    internal static double HalfWidth(int role) { return role==1 ? .32 : role==4 ? .255 : .285; }
    internal static double HalfLength(int role) { return role==1 ? .39 : .35; }
    internal const double HubExtent=.012+.073+.005;
    internal const double PlateExtent=.012+.022;
    internal const double ReferenceHeight=.93;
    internal const double ChassisBottom=.18, ChassisTop=.62;

    private static void RigidBoard(Part part, string name, int face, double halfHeight)
    {
        part.panel=name; part.face=face;
        part.rigidMountY=.485; part.rigidHalfHeight=halfHeight;
        part.rigidReferenceHeight=ReferenceHeight; part.rigidGroundClearance=.009;
    }

    // These catalog fields also travel in bodies.json and are applied by the GPU
    // and the ideal-corner observer. All returned heights are physical metres.
    internal static double PartY(Part part, double y, double height, double bodyScale)
    {
        if(part.rigidReferenceHeight<=0) return y*height;
        double reference=part.rigidReferenceHeight*bodyScale;
        double center=Math.Max(part.rigidMountY*height,
            part.rigidHalfHeight*reference+part.rigidGroundClearance*bodyScale);
        return center+(y-part.rigidMountY)*reference;
    }

    internal struct Bounds
    {
        internal double MinX, MaxX, MinY, MaxY, MinZ, MaxZ;
    }

    // Local X/Z axes match the catalog, before the vehicle's body-yaw rotation.
    // The bounds include the whole solid frame, not just its dark inset.
    internal static Bounds[] RigidBounds(int role, double height, double bodyScale)
    {
        List<Part> parts;
        if(!Models.TryGetValue(role.ToString(System.Globalization.CultureInfo.InvariantCulture),out parts)) return new Bounds[0];
        var result=new List<Bounds>();
        foreach(Part part in parts)
        {
            if(part.rigidReferenceHeight<=0) continue;
            var b=new Bounds {MinX=double.MaxValue, MinY=double.MaxValue, MinZ=double.MaxValue,
                MaxX=double.MinValue, MaxY=double.MinValue, MaxZ=double.MinValue};
            foreach(double[] vertex in part.vertices)
            {
                double x=vertex[0]*bodyScale, y=PartY(part,vertex[1],height,bodyScale), z=vertex[2]*bodyScale;
                b.MinX=Math.Min(b.MinX,x); b.MaxX=Math.Max(b.MaxX,x);
                b.MinY=Math.Min(b.MinY,y); b.MaxY=Math.Max(b.MaxY,y);
                b.MinZ=Math.Min(b.MinZ,z); b.MaxZ=Math.Max(b.MaxZ,z);
            }
            result.Add(b);
        }
        return result.ToArray();
    }

    internal static double CollisionHeight(int role, double height, double bodyScale)
    {
        double top=height;
        foreach(Bounds b in RigidBounds(role,height,bodyScale)) top=Math.Max(top,b.MaxY);
        return top;
    }

    private static Dictionary<string, List<Part>> MakeCatalog()
    {
        var result = new Dictionary<string,List<Part>>();
        foreach (int role in new[]{1,3,4,7})
        {
            var parts = new List<Part>();
            double width = HalfWidth(role);
            double length = HalfLength(role);
            parts.Add(Prism(new[]{0,.33,0},1,.15,Rounded(length,width,.11),"underbody"));
            parts.Add(Prism(new[]{0,.54,0},1,.08,Rounded(length-.035,width-.015,.10),"shell"));

            for (int sign=-1;sign<=1;sign+=2)
            {
                foreach (int end in new[]{-1,1})
                {
                    double side = sign*(width+.012), along = end*(length-.115);
                    parts.Add(Prism(new[]{side,.19,along},0,.054,Disc(.17,.125,12),"tire"));
                    parts.Add(Prism(new[]{side+sign*.056,.19,along},0,.013,Disc(.093,.067,8),"rim"));
                    parts.Add(Prism(new[]{side+sign*.073,.19,along},0,.005,Disc(.043,.032,6),"hub"));
                }
                // A small board spans half the matching main-chassis face in
                // both directions. Turret and wheels are not the chassis face.
                // Keep every heavy-board dimension and bevel exactly as before.
                double boardHalfHeight=role==1 ? .14 : (ChassisTop-ChassisBottom)/4;
                var nose = Prism(new[]{0,.485,sign*(length+.012)},2,.022,
                    Rounded(width*(role==1?.65:.5),boardHalfHeight,.045),"frame");
                RigidBoard(nose,sign>0?"front":"back",sign>0?1:0,boardHalfHeight); parts.Add(nose);
                var flank = Prism(new[]{sign*(width+.034),.485,0},0,.022,
                    Rounded(boardHalfHeight,length*(role==1?.54:.5),.044),"frame");
                RigidBoard(flank,sign>0?"right":"left",sign>0?1:0,boardHalfHeight); parts.Add(flank);
            }
            parts.Add(Prism(new[]{0,.665,-.018},1,.053,Disc(.16,.16,12),"rim"));
            if(role==1)
            {
                parts.Add(Prism(new[]{0,.79,-.018},1,.098,Rounded(.235,.215,.077),"shell"));
                parts.Add(Prism(new[]{0,.79,.213},2,.013,Rounded(.135,.045,.019),"glass"));
                for(int side=-1;side<=1;side+=2)
                    parts.Add(Prism(new[]{side*.115,.916,-.055},1,.038,Rounded(.126,.051,.035),"accent"));
                for(int row=-1;row<=1;row++)
                    parts.Add(Prism(new[]{0,.896,row*.038-.04},1,.008,Rounded(.008,.055,.004),"vents"));
            }
            else if(role==7)
            {
                parts.Add(Prism(new[]{0,.785,0},1,.084,Disc(.195,.18,6),"shell"));
                parts.Add(Prism(new[]{0,.91,0},1,.043,Disc(.118,.118,6),"accent"));
                parts.Add(Prism(new[]{0,.79,.159},2,.013,Rounded(.088,.033,.015),"glass"));
            }
            else
            {
                parts.Add(Prism(new[]{0,.78,-.028},1,.083,Rounded(.185,.152,.068),"shell"));
                parts.Add(Prism(new[]{0,.788,.152},2,.008,Rounded(.083,.034,.012),"glass"));
                if(role==3)
                    parts.Add(Prism(new[]{0,.902,.017},1,.039,Rounded(.118,.081,.052),"accent"));
                else foreach(int side in new[]{-1,1})
                    parts.Add(Prism(new[]{side*.081,.884,-.01},1,.023,Rounded(.14,.032,.025),"accent"));
            }
            result[role.ToString(System.Globalization.CultureInfo.InvariantCulture)] = parts;
        }
        return result;
    }

    // Return the first visible solid along one game-token step. The lit outside
    // face scores. Backs and rims of the same board are plain solid surfaces.
    internal static bool Trace(int role, double height, double bodyScale, double yaw, double fromX, double fromY,
        double fromZ, double toX, double toY, double toZ, out double fraction, out string panel)
    {
        fraction = 1; panel = "";
        if (height<=0 || bodyScale<=0 || Math.Min(fromY,toY)>CollisionHeight(role,height,bodyScale) || Math.Max(fromY,toY)<0 ||
            Math.Min(fromX,toX)>.65 || Math.Max(fromX,toX)<-.65 ||
            Math.Min(fromZ,toZ)>.65 || Math.Max(fromZ,toZ)<-.65) return false;
        double c=Math.Cos(yaw), s=Math.Sin(yaw);
        double x=-fromX*s+fromZ*c, z=fromX*c+fromZ*s;
        double dx=(-toX*s+toZ*c)-x, dz=(toX*c+toZ*s)-z;
        List<Part> parts;
        if(!Models.TryGetValue(role.ToString(System.Globalization.CultureInfo.InvariantCulture),out parts)) return false;
        bool hit=false;
        foreach(Part part in parts)
        {
            double verticalScale=part.rigidReferenceHeight>0 ? part.rigidReferenceHeight*bodyScale : height;
            double offset=PartY(part,0,height,bodyScale);
            double y=(fromY-offset)/verticalScale, dy=(toY-fromY)/verticalScale;
            double near=0, far=fraction;
            int entry=-1;
            bool intersects=true;
            for(int i=0;i<part.Planes.Length;i++)
            {
                double[] plane=part.Planes[i];
                double d=plane[0]*x+plane[1]*y+plane[2]*z+plane[3];
                double v=plane[0]*dx+plane[1]*dy+plane[2]*dz;
                if(Math.Abs(v)<1e-10) { if(d>1e-8) { intersects=false; break; } continue; }
                double t=-d/v;
                if(v<0 && t>=near) { near=t; entry=i; }
                if(v>0) far=Math.Min(far,t);
                if(near>far+1e-9) { intersects=false; break; }
            }
            if(!intersects || near>fraction || (hit && near>=fraction-1e-9))continue;
            fraction=near; panel=entry==part.face ? part.panel : ""; hit=true;
        }
        return hit;
    }
}
