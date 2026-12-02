using System;
using System.IO;
using System.Collections.Generic;
using System.Text;

// Five-centimetre horizontal grid. Preserve each support surface and each vertical
// band occupied by real triangles so the space below an overhead deck remains open.
internal sealed class ArenaTerrain
{
    internal const double ScaleX = .28, ScaleZ = 16.0 / 60;
    private const int PerMeter = 20;
    internal readonly double MetresX, MetresZ;
    internal const double BodyScale = 2.0/3;
    private readonly double walkRadius;
    private readonly int Columns, Rows;
    private readonly float[] floor;
    private readonly List<float>[] supports;
    private readonly List<Span>[] solidSpans;
    private readonly ulong[] lower, upper;
    private readonly Dictionary<int, Span> edges = new Dictionary<int, Span>();
    private struct Span { internal float low, high; }
    private const double VerticalStep = .035, Bottom = -.48;
    private const double MeshHeightTolerance = 1.0/1024;
    internal const double StandingHeight = ArcadeBody.ReferenceHeight, LowHeight = .19;
    private struct Point { internal double x, y, z; }

    internal ArenaTerrain(string meshPath, bool league = false)
    {
        walkRadius = .14 * BodyScale;
        MetresX = league ? 12.6 / 100 : ScaleX;
        MetresZ = league ? 8.6 / 60 : ScaleZ;
        Columns = 1 + (int)Math.Round(MetresX * 100 * PerMeter);
        Rows = 1 + (int)Math.Round(MetresZ * 60 * PerMeter);
        floor = new float[Columns * Rows];
        supports = new List<float>[floor.Length];
        solidSpans = new List<Span>[floor.Length];
        lower = new ulong[floor.Length]; upper = new ulong[floor.Length];
        for (int i = 0; i < floor.Length; i++)
        {
            floor[i] = Single.NegativeInfinity;
        }
        using (var read = new BinaryReader(File.OpenRead(meshPath)))
        {
            if (Encoding.ASCII.GetString(read.ReadBytes(8)) != "RMUF27V1")
                throw new InvalidDataException("场馆模型格式不符。");
            int vertices = read.ReadInt32(), indices = read.ReadInt32();
            int w = read.ReadInt32(), h = read.ReadInt32();
            if (vertices < 3 || vertices > 2000000 || indices < 3 || indices % 3 != 0 ||
                indices > 6000000 || w < 1 || h < 1 ||
                read.BaseStream.Length != 24L + vertices * 16L + indices * 4L + w * (long)h * 4L)
                throw new InvalidDataException("场馆模型不完整。");
            Point[] points = new Point[vertices];
            for (int i = 0; i < vertices; i++)
            {
                // X and Z in grid coordinates, Y in mesh metres.
                points[i].x = (read.ReadInt16() / 1024.0 + MetresX * 50) * PerMeter;
                points[i].y = read.ReadInt16() / 1024.0;
                points[i].z = (read.ReadInt16() / 1024.0 + MetresZ * 30) * PerMeter;
                read.ReadInt16();
                read.ReadInt64();
            }
            for (int i = 0; i < indices; i += 3)
            {
                int a = read.ReadInt32(), b = read.ReadInt32(), c = read.ReadInt32();
                if ((uint)a >= vertices || (uint)b >= vertices || (uint)c >= vertices)
                    throw new InvalidDataException("场馆三角面索引无效。");
                Raster(points[a], points[b], points[c]);
            }
        }
    }

    private void Raster(Point a, Point b, Point c)
    {
        double ux = b.x - a.x, uz = b.z - a.z, vx = c.x - a.x, vz = c.z - a.z;
        double den = ux * vz - uz * vx;
        double dy1 = b.y - a.y, dy2 = c.y - a.y;
        double nx = PerMeter * (dy1 * vz - dy2 * uz), nz = PerMeter * (dy2 * ux - dy1 * vx);
        bool steep = nx * nx + nz * nz > den * den * 2.25;
        if (steep)
        {
            // Preserve even rails and vertical walls too narrow to cover a grid vertex.
            MarkEdge(a, b);
            MarkEdge(b, c);
            MarkEdge(c, a);
            foreach (var edge in edges) MarkBand(edge.Key, edge.Value.low, edge.Value.high);
            edges.Clear();
        }
        if (Math.Abs(den) < 1e-10) return;
        int x0 = Math.Max(0, (int)Math.Ceiling(Math.Min(a.x, Math.Min(b.x, c.x)) - 1e-8));
        int x1 = Math.Min(Columns - 1, (int)Math.Floor(Math.Max(a.x, Math.Max(b.x, c.x)) + 1e-8));
        int z0 = Math.Max(0, (int)Math.Ceiling(Math.Min(a.z, Math.Min(b.z, c.z)) - 1e-8));
        int z1 = Math.Min(Rows - 1, (int)Math.Floor(Math.Max(a.z, Math.Max(b.z, c.z)) + 1e-8));
        for (int z = z0; z <= z1; z++)
        {
            for (int x = x0; x <= x1; x++)
            {
                double u = ((x-a.x)*vz - (z-a.z)*vx) / den;
                double v = (ux*(z-a.z) - uz*(x-a.x)) / den;
                if (u < -1e-8 || v < -1e-8 || u+v > 1.00000001) continue;
                int index = z * Columns + x;
                float y = (float)(a.y + dy1*u + dy2*v);
                if (y > floor[index]) floor[index] = y;
                MarkBand(index, y, y);
                if (!steep) AddSupport(index, y);
            }
        }
    }

