using System;
using System.Collections.Generic;

internal static class BodyTest
{
    private static int cases;
    private static void Expect(bool value,string label)
    {
        if(!value) throw new Exception(label);
        cases++;
    }
    private static string Contact(int role,double h,double yaw,double x,double y,double z,
        double tx,double ty,double tz)
    {
        // Test positions in the rotating miniature's coordinate frame.
        double c=Math.Cos(yaw),s=Math.Sin(yaw),t; string side;
        bool solid=ArcadeBody.Trace(role,h,1,yaw,z*c-x*s,y*h,z*s+x*c,
            tz*c-tx*s,ty*h,tz*s+tx*c,out t,out side);
        if(solid)Expect(t>=0 && t<=1,"contact outside the animated step");
        return solid?side:"air";
    }
    private static void Near(double actual,double expected,string label)
    {
        Expect(Math.Abs(actual-expected)<1e-10,label+": "+actual+" != "+expected);
    }
    private static string PhysicalContact(int role,double height,double scale,double x,double y,double z,
        double tx,double ty,double tz)
    {
        double t; string side;
        // World-facing direction at yaw zero is local +Z; lateral is local +X.
        return ArcadeBody.Trace(role,height,scale,0,z/scale,y,x/scale,tz/scale,ty,tx/scale,out t,out side)?side:"air";
    }
    private static void RigidGeometry(Dictionary<string,List<ArcadeBody.Part>> models)
    {
        const double scale=2.0/3, standing=.62, low=.19*scale;
        foreach(int role in new[]{1,3,4,7})
        {
            int count=0;
            foreach(var part in models[role.ToString()])
            {
                if(String.IsNullOrEmpty(part.panel))continue;
                count++;
                int along=part.panel=="front" || part.panel=="back" ? 0:2;
                double min=double.MaxValue,max=double.MinValue,minY=double.MaxValue,maxY=double.MinValue;
                foreach(var v in part.vertices) {min=Math.Min(min,v[along]);max=Math.Max(max,v[along]);minY=Math.Min(minY,v[1]);maxY=Math.Max(maxY,v[1]);}
                double expectedWidth=role==1 ? (along==0?.2773333333333333:.2808) :
                    along==2?.2333333333333333:role==4?.17:.19;
                double expectedHeight=role==1?.1736:.1364;
                Near((max-min)*scale,expectedWidth,"board width role "+role+" "+part.panel);
                foreach(double h in new[]{standing,.3,low})
                {
                    double bottom=ArcadeBody.PartY(part,minY,h,scale),top=ArcadeBody.PartY(part,maxY,h,scale);
                    Near(top-bottom,expectedHeight,"rigid height throughout lowering");
                    Expect(bottom>=.006-1e-10,"board keeps its floor clearance");
                    if(h==low) {Near(bottom,.006,"lowered bottom");Near(top,role==1?.1796:.1424,"lowered top");}
                }
                if(role!=1) {
                    double chassisWidth=2*(along==0?ArcadeBody.HalfWidth(role):ArcadeBody.HalfLength(role))*scale;
                    Near(expectedWidth/chassisWidth,.5,"half matching chassis face width");
                    Near(expectedHeight/.2728,.5,"half matching chassis face height");
                    Near(expectedWidth*expectedHeight/(chassisWidth*.2728),.25,"quarter rectangular chassis face area");
                }
            }
            Expect(count==4,"four rigid physical frames per role");
            var bounds=ArcadeBody.RigidBounds(role,low,scale);
            Expect(bounds.Length==4,"four collision frame bounds");
            foreach(var b in bounds) {
                Near(b.MinY,.006,"collision bottom follows shared mount");
                Near(b.MaxY,role==1?.1796:.1424,"collision top follows shared mount");
                Expect(b.MinX<b.MaxX && b.MinZ<b.MaxZ,"solid frame depth retained");
            }
            Near(ArcadeBody.CollisionHeight(role,low,scale),role==1?.1796:.1424,"envelope encloses low rigid plate");
            Near(ArcadeBody.CollisionHeight(role,standing,scale),standing,"standing envelope unchanged");
            var smaller=ArcadeBody.RigidBounds(role,.19*.5,.5);
            Near(smaller[0].MaxY-smaller[0].MinY,(role==1?.1736:.1364)*.75,"role geometry follows independent body scale");
            Near(smaller[0].MinY,.0045,"floor clearance scales with the catalog body");
            Near(ArcadeBody.CollisionHeight(role,.93*.5,.5),.93*.5,"reference height is not hard-coded to point six two metres");
            double upper=low+.008;
            Expect(PhysicalContact(role,low,scale,0,upper,1,0,upper,0)=="front","low frame above compressed body still scores");
            Expect(PhysicalContact(role,low,scale,0,.003,1,0,.003,0)=="air","below low frame does not become hidden armor");
        }
        // The colored external face still scores outside the dark recognition
        // inset. The old small-board edge is no longer a scoring surface.
        Expect(PhysicalContact(3,standing,scale,.085,.3007,1,.085,.3007,0)=="front","colored rim remains scoring armor");
        Expect(PhysicalContact(3,standing,scale,.11,.3007,1,.11,.3007,0)!="front","removed small-board width no longer scores");
        Expect(PhysicalContact(1,standing,scale,.12,.3007,1,.12,.3007,0)=="front","heavy scoring width remains unchanged");
    }
    internal static void Main()
    {
        foreach(int role in new[]{1,3,4,7}) foreach(double h in new[]{.93,.19})
        foreach(double yaw in new[]{0,.69,Math.PI})
        {
            Expect(Contact(role,h,yaw,0,.48,1,0,.48,-1)=="front","front");
            Expect(Contact(role,h,yaw,0,.48,-1,0,.48,1)=="back","back");
            Expect(Contact(role,h,yaw,1,.48,0,-1,.48,0)=="right","right");
            Expect(Contact(role,h,yaw,-1,.48,0,1,.48,0)=="left","left");
            Expect(Contact(role,h,yaw,1,.19,.25,-1,.19,.25)=="","wheel, not a board");
            Expect(Contact(role,h,yaw,0,2,0,0,0,0)=="","roof");
            Expect(Contact(role,h,yaw,0,.54,1.1,0,.54,.85)=="air","outside");
            Expect(Contact(role,h,yaw,1,1.6,0,-1,1.6,0)=="air","above");
        }
        var models=(Dictionary<string,List<ArcadeBody.Part>>)ArcadeBody.Graphics();
        foreach(var model in models.Values)
        {
            var names=new HashSet<string>();
            foreach(var p in model) if(p.face>=0) names.Add(p.panel);
            Expect(names.SetEquals(new[]{"front","back","left","right"}),"four faces in graphics");
        }
        RigidGeometry(models);
        Console.WriteLine("PASS: {0} shared model, pose, solid and illuminated face checks",cases);
    }
}
