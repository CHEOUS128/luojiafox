using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;

internal sealed class RoomServer : IDisposable
{
    internal const int DefaultPort = 47826;
    private const int MaxHeaders = 8192;
    private const int MaxBody = 32768;
    private readonly Dictionary<string, byte[]> files = new Dictionary<string, byte[]>();
    private readonly object gameLock = new object();
    private readonly Game game;
    private readonly AutoAimBridge autoAim = new AutoAimBridge();
    private readonly TcpListener listener;
    private readonly Dictionary<string, string> acceptedHosts;
    private volatile bool stopping;
    private int clients;
    internal readonly string Mode;
    internal readonly int Port;
    internal readonly string[] Addresses;
    internal string LocalAddress { get { return "http://127.0.0.1:" + Port + "/"; } }

    internal RoomServer(string mode, int port, int seats = 0)
    {
        if (port <= 0 || port > 65535) throw new ArgumentOutOfRangeException("port");
        Mode = mode;
        Port = port;
        bool league = mode == "league";
        string meshFile = league ? "league.mesh" : mode == "outpost" ? "game-cup-static.mesh" : "light.mesh";
        string meshPath = ArenaMeshPath(meshFile);
        byte[] geometry = File.ReadAllBytes(meshPath);
        using (SHA256 sha = SHA256.Create())
        {
            string digest = BitConverter.ToString(sha.ComputeHash(geometry)).Replace("-", "");
            string expected = mode == "outpost" ? Game.CupStaticMeshSha256().ToUpperInvariant() :
                league ? "425408305484AE2CF3B02EAF090CC31201AA15775FFA0BF4AC94D7165194F521" : "C85FEDB33EDECCAF214239C5D24E4B2D2F80A7BEC367BFEA88599E22016E6ACD";
            if (digest != expected)
                throw new InvalidDataException("场馆版本不一致。请重新复制 " + meshFile + "。");
        }
        // The renderer keeps its stable URL; only this room's authoritative
        // outpost mode receives the field with independently moving buildings.
        files.Add("/arena/" + (league ? "league.mesh" : "light.mesh"), geometry);
        if (mode == "outpost") files.Add("/building-assets.json", Game.CupAssetBytes());
        files.Add("/bodies.json", Encoding.UTF8.GetBytes(new JavaScriptSerializer().Serialize(ArcadeBody.Graphics())));
        files.Add("/autoaim-court.mesh", AutoAimLabAssets.Court());
        game = new Game(mode, meshPath, seats == 0 ? (league ? 4 : 2) : seats);
        foreach (string name in new[] { "index.html", "style.css", "match-hud.css", "seat-map.css", "seat-map.js", "game.js", "autoaim-client.js", "aim-control.js", "aim-quality.js", "reticle-hud.js", "venue-hall.js", "arena-render.js", "driving-effects.js", "field-pings.js", "key-bindings.js", "match-hud.js", "autoaim-lab.html", "autoaim-lab.css", "autoaim-lab.js", "field.png", "league-field.png", "match-font.ttf" })
        {
            using (Stream resource = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (resource == null) throw new FileNotFoundException("游戏文件不完整，请重新复制 EXE。", name);
                using (MemoryStream copy = new MemoryStream())
                {
                    resource.CopyTo(copy);
                    if (name != (league ? "field.png" : "league-field.png"))
                        files.Add(name == "league-field.png" ? "/field.png" : "/" + name, copy.ToArray());
                }
            }
        }
        Addresses = NetworkInterface.GetAllNetworkInterfaces()
            .Where(n => n.OperationalStatus == OperationalStatus.Up && n.NetworkInterfaceType != NetworkInterfaceType.Loopback)
            .OrderByDescending(n => n.NetworkInterfaceType == NetworkInterfaceType.Wireless80211)
            .ThenByDescending(n => n.NetworkInterfaceType == NetworkInterfaceType.Ethernet)
            .SelectMany(n => n.GetIPProperties().UnicastAddresses)
            .Select(ip => ip.Address).Where(ip => ip.AddressFamily == AddressFamily.InterNetwork && !IPAddress.IsLoopback(ip))
            .Select(ip => "http://" + ip + ":" + port + "/").Distinct().ToArray();
        acceptedHosts = Addresses.Concat(new[] { LocalAddress, "http://localhost:" + port + "/" })
            .Select(a => new Uri(a)).ToDictionary(u => u.Authority, u => u.GetLeftPart(UriPartial.Authority), StringComparer.OrdinalIgnoreCase);
        listener = new TcpListener(IPAddress.Any, port);
        listener.Server.ExclusiveAddressUse = true;
        listener.Start(32);
        new Thread(Accept) { IsBackground = true, Name = "whugamaster-room" }.Start();
    }

