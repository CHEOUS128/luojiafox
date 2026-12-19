using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;
using System.Web.Script.Serialization;

// One immutable, embedded rule set supplies both the game and its observation worker.
internal sealed class GameProjectileProfile
{
    public int role { get; private set; }
    public double speedMetresPerSecond { get; private set; }
    internal GameProjectileProfile(int role, double speed) { this.role=role; speedMetresPerSecond=speed; }
}

internal sealed class GameSimulationProfile
{
    public string schema { get; private set; }
    public string model { get; private set; }
    public double gravity { get; private set; }
    public double lifetimeSeconds { get; private set; }
    public int tickHz { get; private set; }
    public bool inheritShooterMotion { get; private set; }
    private readonly Dictionary<string,GameProjectileProfile> byRole;
    public Dictionary<string,GameProjectileProfile> roles { get { return new Dictionary<string,GameProjectileProfile>(byRole); } }
    internal GameSimulationProfile(string schema, string model, double gravity, double lifetime, int hz,
        Dictionary<string,GameProjectileProfile> roles,bool inheritShooterMotion=false)
    {
        this.schema=schema; this.model=model; this.gravity=gravity;
        lifetimeSeconds=lifetime; tickHz=hz; byRole=new Dictionary<string,GameProjectileProfile>(roles);
        this.inheritShooterMotion=inheritShooterMotion;
    }
    internal GameSimulationProfile WithShooterMotion(bool enabled)
    {
        return new GameSimulationProfile(schema,model,gravity,lifetimeSeconds,tickHz,byRole,enabled);
    }
    internal GameProjectileProfile ForRole(int role)
    {
        GameProjectileProfile result;
        if(!byRole.TryGetValue(role.ToString(CultureInfo.InvariantCulture),out result))
            throw new InvalidOperationException("该岗位缺少游戏弹丸参数。");
        return result;
    }
}

internal static class GameSimulation
{
    internal static readonly GameSimulationProfile Current=LoadEmbedded();
    private static GameSimulationProfile LoadEmbedded()
    {
        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("simulation-profile.json")) {
            if(stream==null)throw new InvalidDataException("缺少内置游戏弹丸参数 simulation-profile.json。");
            using(var reader=new StreamReader(stream,Encoding.UTF8))return Parse(reader.ReadToEnd());
        }
    }
    private static Dictionary<string,object> Object(object value, params string[] keys)
    {
        var data=value as Dictionary<string,object>;
        if(data==null || data.Count!=keys.Length || keys.Any(key=>!data.ContainsKey(key)))
            throw new InvalidDataException("游戏弹丸参数字段不完整或含未知字段。");
        return data;
    }
    private static double Number(object value,double min,double max)
    {
        if(!(value is int || value is long || value is double || value is decimal))throw new InvalidDataException("游戏弹丸参数必须为数值。");
        double n=Convert.ToDouble(value,CultureInfo.InvariantCulture);
        if(Double.IsNaN(n) || Double.IsInfinity(n) || n<min || n>max)throw new InvalidDataException("游戏弹丸参数超出范围。");
        return n;
    }
    internal static GameSimulationProfile Parse(string text)
    {
        var raw=new JavaScriptSerializer().DeserializeObject(text) as Dictionary<string,object>;
        bool inherit=false;
        if(raw!=null && raw.ContainsKey("inheritShooterMotion")) {
            if(!(raw["inheritShooterMotion"] is bool))throw new InvalidDataException("运动继承参数必须为布尔值。");
            inherit=(bool)raw["inheritShooterMotion"];
            raw.Remove("inheritShooterMotion");
        }
        var data=Object(raw,"schema","model","gravity","lifetimeSeconds","tickHz","roles");
        if(!Equals(data["schema"],"whuga-game-simulation-v1") || !Equals(data["model"],"vacuum"))
            throw new InvalidDataException("不支持的游戏弹丸模型。");
        // The room's rules and cooldowns use this same fixed 60 Hz clock.
        int hz=(int)Number(data["tickHz"],60,60);
        var entries=Object(data["roles"],"1","3","4","7");
        var profiles=new Dictionary<string,GameProjectileProfile>();
        foreach(var entry in entries) {
            var value=Object(entry.Value,"speedMetresPerSecond");
            profiles.Add(entry.Key,new GameProjectileProfile(Int32.Parse(entry.Key,CultureInfo.InvariantCulture),
                Number(value["speedMetresPerSecond"],.1,100)));
        }
        return new GameSimulationProfile((string)data["schema"],(string)data["model"],Number(data["gravity"],0,100),
            Number(data["lifetimeSeconds"],1.0/hz,30),hz,profiles,inherit);
    }
}

// Contains lifecycle, clock and public rules only; no player position/velocity.
internal sealed class GameAimContext
{
    public string phase { get; private set; }
    public int round { get; private set; }
    public int lifeId { get; private set; }
    public int role { get; private set; }
    public double time { get; private set; }
    public bool active { get; private set; }
    public GameProjectileProfile projectile { get; private set; }
    public GameSimulationProfile simulation { get; private set; }
    internal GameAimContext(string phase,int round,int lifeId,int role,double time,bool active,
        GameSimulationProfile simulation)
    {
        this.phase=phase;this.round=round;this.lifeId=lifeId;this.role=role;this.time=time;
        this.active=active;this.simulation=simulation;projectile=simulation.ForRole(role);
    }
}
