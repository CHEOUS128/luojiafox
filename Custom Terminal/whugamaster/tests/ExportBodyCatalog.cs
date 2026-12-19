using System;
using System.Web.Script.Serialization;
internal static class ExportBodyCatalog
{
    static void Main() { Console.WriteLine(new JavaScriptSerializer().Serialize(ArcadeBody.Graphics())); }
}