    private static string ArenaMeshPath(string file)
    {
        string local = AppDomain.CurrentDomain.BaseDirectory;
        string alongside = Path.Combine(local, "arena", file);
        if (File.Exists(alongside)) return alongside;
        string teamCopy = Path.Combine(local, "..", "luojiamaster", "程序", "arena", file);
        if (File.Exists(teamCopy)) return teamCopy;
        throw new FileNotFoundException("缺少真实场馆。请在游戏 EXE 旁建立 arena 文件夹，放入队内的 " + file + " 和 NOTICE.md，再建房。");
    }

    private void Accept()
    {
        try
        {
            while (!stopping)
            {
                TcpClient connection = listener.AcceptTcpClient();
                if (Interlocked.Increment(ref clients) > 32)
                {
                    Interlocked.Decrement(ref clients);
                    connection.Close();
                    continue;
                }
                ThreadPool.QueueUserWorkItem(Serve, connection);
            }
        }
        catch (ObjectDisposedException) { }
        catch (SocketException ex) { if (!stopping) Debug.WriteLine(ex); }
    }

    private sealed class RequestError : Exception
    {
        internal readonly int Status;
        internal RequestError(int status, string message) : base(message) { Status = status; }
    }

    // A stream reader can buffer some of the JSON body while reading headers.
    // Retain those bytes and measure Content-Length in bytes (including UTF-8).
    private static byte[] ReadRequest(NetworkStream stream, out string method, out string target,
                                      out Dictionary<string, string> headers)
    {
        byte[] buffer = new byte[MaxHeaders + MaxBody];
        int used = 0, headEnd = 0;
        while (headEnd == 0)
        {
            if (used >= MaxHeaders) throw new RequestError(400, "请求头太长。");
            int count = stream.Read(buffer, used, MaxHeaders - used);
            if (count == 0) throw new EndOfStreamException();
            int from = Math.Max(3, used);
            used += count;
            for (int i = from; i < used; i++)
            {
                if (buffer[i - 3] == 13 && buffer[i - 2] == 10 && buffer[i - 1] == 13 && buffer[i] == 10)
                {
                    headEnd = i + 1;
                    break;
                }
            }
        }
        string[] lines = Encoding.ASCII.GetString(buffer, 0, headEnd - 4).Split(new[] { "\r\n" }, StringSplitOptions.None);
        string[] request = lines[0].Split(' ');
        if (request.Length != 3 || !request[1].StartsWith("/") || request[1].StartsWith("//"))
            throw new RequestError(400, "无法识别请求。");
        method = request[0];
        target = request[1];
        headers = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        for (int i = 1; i < lines.Length; i++)
        {
            int colon = lines[i].IndexOf(':');
            if (colon <= 0) throw new RequestError(400, "请求头有误。");
            string key = lines[i].Substring(0, colon).Trim();
            if (headers.ContainsKey(key)) throw new RequestError(400, "请求头重复。");
            headers.Add(key, lines[i].Substring(colon + 1).Trim());
        }
        int length = 0;
        string lengthText;
        if (headers.ContainsKey("Transfer-Encoding") ||
            (headers.TryGetValue("Content-Length", out lengthText) && !int.TryParse(lengthText, out length)) ||
            length < 0 || length > MaxBody)
            throw new RequestError(400, "请求长度有误。");
        while (used < headEnd + length)
        {
            int read = stream.Read(buffer, used, headEnd + length - used);
            if (read == 0) throw new EndOfStreamException();
            used += read;
        }
        byte[] body = new byte[length];
        Buffer.BlockCopy(buffer, headEnd, body, 0, length);
        return body;
    }

    private static void Reply(NetworkStream stream, int code, string type, byte[] bytes)
    {
        string status = code == 200 ? "OK" : code == 401 ? "Unauthorized" : code == 403 ? "Forbidden" :
                        code == 404 ? "Not Found" : code == 409 ? "Conflict" : code == 500 ? "Server Error" : "Bad Request";
        byte[] header = Encoding.ASCII.GetBytes("HTTP/1.1 " + code + " " + status + "\r\nContent-Type: " + type +
            "\r\nContent-Length: " + bytes.Length + "\r\nCache-Control: no-store\r\nConnection: close" +
            "\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n\r\n");
        stream.Write(header, 0, header.Length);
        stream.Write(bytes, 0, bytes.Length);
    }