    private void MarkEdge(Point a, Point b)
    {
        int steps = Math.Max(1, (int)Math.Ceiling(Math.Max(Math.Abs(b.x-a.x), Math.Abs(b.z-a.z))*2));
        for (int n = 0; n <= steps; n++)
        {
            double t = n / (double)steps;
            int ix = (int)Math.Round(a.x + (b.x-a.x)*t), iz = (int)Math.Round(a.z + (b.z-a.z)*t);
            if ((uint)ix >= Columns || (uint)iz >= Rows) continue;
            float y = (float)(a.y + (b.y-a.y)*t);
            int index = iz * Columns + ix;
            Span span;
            if (edges.TryGetValue(index, out span)) {
                span.low = Math.Min(span.low,y); span.high = Math.Max(span.high,y);
            } else { span.low = span.high = y; }
            edges[index] = span;
        }
    }

    private int Cell(double x, double z)
    {
        int ix = (int)Math.Round(x * MetresX * PerMeter), iz = (int)Math.Round(z * MetresZ * PerMeter);
        return ((uint)ix < Columns && (uint)iz < Rows) ? iz * Columns + ix : -1;
    }

    internal double Ground(double x, double z)
    {
        int cell = Cell(x, z);
        return cell < 0 ? Double.NegativeInfinity : floor[cell];
    }

    private void AddSupport(int cell, float y)
    {
        var layers = supports[cell];
        if (layers == null) supports[cell] = layers = new List<float>(3);
        foreach (float height in layers) if (Math.Abs(height - y) < .006) return;
        layers.Add(y);
    }

    private static int Band(double y)
    {
        return Math.Max(0, Math.Min(127, (int)Math.Floor((y-Bottom)/VerticalStep)));
    }

    private static ulong Mask(int first, int last)
    {
        return (UInt64.MaxValue << first) & (UInt64.MaxValue >> (63-last));
    }

    private void MarkBand(int cell, double y0, double y1)
    {
        int lo=Band(y0), hi=Band(y1);
        if (lo<64) lower[cell] |= Mask(lo, Math.Min(63,hi));
        if (hi>=64) upper[cell] |= Mask(Math.Max(0,lo-64),hi-64);
        // Retain the actual surface/solid span as well as the coarse bit mask.
        // A rigid panel can clear a 200 mm ledge by only 14 mm: rounding that
        // ledge up to a 35 mm band would create a collision that does not exist.
        var spans=solidSpans[cell];
        if(spans==null)solidSpans[cell]=spans=new List<Span>(2);
        float low=(float)Math.Min(y0,y1),high=(float)Math.Max(y0,y1);
        for(int i=spans.Count-1;i>=0;i--) {
            Span span=spans[i];
            if(high<span.low-.0001 || low>span.high+.0001)continue;
            low=Math.Min(low,span.low);high=Math.Max(high,span.high);spans.RemoveAt(i);
        }
        spans.Add(new Span {low=low,high=high});
    }

    private bool ClearColumn(int cell, double y0, double y1)
    {
        if (cell<0 || supports[cell]==null || y0<Bottom || y1<y0) return false;
        int lo=Band(y0), hi=Band(y1);
        return (lo>=64 || (lower[cell]&Mask(lo,Math.Min(hi,63)))==0) &&
            (hi<64 || (upper[cell]&Mask(Math.Max(0,lo-64),hi-64))==0);
    }

    // Nine body probes bound the playable avatar without assuming all floors are at one height.
    private static readonly double[] Px={0,-1,1,0,0,-.7071,.7071,-.7071,.7071};
    private static readonly double[] Pz={0,0,0,-1,1,-.7071,-.7071,.7071,.7071};

    // The skirt clears low mesh seams and the wheel controller handles steps.
    // Drive clearance above the wheels must include the actual chassis width.
    internal bool ClearBodyProbe(double x,double z,double foot,double height)
    {
        return ClearColumn(Cell(x,z),foot+Math.Min(.27,height*.80),foot+height);
    }

