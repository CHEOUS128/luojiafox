using System;
using System.Collections.Generic;
using System.Linq;

public sealed partial class Game
{
    private sealed class MapPing
    {
        internal int Id, Slot, Born;
        internal double X, Z;
        // A rendered marker is a delivery receipt, never the player's confirmation.
        internal readonly HashSet<int> Displayed = new HashSet<int>();
        internal readonly HashSet<int> Received = new HashSet<int>();
    }

    // Both collections are bounded by the seat count and guarded by the room lock.
    private readonly Dictionary<int, MapPing> mapPings = new Dictionary<int, MapPing>();
    private readonly Dictionary<int, int> pingSequences = new Dictionary<int, int>();

    private void ResetPings()
    {
        mapPings.Clear();
        pingSequences.Clear();
    }

    private bool LivePing(MapPing p) { return phase == "playing" && tick - p.Born < 12 * Hz; }

    private object TeamPingState(Player me)
    {
        int last;
        return new {
            seq = pingSequences.TryGetValue(me.Slot, out last) ? last : 0,
            marks = mapPings.Values.Where(p => players[p.Slot].Team == me.Team && LivePing(p))
                .OrderBy(p => p.Slot).Select(p => new {
                    id = p.Id, slot = p.Slot, x = p.X, z = p.Z,
                    ageMs = (tick - p.Born) * 1000 / Hz,
                    displayed = p.Displayed.OrderBy(slot => slot).ToArray(),
                    received = p.Received.OrderBy(slot => slot).ToArray()
                }).ToArray()
        };
    }

    // A ping belongs to its sender's seat for this round. Peers refer to both
    // slot and id, so a late acknowledgement cannot attach to a replacement.
    public void MapAction(string token, int expectedRound, int seq, string action,
                          int slot, int id, double x, double z)
    {
        lock (gate)
        {
            Player me = Touch(token, Advance());
            if (expectedRound != round || phase != "playing")
                throw new InvalidOperationException("请在当前比赛中标点。");
            if (seq < 1) throw new ArgumentException("标点编号无效。");
            int previous;
            if (pingSequences.TryGetValue(me.Slot, out previous) && seq <= previous) return;
            if (action == "place")
            {
                if (!(x >= 0 && x <= Width && z >= 0 && z <= Depth))
                    throw new ArgumentException("请选择场地内的位置。");
                mapPings[me.Slot] = new MapPing { Id = seq, Slot = me.Slot, Born = tick, X = x, Z = z };
            }
            else
            {
                MapPing mark;
                if (!mapPings.TryGetValue(slot, out mark) || players[slot].Team != me.Team ||
                    mark.Id != id || !LivePing(mark))
                    throw new InvalidOperationException("这条标点已失效。");
                if (action == "display" && slot != me.Slot) mark.Displayed.Add(me.Slot);
                else if (action == "ack" && slot != me.Slot) mark.Received.Add(me.Slot);
                else if (action == "withdraw" && slot == me.Slot) mapPings.Remove(slot);
                else throw new InvalidOperationException("当前席位无法执行这个标点操作。");
            }
            pingSequences[me.Slot] = seq;
        }
    }
}