    private static void Json(NetworkStream stream, int status, object value)
    {
        Reply(stream, status, "application/json; charset=utf-8", Encoding.UTF8.GetBytes(new JavaScriptSerializer().Serialize(value)));
    }

    private object Api(string method, string path, string query, byte[] body)
    {
        if (method == "GET" && path == "/api/aim/status") return autoAim.Status();
        if (method == "POST" && path == "/api/aim/game")
        {
            var aimData=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(Encoding.UTF8.GetString(body));
            if(aimData==null || aimData.Keys.Any(k=>k!="token" && k!="round" && k!="lifeId" && k!="observation"))throw new ArgumentException("观测请求不正确。");
            object token,raw;
            if(!aimData.TryGetValue("token",out token) || !(token is string))throw new UnauthorizedAccessException("请先加入房间。");
            GameAimContext context;
            lock(gameLock)context=game.AimContext((string)token);
            if(OptionalInt(aimData,"round",-1)!=context.round || OptionalInt(aimData,"lifeId",-1)!=context.lifeId)
                throw new RequestError(409,"比赛或本次生命已经改变。");
            if(!aimData.TryGetValue("observation",out raw) || !(raw is Dictionary<string,object>))throw new ArgumentException("缺少观测。");
            return autoAim.Step((Dictionary<string,object>)raw,context);
        }
        if (method == "POST" && path == "/api/aim/close")
            return autoAim.Close(new JavaScriptSerializer().Deserialize<Dictionary<string, object>>(Encoding.UTF8.GetString(body)));
        if (method == "POST" && path == "/api/aim/step")
        {
            var observation = new JavaScriptSerializer().Deserialize<Dictionary<string, object>>(Encoding.UTF8.GetString(body));
            return autoAim.Step(observation);
        }
        if (method == "GET" && path == "/api/info") return new { mode = Mode, addresses = Addresses, port = Port, room = game.Info() };
        if (method == "GET" && path == "/api/state")
        {
            if (!query.StartsWith("token=", StringComparison.Ordinal)) throw new UnauthorizedAccessException("请先加入房间。");
            lock (gameLock) return game.State(Uri.UnescapeDataString(query.Substring(6)));
        }
        if (method != "POST") throw new RequestError(404, "没有这个入口。");
        Dictionary<string, object> data = new JavaScriptSerializer().Deserialize<Dictionary<string, object>>(Encoding.UTF8.GetString(body));
        if (data == null) throw new RequestError(400, "请求内容为空。");
        lock (gameLock)
        {
            if (path == "/api/join") {
                int role = OptionalInt(data, "role", 0), team = OptionalInt(data, "team", -1);
                return new { token = game.Join(role, team, OptionalChoice(data,"heatProfile","cooling"),
                    OptionalChoice(data,"chassisProfile","hp")) };
            }
            object supplied;
            if (!data.TryGetValue("token", out supplied) || !(supplied is string)) throw new UnauthorizedAccessException("请重新加入房间。");
            string token = (string)supplied;
            if (path == "/api/leave") game.Leave(token);
            else if (path == "/api/restart") game.Restart(token);
            else if (path == "/api/ping")
            {
                object action;
                if (!data.TryGetValue("action", out action) || !(action is string)) throw new RequestError(400, "请选择标点操作。");
                bool placing = (string)action == "place";
                game.MapAction(token, OptionalInt(data,"round",-1), OptionalInt(data,"seq",-1), (string)action,
                    OptionalInt(data,"slot",-1), OptionalInt(data,"id",-1),
                    placing ? Coordinate(data,"x") : 0, placing ? Coordinate(data,"z") : 0);
            }
            else if (path == "/api/shop")
            {
                object item;
                if (!data.TryGetValue("item", out item) || !(item is string)) throw new RequestError(400, "请选择兑换项目。");
                game.Shop(token, (string)item, OptionalInt(data,"seq",-1), OptionalInt(data,"cost",-1),
                    OptionalInt(data,"round",-1), OptionalInt(data,"packs",1));
            }
            else if (path == "/api/input")
            {
                object seq, keys, yaw, fire;
                if (!data.TryGetValue("seq", out seq) || !data.TryGetValue("keys", out keys) ||
                    !data.TryGetValue("turn", out yaw) || !data.TryGetValue("fire", out fire) ||
                    !(seq is int) || !(keys is int) || !(fire is bool) ||
                    !(yaw is int || yaw is long || yaw is decimal || yaw is double))
                    throw new RequestError(400, "操作数据有误。");
                object pitch;
                bool hasPitch = data.TryGetValue("pitch", out pitch);
                if (hasPitch && !(pitch is int || pitch is long || pitch is decimal || pitch is double))
                    throw new RequestError(400, "上下视角格式有误。");
                game.Input(token, (int)seq, (int)keys, Convert.ToDouble(yaw), (bool)fire,
                    OptionalFlag(data, "jump"), OptionalFlag(data, "crouch"), hasPitch ? Convert.ToDouble(pitch) : 0,
                    OptionalInt(data,"spinSeq",-1), OptionalFlag(data,"spinEnabled"),
                    OptionalInt(data,"round",-1), OptionalInt(data,"lifeId",-1));
            }
            else throw new RequestError(404, "没有这个入口。");
            return new Dictionary<string, object>();
        }
    }

