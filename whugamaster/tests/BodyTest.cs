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
        bool solid=ArcadeBody.Trace(role,h,yaw,z*c-x*s,y*h,z*s+x*c,
            tz*c-tx*s,ty*h,tz*s+tx*c,out t,out side);
        if(solid)Expect(t>=0 && t<=1,"contact outside the animated step");
        return solid?side:"air";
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
        Console.WriteLine("PASS: {0} shared model, pose, solid and illuminated face checks",cases);
    }
}
