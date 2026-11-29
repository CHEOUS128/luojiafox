using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Drawing;
using System.Windows.Forms;

// Separate launcher so the current LAN match never needs to be stopped for a camera trial.
internal sealed class AutoAimLabWindow : Form
{
    private RoomServer server;
    private readonly Label status = new Label();
    internal AutoAimLabWindow()
    {
        Text = "whugamaster · 自瞄试验";
        Font = new Font("Microsoft YaHei UI", 10);
        ClientSize = new Size(540, 190);
        StartPosition = FormStartPosition.CenterScreen;
        var panel = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(20), RowCount = 3 };
        panel.RowStyles.Add(new RowStyle(SizeType.Absolute, 38));
        panel.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        panel.RowStyles.Add(new RowStyle(SizeType.Absolute, 40));
        panel.Controls.Add(new Label { Text = "仓库追踪代码 · 游戏镜头试验", Dock = DockStyle.Fill, AutoSize = true }, 0, 0);
        status.Dock = DockStyle.Fill;panel.Controls.Add(status, 0, 1);
        var open = new Button { Text = "打开试验画面", Dock = DockStyle.Fill, Enabled = false };
        panel.Controls.Add(open, 0, 2);Controls.Add(panel);
        open.Click += delegate { OpenTrial(); };
        Shown += delegate
        {
            try
            {
                server = new RoomServer("duel", 47926, 2);open.Enabled = true;
                status.Text = "请保持此窗口打开。关闭窗口即可停止试验。\r\n" + server.LocalAddress + "autoaim-lab.html";
                OpenTrial();
            }
            catch (Exception ex) { status.Text = "试验未启动：" + (ex is System.Net.Sockets.SocketException ? "试验端口已被使用，请关闭之前的试验窗口。" : ex.Message); }
        };
        FormClosed += delegate { if (server != null) server.Dispose(); };
    }
    private void OpenTrial()
    {
        if(server == null)return;
        try { Process.Start(new ProcessStartInfo(server.LocalAddress + "autoaim-lab.html") { UseShellExecute = true }); }
        catch (Exception) { status.Text = "请在浏览器打开 " + server.LocalAddress + "autoaim-lab.html"; }
    }
}