    private static int OptionalInt(Dictionary<string, object> data, string key, int fallback)
    {
        object value;
        if (!data.TryGetValue(key, out value)) return fallback;
        if (!(value is int)) throw new RequestError(400, "房间选择有误。");
        return (int)value;
    }

    private static string OptionalChoice(Dictionary<string, object> data, string key, string fallback)
    {
        object value;
        if (!data.TryGetValue(key,out value)) return fallback;
        if (!(value is string)) throw new RequestError(400,"步兵档位格式有误。");
        return (string)value;
    }

    private static double Coordinate(Dictionary<string, object> data, string key)
    {
        object value;
        if (!data.TryGetValue(key, out value) || !(value is int || value is long || value is decimal || value is double))
            throw new RequestError(400, "请选择场地内的位置。");
        return Convert.ToDouble(value);
    }

    private static bool OptionalFlag(Dictionary<string, object> data, string key)
    {
        object value;
        if (!data.TryGetValue(key, out value)) return false;
        if (!(value is bool)) throw new RequestError(400, "姿态操作格式有误。");
        return (bool)value;
    }

    private void Dispatch(NetworkStream stream)
    {
        string method, target, host, allowedOrigin, origin;
        Dictionary<string, string> headers;
        byte[] body = ReadRequest(stream, out method, out target, out headers);
        if (!headers.TryGetValue("Host", out host) || !acceptedHosts.TryGetValue(host, out allowedOrigin) ||
            (headers.TryGetValue("Origin", out origin) && !string.Equals(origin, allowedOrigin, StringComparison.OrdinalIgnoreCase)))
            throw new RequestError(403, "请从房主窗口显示的地址进入游戏。");
        if (stopping) throw new RequestError(409, "房间已关闭。");
        int q = target.IndexOf('?');
        string path = q < 0 ? target : target.Substring(0, q);
        if (path.StartsWith("/api/", StringComparison.Ordinal))
        {
            Json(stream, 200, Api(method, path, q < 0 ? "" : target.Substring(q + 1), body));
            return;
        }
        if (path == "/") path = "/index.html";
        byte[] file;
        if (method != "GET" || !files.TryGetValue(path, out file)) throw new RequestError(404, "找不到这页。");
        string type = path.EndsWith(".json") ? "application/json; charset=utf-8" : path.EndsWith(".mesh") ? "application/octet-stream" : path.EndsWith(".ttf") ? "font/ttf" :
                      path.EndsWith(".png") ? "image/png" : path.EndsWith(".css") ? "text/css; charset=utf-8" :
                      path.EndsWith(".js") ? "application/javascript; charset=utf-8" : "text/html; charset=utf-8";
        Reply(stream, 200, type, file);
    }