    // Unlike the suspension/chassis skirt, an armor frame occupies its complete
    // height. Use measured vertical spans, so neither its 6 mm floor gap nor a
    // small clearance above a ledge is lost to the coarse 35 mm body grid.
    internal bool ClearRigidProbe(double x,double z,double foot,double bottom,double top)
    {
        if(bottom<-.002 || top<bottom)return false;
        int cell=Cell(x,z);
        if(cell<0 || supports[cell]==null)return false;
        double start=foot+bottom,end=foot+top;
        var spans=solidSpans[cell];
        // Mesh vertices are quantised to 1/1024 m. Do not turn a sub-quantum
        // floor seam into a rigid snag, but keep larger overlaps blocking.
        if(spans!=null)foreach(Span span in spans)
            if(span.high>start+MeshHeightTolerance && span.low<end-MeshHeightTolerance)return false;
        return true;
    }

    internal bool HasRoom(double x, double z, double foot, double height)
    {
        for (int i=0;i<Px.Length;i++)
        {
            int cell=Cell(x+Px[i]*walkRadius/MetresX,z+Pz[i]*walkRadius/MetresZ);
            if (!ClearColumn(cell,foot+(i==0?.085:.117)*BodyScale,foot+height)) return false;
        }
        return true;
    }

    private double Support(int cell, double upperY)
    {
        if (cell<0 || supports[cell]==null) return Double.NegativeInfinity;
        double best=Double.NegativeInfinity;
        foreach(float y in supports[cell]) if(y<=upperY && y>best) best=y;
        return best;
    }

    internal double Landing(double x, double z, double upperY)
    {
        return Support(Cell(x,z),upperY);
    }

    internal bool CanStand(double x, double z, double from, out double y)
    {
        return CanStand(x,z,from,StandingHeight*BodyScale,out y);
    }

    internal bool CanStand(double x, double z, double from, double height, out double y)
    {
        y = Support(Cell(x,z),from+.07);
        if (Double.IsInfinity(y) || Math.Abs(y-from)>.095 || !HasRoom(x,z,y,height)) return false;
        for(int i=1;i<Px.Length;i++){
            double edge = Support(Cell(x+Px[i]*walkRadius/MetresX,z+Pz[i]*walkRadius/MetresZ),y+.12);
            if (Math.Abs(edge-y)>.19) return false;
        }
        return true;
    }

    internal bool ClearBall(double x, double z, double y)
    {
        return TokenSpanClear(Cell(x,z),y,y);
    }

    private bool TokenSpanClear(int cell,double startY,double endY)
    {
        double radius = .085*BodyScale;
        return ClearColumn(cell,Math.Min(startY,endY)-radius,Math.Max(startY,endY)+radius);
    }

    // Visit each crossed cell, even when a fast token only clips one corner.
    // Within a cell the swept height range expands monotonically from entry.
    internal double FirstTokenContact(double x,double y,double z,double dx,double dy,double dz)
    {
        double gridX=x*MetresX*PerMeter+.5, gridZ=z*MetresZ*PerMeter+.5;
        double stepX=dx*MetresX*PerMeter, stepZ=dz*MetresZ*PerMeter;
        int col=(int)Math.Floor(gridX),row=(int)Math.Floor(gridZ);
        int sx=Math.Sign(stepX),sz=Math.Sign(stepZ);
        double crossX=sx==0?double.PositiveInfinity:(col+(sx>0?1:0)-gridX)/stepX;
        double crossZ=sz==0?double.PositiveInfinity:(row+(sz>0?1:0)-gridZ)/stepZ;
        double strideX=sx==0?double.PositiveInfinity:1/Math.Abs(stepX);
        double strideZ=sz==0?double.PositiveInfinity:1/Math.Abs(stepZ);
        double enter=0;
        while(enter<=1) {
            if((uint)col>=Columns || (uint)row>=Rows)return enter;
            int cell=row*Columns+col;
            double leave=Math.Min(1,Math.Min(crossX,crossZ)), startY=y+dy*enter;
            if(!TokenSpanClear(cell,startY,startY))return enter;
            if(!TokenSpanClear(cell,startY,y+dy*leave)) {
                double lo=enter,hi=leave;
                for(int i=0;i<10;i++) {
                    double mid=(lo+hi)*.5;
                    if(TokenSpanClear(cell,startY,y+dy*mid))lo=mid;else hi=mid;
                }
                return hi;
            }
            if(leave>=1)break;
            if(crossX<=leave){col+=sx;crossX+=strideX;}
            if(crossZ<=leave){row+=sz;crossZ+=strideZ;}
            enter=leave;
        }
        return double.PositiveInfinity;
    }
}