// Game observation/prediction worker. All inputs and outputs stay in the virtual match.
internal sealed class AutoAimBridge : IDisposable
{
    private readonly object gate = new object();
    private readonly Dictionary<string, Session> sessions = new Dictionary<string, Session>();
    private readonly Dictionary<string, DateTime> closedGameSessions = new Dictionary<string, DateTime>();
    private bool disposed;
    private readonly System.Threading.Timer reaper;
    private readonly string executable = Path.Combine(AppDomain.CurrentDomain.BaseDirectory,
        "autoaim_bridge", "bin", "whuga-autoaim-game.exe");
    internal AutoAimBridge()
    {
        reaper=new System.Threading.Timer(delegate { lock(gate) { if(!disposed)ReapIdle(); } },null,15000,15000);
    }
    private void ReapIdle()
    {
        DateTime now=DateTime.UtcNow;
        foreach(string old in sessions.Where(p=>(now-p.Value.LastUsed).TotalSeconds>120).Select(p=>p.Key).ToArray())
        { sessions[old].Dispose();sessions.Remove(old); }
        foreach(string old in closedGameSessions.Where(p=>(now-p.Value).TotalSeconds>120).Select(p=>p.Key).ToArray())closedGameSessions.Remove(old);
    }
    private sealed class Session : IDisposable
    {
        internal Process Process;
        internal readonly object Gate = new object();
        internal DateTime LastUsed = DateTime.UtcNow;
        internal int Sequence = -1;
        internal double Time = -1;
        internal bool Game;
        private int disposed;
        public void Dispose()
        {
            if (System.Threading.Interlocked.Exchange(ref disposed, 1) != 0 || Process == null) return;
            try
            {
                if (!Process.HasExited)
                {
                    // EOF lets the worker remove its own temporary camera configuration.
                    try { Process.StandardInput.Close(); } catch (IOException) { }
                    if (!Process.WaitForExit(500)) { Process.Kill(); Process.WaitForExit(500); }
                }
            }
            catch (InvalidOperationException) { }
            finally { Process.Dispose(); }
        }
    }
    internal object Status()
    {
        return new { available = File.Exists(executable), engine = "luojiafox-cpp-planner",
            mode = "virtual-match", message = File.Exists(executable) ? "仓库预测组件已安装" : "尚未安装本机算法组件" };
    }
    internal object Close(Dictionary<string, object> data)
    {
        Keys(data,"session","game");object value,gameValue;
        if(!data.TryGetValue("session",out value) || !(value is string) || !Regex.IsMatch((string)value,"\\A[a-f0-9]{32}\\z"))
            throw new ArgumentException("试验会话不正确。");
        bool game=data.TryGetValue("game",out gameValue) && Equals(gameValue,true);
        if(gameValue!=null && !(gameValue is bool))throw new ArgumentException("会话类型不正确。");
        lock(gate){
            Session s;
            if(sessions.TryGetValue((string)value,out s)){game|=s.Game;sessions.Remove((string)value);s.Dispose();}
            if(game){
                closedGameSessions[(string)value]=DateTime.UtcNow;
                foreach(string old in closedGameSessions.Where(p=>(DateTime.UtcNow-p.Value).TotalSeconds>120).Select(p=>p.Key).ToArray())closedGameSessions.Remove(old);
                while(closedGameSessions.Count>512)closedGameSessions.Remove(closedGameSessions.OrderBy(p=>p.Value).First().Key);
            }
        }
        return new { closed=true };
    }
    private static void Keys(Dictionary<string, object> data, params string[] allowed)
    {
        if (data == null || data.Keys.Any(k => !allowed.Contains(k))) throw new ArgumentException("观测含有未约定字段。");
    }
    private static double Number(Dictionary<string, object> data, string key, double min, double max)
    {
        object value;
        if (!data.TryGetValue(key, out value) || !(value is int || value is long || value is double || value is decimal)) throw new ArgumentException("缺少数值。");
        double n = Convert.ToDouble(value);
        if (double.IsNaN(n) || double.IsInfinity(n) || n < min || n > max) throw new ArgumentException("观测数值超出范围。");
        return n;
    }
    internal object Step(Dictionary<string, object> data)
    {
        return Step(data,null);
    }
    internal object Step(Dictionary<string, object> data, GameAimContext game)
    {
        Keys(data,"schema","session","seq","time","reset","camera","yaw","pitch","armors","observer");
        object schema, sessionValue, resetValue;
        if (!data.TryGetValue("schema",out schema) || !Equals(schema,"whuga-observation-v1") ||
            !data.TryGetValue("session",out sessionValue) || !(sessionValue is string) ||
            !Regex.IsMatch((string)sessionValue,"\\A[a-f0-9]{32}\\z") ||
            !data.TryGetValue("reset",out resetValue) || !(resetValue is bool)) throw new ArgumentException("观测协议不正确。");
        int seq=(int)Number(data,"seq",0,1000000000);
        if(Convert.ToDouble(data["seq"])!=seq)throw new ArgumentException("帧号须为整数。");
        double time=Number(data,"time",0,1000000);
        var payload=new Dictionary<string,object>(data);
        object observerValue;
        if(data.TryGetValue("observer",out observerValue)) {
            var observer=observerValue as Dictionary<string,object>;Keys(observer,"position");
            object coordinates;
            if(!observer.TryGetValue("position",out coordinates) || !(coordinates is System.Collections.IList) || ((System.Collections.IList)coordinates).Count!=3)
                throw new ArgumentException("缺少本机相机位置。");
            foreach(object c in (System.Collections.IList)coordinates)Number(new Dictionary<string,object>{{"coordinate",c}},"coordinate",-1000,1000);
        }
        if(game!=null) {
            if(!game.active)throw new InvalidOperationException("当前席位不能控制镜头。");
            if(observerValue==null)throw new ArgumentException("正式游戏需要本机相机位置。");
            double age=game.time-time;
            if(age<-.017 || age>.5) {
                var expired=new InvalidOperationException("观测已经过期，请重新获取。");
                expired.Data["aimObservationExpired"]=true;
                throw expired;
            }
            payload["prediction"]=new { speed=game.projectile.speedMetresPerSecond,gravity=game.simulation.gravity,
                delaySeconds=Math.Max(0,age),origin=game.cameraPosition };
        }
        Number(data,"yaw",-1000,1000); Number(data,"pitch",-Math.PI/2,Math.PI/2);
        object raw;
        if(!data.TryGetValue("camera",out raw))throw new ArgumentException("缺少相机信息。");
        var camera=raw as Dictionary<string,object>;
        Keys(camera,"width","height","fx","fy","cx","cy");
        double width=Number(camera,"width",16,8192),height=Number(camera,"height",16,8192);
        Number(camera,"fx",1,100000);Number(camera,"fy",1,100000);
        Number(camera,"cx",0,width);Number(camera,"cy",0,height);
        if(!data.TryGetValue("armors",out raw) || !(raw is System.Collections.IList))throw new ArgumentException("缺少装甲观测。");
        var armors=(System.Collections.IList)raw;
        if(armors.Count>16)throw new ArgumentException("装甲观测过多。");
        foreach(object item in armors)
        {
            var armor=item as Dictionary<string,object>;
            Keys(armor,"points","color","number","type","width","height");
            Number(armor,"width",.005,2);Number(armor,"height",.005,2);
            Number(armor,"number",0,9);
            object color,type,points;
            if(!armor.TryGetValue("color",out color) || !(Equals(color,"red") || Equals(color,"blue")) ||
                !armor.TryGetValue("type",out type) || !(Equals(type,"small") || Equals(type,"big")) ||
                !armor.TryGetValue("points",out points) || !(points is System.Collections.IList) || ((System.Collections.IList)points).Count!=4)
                throw new ArgumentException("装甲格式不正确。");
            foreach(object p in (System.Collections.IList)points)
            {
                var xy=p as System.Collections.IList;
                if(xy==null || xy.Count!=2)throw new ArgumentException("四点格式不正确。");
                var pair=new Dictionary<string,object>{{"x",xy[0]},{"y",xy[1]}};
                Number(pair,"x",0,width);Number(pair,"y",0,height);
            }
        }
        if(!File.Exists(executable))throw new InvalidOperationException("算法组件尚未安装，请先在房主电脑构建游戏算法组件。");
        string id=(string)sessionValue;
        Session s;
        lock(gate)
        {
            if(disposed)throw new InvalidOperationException("试验服务已经关闭。");
            DateTime closed;
            if(game!=null && closedGameSessions.TryGetValue(id,out closed) && (DateTime.UtcNow-closed).TotalSeconds<120)
                throw new InvalidOperationException("该观察会话已经关闭。");
            ReapIdle();
            if(!sessions.TryGetValue(id,out s))
            {
                if(sessions.Count>=12)throw new InvalidOperationException("算法会话过多，请关闭不用的窗口，稍后重试。");
                var start=new ProcessStartInfo(executable) { WorkingDirectory=Path.GetDirectoryName(executable),
                    UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true };
                var process=new Process{StartInfo=start};
                process.ErrorDataReceived += delegate(object sender,DataReceivedEventArgs e) { /* diagnostics stay out of protocol */ };
                // The worker protocol is UTF-8, including calibration provenance
                // and error text. The Windows ANSI code page can turn a CJK
                // trailing byte into a backslash and corrupt otherwise valid JSON.
                process.StartInfo.StandardOutputEncoding=new UTF8Encoding(false);
                process.StartInfo.StandardErrorEncoding=new UTF8Encoding(false);
                try { process.Start();process.BeginErrorReadLine(); }
                catch(Exception ex) { process.Dispose();throw new InvalidOperationException("算法组件启动失败："+ex.Message); }
                s=new Session{Process=process,Game=game!=null};sessions.Add(id,s);
            }
            if(s.Game!=(game!=null))throw new InvalidOperationException("观察会话类型不一致。");
            s.LastUsed=DateTime.UtcNow;
        }
        lock(s.Gate)
        {
            if(!(bool)resetValue && (seq<=s.Sequence || time<=s.Time))throw new ArgumentException("收到过期观测，请重新开始试验。");
            try
            {
                if(s.Process.HasExited)throw new IOException("算法组件已经退出。");
                var json=new JavaScriptSerializer();
                s.Process.StandardInput.WriteLine(json.Serialize(payload));s.Process.StandardInput.Flush();
                var read=s.Process.StandardOutput.ReadLineAsync();
                if(!read.Wait(3000))throw new IOException("算法处理超时。");
                string line=read.Result;
                if(line==null || line.Length>65536)throw new IOException("算法未返回有效结果。");
                var result=json.Deserialize<Dictionary<string,object>>(line);
                object returnedSeq;
                if(result==null || !result.TryGetValue("seq",out returnedSeq) || Convert.ToInt64(returnedSeq)!=seq)throw new IOException("算法结果与图像帧不对应。");
                s.Sequence=seq;s.Time=time;
                return result;
            }
            catch(Exception ex)
            {
                lock(gate){Session current;if(sessions.TryGetValue(id,out current) && ReferenceEquals(current,s))sessions.Remove(id);s.Dispose();}
                throw new InvalidOperationException("算法连接中断，请重新开始。"+ex.Message);
            }
        }
    }
    public void Dispose() { lock(gate){disposed=true;reaper.Dispose();foreach(var s in sessions.Values)s.Dispose();sessions.Clear();} }
}

internal static class AutoAimLabAssets
{
    // A small repeatable court, not a replacement for the competition arena.
    internal static byte[] Court()
    {
        double[][] p={new[]{-6.0,0.0,-4.0},new[]{6.0,0.0,-4.0},new[]{6.0,0.0,4.0},new[]{-6.0,0.0,4.0},
            new[]{-1.0,0.0,-.7},new[]{-1.0,1.5,-.7},new[]{-1.0,1.5,.7},new[]{-1.0,0.0,.7}};
        int[] faces={0,1,2,0,2,3,4,5,6,4,6,7};
        using(var memory=new MemoryStream())using(var w=new BinaryWriter(memory))
        {
            w.Write(Encoding.ASCII.GetBytes("RMUF27V1"));w.Write(p.Length);w.Write(faces.Length);w.Write(1);w.Write(1);
            foreach(var v in p){foreach(double c in v)w.Write((short)Math.Round(c*1024));w.Write((short)0);w.Write(new byte[]{145,158,164,255});w.Write(0);}
            foreach(int i in faces)w.Write(i);w.Write(new byte[]{255,255,255,255});return memory.ToArray();
        }
    }
}