    private void Serve(object state)
    {
        try
        {
            using (TcpClient client = (TcpClient)state)
            {
                client.ReceiveTimeout = client.SendTimeout = 2500;
                client.NoDelay = true;
                NetworkStream stream = client.GetStream();
                try { Dispatch(stream); }
                catch (RequestError ex) { Json(stream, ex.Status, new { error = ex.Message }); }
                catch (UnauthorizedAccessException ex) { Json(stream, 401, new { error = ex.Message }); }
                catch (InvalidOperationException ex) { Json(stream, 409, new { error = ex.Message,
                    code = ex.Data.Contains("aimObservationExpired") ? "stale_observation" : null }); }
                catch (ArgumentException) { Json(stream, 400, new { error = "游戏请求格式有误。" }); }
                catch (FormatException) { Json(stream, 400, new { error = "数字格式有误。" }); }
                catch (OverflowException) { Json(stream, 400, new { error = "数字太大。" }); }
            }
        }
        catch (IOException) { /* A tab may close while a request is in flight. */ }
        catch (SocketException) { }
        catch (Exception ex) { Debug.WriteLine(ex); }
        finally { Interlocked.Decrement(ref clients); }
    }

    public void Dispose()
    {
        stopping = true;
        listener.Stop();
        autoAim.Dispose();
    }
}

internal sealed class RoomWindow : Form
{
    private RoomServer server;
    private readonly string[] modes = {"league","league","outpost","outpost","outpost","outpost","duel","coop"};
    private readonly int[] sizes = {4,6,2,4,6,8,2,2};
    private readonly ComboBox mode = new ComboBox();
    private readonly ComboBox addresses = new ComboBox();
    private readonly Label status = new Label();
    private readonly Button start = MakeButton("建立房间", true);
    private readonly Button open = MakeButton("房主进入游戏", false);
    private readonly Button copy = MakeButton("复制给队友", false);

