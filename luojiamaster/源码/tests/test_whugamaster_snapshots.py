"""Read three archived whugamaster test states, offline. Run with python -B this_file.py.

The game constructed these scenes for a test. They are not an official match,
live seat captures or a timing benchmark. Only the scoreboard is read.
"""

import json
import unittest
from pathlib import Path

from loopback_match_replay import parse_fixture


SOURCE = (Path(__file__).resolve().parents[3] / "whugamaster/开发记录/建筑规则整合_20261202"
          / "backend-tests/asset-final-c4166e77/snapshots")
SAMPLES = ("outpost-5s", "outpost-before-stop", "outpost-near-stop")
ROLES = (1, 3, 4, 7)


def snapshots():
    for name in SAMPLES:
        document = json.loads((SOURCE / f"{name}.json").read_text(encoding="utf-8-sig"))
        state = document["state"]
        if (document["scenario"] != name or not document["testConstructed"]
                or not document["notNaturalMatchMeasurement"]
                or state["mode"] != "outpost" or state["phase"] != "playing"):
            raise ValueError(f"Unexpected game sample: {name}")
        yield state


def seat_view(state, seat):
    team, role = divmod(seat, 100)
    if team not in (0, 1) or role not in (1, 3, 4):
        raise ValueError("Expected a UC operator seat")
    players = {}
    for player in state["players"]:
        if player["online"]:
            key = player["team"], player["role"]
            if key in players:
                raise ValueError("Duplicate game seat")
            players[key] = player
    own = players.get((team, role))
    if own is None:
        raise ValueError("No game data for this seat")
    sides = team, 1 - team
    # Game.cs reports control points in red/blue order, not series wins.
    control = tuple(state["scores"][side] for side in sides)
    health = tuple(players.get((side, r), {}).get("hp") for side in sides for r in ROLES)
    return control, health, own.get("maxHp")


def uint(field, value):
    """Encode just the optional non-negative integers used from proto/messages.proto."""
    if value is None:
        return b""
    if type(value) is not int or not 0 <= value <= 0xffffffff:
        raise ValueError(f"Invalid uint32 for field {field}")
    data = bytearray()
    for n in (field << 3, value):
        while n >= 128:
            data.append(128 | (n & 127))
            n >>= 7
        data.append(n)
    return bytes(data)


def fixture(states, seat):
    # One sample per successive displayed second. No interpolation between game ticks.
    lines = []
    for tick, state in enumerate(states):
        control, health, maximum = seat_view(state, seat)
        units = uint(15, control[0]) + uint(16, control[1])
        # Health2027 needs eight slots. Never fill a missing seat with a fake death.
        if None not in health:
            units += b"".join(uint(11, hp) for hp in health)
        messages = {
            "GameStatus": uint(1, state["round"]) + uint(5, 4) + uint(6, state["remaining"]),
            "GlobalUnitStatus": units,
            "RobotStaticStatus": uint(4, seat) + uint(9, maximum),
            "RobotDynamicStatus": uint(1, health[ROLES.index(seat % 100)]),
        }
        lines.extend(f"{tick} {topic} {data.hex()}" for topic, data in messages.items() if data)
    return "\n".join(lines)


class GameSamples(unittest.TestCase):
    def test_scoreboard(self):
        states = list(snapshots())
        self.assertEqual([s["remaining"] for s in states], [415, 414, 413])
        self.assertEqual([s["scores"] for s in states], [[0, 0], [0, 0], [0, 1]])
        self.assertEqual(len({s["round"] for s in states}), 1)
        print(f"whugamaster 构造测试样例，非实战录包。来源 {SOURCE}")
        print("血量按 1、3、4、7 号排列，缺席写为 -。比分为当局红蓝控制度。")
        for state in states:
            red, blue = seat_view(state, 1), seat_view(state, 103)
            self.assertEqual(red[0], blue[0][::-1])
            self.assertEqual(red[1], blue[1][4:] + blue[1][:4])
            self.assertEqual(red[1][:4], (600, 400, None, None))
            hp = ["-" if value is None else str(value) for value in red[1]]
            print(f'游戏帧 {state["tick"]}  剩余 {state["remaining"]} 秒  '
                  f'控制度 {red[0][0]}:{red[0][1]}  红方 {"/".join(hp[:4])}  蓝方 {"/".join(hp[4:])}')
        for seat in (1, 3, 101, 103):
            ticks = parse_fixture(fixture(states, seat), 3)
            for index, messages in enumerate(ticks):
                payload = dict(messages)
                self.assertEqual(len(payload), 4)
                self.assertEqual(payload[b"GameStatus"], bytes.fromhex(
                    ("08012804309f03", "08012804309e03", "08012804309d03")[index]))
                cp = "7800800100" if index < 2 else ("7800800101" if seat < 100 else "7801800100")
                self.assertEqual(payload[b"GlobalUnitStatus"], bytes.fromhex(cp))
                hp = "d804" if seat % 100 == 1 else "9003"
                self.assertEqual(payload[b"RobotStaticStatus"], bytes([32, seat, 72]) + bytes.fromhex(hp))
                self.assertEqual(payload[b"RobotDynamicStatus"], bytes.fromhex("08" + hp))

    def test_unknown_and_zero(self):
        # Synthetic edge cases kept separate from the unchanged game samples.
        state = next(snapshots())
        with self.assertRaises(ValueError):
            seat_view(state, 4)
        player = next(p for p in state["players"] if (p["team"], p["role"]) == (1, 3))
        player["hp"] = 0
        self.assertEqual(seat_view(state, 1)[1][5], 0)
        self.assertEqual(seat_view(state, 103)[1][1], 0)
        self.assertIn("RobotDynamicStatus 0800", fixture([state], 103))
        del player["hp"]
        self.assertNotIn("RobotDynamicStatus", fixture([state], 103))

        # Unique HP for every seat catches ordering errors hidden by symmetric samples.
        state["players"] = [dict(team=t, role=r, online=True, hp=100*t+r)
                            for t in (0, 1) for r in reversed(ROLES)]
        tick, = parse_fixture(fixture([state], 103), 1)
        self.assertEqual(dict(tick)[b"GlobalUnitStatus"], bytes.fromhex(
            "7800800100 5865 5867 5868 586b 5801 5803 5804 5807"))


if __name__ == "__main__":
    unittest.main()