    internal RoomWindow()
    {
        Text = "whugamaster · 局域网房间";
        Font = new Font("Microsoft YaHei UI", 10);
        BackColor = Color.FromArgb(22, 29, 37);
        ForeColor = Color.FromArgb(237, 241, 244);
        ClientSize = new Size(565, 344);
        MinimumSize = new Size(550, 383);
        StartPosition = FormStartPosition.CenterScreen;
        AutoScaleMode = AutoScaleMode.Dpi;
        var grid = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(22, 13, 22, 15), ColumnCount = 2, RowCount = 7 };
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 152));
        foreach (int h in new[] { 43, 46, 43, 34, 42, 42 })
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, h));
        grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        Controls.Add(grid);
        AddSpan(grid, new Label { Text = "whugamaster  /  局域网房间", Font = new Font(Font.FontFamily, 17, FontStyle.Bold), Dock = DockStyle.Fill }, 0);
        AddSpan(grid, new Label { Text = "大家先连同一个 WiFi，房主在这里建房。队友用浏览器打开下面的地址。", Dock = DockStyle.Fill }, 1);
        mode.DropDownStyle = ComboBoxStyle.DropDownList;
        mode.Items.AddRange(new object[] { "高校联盟赛 · 4 人", "高校联盟赛 · 6 人（含手动哨兵）", "超级对抗赛 · 阵地争夺 · 2 人", "超级对抗赛 · 阵地争夺 · 4 人", "超级对抗赛 · 阵地争夺 · 6 人", "超级对抗赛 · 阵地争夺 · 8 人", "双人试玩 · 红蓝对抗", "双人试玩 · 同队合作" });
        mode.SelectedIndex = 2;
        mode.Dock = DockStyle.Fill;
        grid.Controls.Add(mode, 0, 2);
        grid.Controls.Add(start, 1, 2);
        AddSpan(grid, new Label { Text = "发给队友的房间地址", Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft }, 3);
        addresses.DropDownStyle = ComboBoxStyle.DropDownList;
        addresses.Dock = DockStyle.Fill;
        grid.Controls.Add(addresses, 0, 4);
        grid.Controls.Add(copy, 1, 4);
        grid.Controls.Add(open, 0, 5);
        status.Dock = DockStyle.Fill;
        status.ForeColor = Color.FromArgb(179, 205, 214);
        AddSpan(grid, status, 6);
        open.Click += delegate
        {
            if (server == null) return;
            try { Process.Start(new ProcessStartInfo(server.LocalAddress) { UseShellExecute = true }); }
            catch (Exception) { status.Text = "请打开浏览器，输入 " + server.LocalAddress; }
        };
        copy.Click += delegate
        {
            if (addresses.SelectedItem == null) return;
            try { Clipboard.SetText(addresses.SelectedItem.ToString()); status.Text = "已复制。让队友在浏览器地址栏粘贴，按回车。"; }
            catch (System.Runtime.InteropServices.ExternalException) { status.Text = "剪贴板暂时被占用，可以直接念给队友或再点一次。"; }
        };
        start.Click += delegate { if (server == null) StartRoom(); else ConfirmStop(); };
        FormClosing += delegate(object sender, FormClosingEventArgs e)
        {
            if (server != null && !ConfirmStop()) e.Cancel = true;
        };
        RefreshState();
    }

    private static void AddSpan(TableLayoutPanel grid, Control control, int row)
    {
        grid.Controls.Add(control, 0, row);
        grid.SetColumnSpan(control, 2);
    }

    private static Button MakeButton(string caption, bool accent)
    {
        var button = new Button { Text = caption, Dock = DockStyle.Fill, FlatStyle = FlatStyle.Flat,
            BackColor = accent ? Color.FromArgb(245, 159, 79) : Color.FromArgb(53, 67, 82),
            ForeColor = accent ? Color.FromArgb(27, 30, 32) : Color.White, Margin = new Padding(3, 0, 3, 6) };
        button.FlatAppearance.BorderSize = 0;
        return button;
    }

    private void RefreshState()
    {
        bool active = server != null;
        mode.Enabled = !active;
        open.Enabled = active;
        addresses.Items.Clear();
        if (active) addresses.Items.AddRange(server.Addresses);
        if (addresses.Items.Count != 0) addresses.SelectedIndex = 0;
        copy.Enabled = addresses.Enabled = addresses.Items.Count != 0;
        start.Text = active ? "关闭房间" : "建立房间";
        status.Text = active ? (addresses.Items.Count == 0 ? "本机可以试玩。连上 WiFi 后请重新建房，地址会显示在这里。" :
            "房间已开，请保持本窗口运行。多张网卡时优先列出 WiFi 地址。") : "选好玩法后，点击「建立房间」。";
    }

    private void StartRoom()
    {
        try { server = new RoomServer(modes[mode.SelectedIndex], RoomServer.DefaultPort, sizes[mode.SelectedIndex]); }
        catch (SocketException ex) { status.Text = Program.ListenError(ex); return; }
        catch (Exception ex) { status.Text = "建房失败。" + ex.Message; return; }
        RefreshState();
    }

    private bool ConfirmStop()
    {
        if (MessageBox.Show(this, "关闭房间后，这一局会结束。现在关闭？", "关闭局域网房间",
                            MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return false;
        server.Dispose();
        server = null;
        RefreshState();
        return true;
    }
}

internal static class Program
{
    internal static string ListenError(SocketException ex)
    {
        return ex.SocketErrorCode == SocketError.AddressAlreadyInUse || ex.SocketErrorCode == SocketError.AccessDenied
            ? "游戏端口无法使用。请检查是否已有房主窗口正在运行，关闭旧房间后再试。"
            : "房间无法启动。" + ex.Message;
    }

    [STAThread]
    private static int Main(string[] args)
    {
        if (args.Length == 0 || (args.Length == 1 && args[0] == "--lab"))
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            if (args.Length == 1) Application.Run(new AutoAimLabWindow());
            else Application.Run(new RoomWindow());
            return 0;
        }
        if (args[0] != "--serve") return 2;
        int port = RoomServer.DefaultPort, seats = 0;
        string mode = "duel";
        for (int i = 1; i < args.Length; i++)
        {
            if (args[i] == "--port" && i + 1 < args.Length && int.TryParse(args[++i], out port) && port > 0 && port <= 65535) continue;
            if (args[i] == "--mode" && i + 1 < args.Length) { mode = args[++i]; if (mode == "duel" || mode == "coop" || mode == "league" || mode == "outpost") continue; }
            if (args[i] == "--seats" && i + 1 < args.Length && int.TryParse(args[++i], out seats) && seats > 0) continue;
            Console.Error.WriteLine("whugamaster.exe --serve [--port 47826] [--mode league|outpost|duel|coop] [--seats 4]");
            return 2;
        }
        try
        {
            using (var room = new RoomServer(mode, port, seats))
            using (var stop = new ManualResetEvent(false))
            {
                Console.WriteLine("ROOM " + room.LocalAddress + " " + string.Join(" ", room.Addresses));
                Console.CancelKeyPress += delegate(object sender, ConsoleCancelEventArgs e) { e.Cancel = true; stop.Set(); };
                stop.WaitOne();
            }
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex is SocketException ? ListenError((SocketException)ex) : ex.Message); return 1; }
    }
}
