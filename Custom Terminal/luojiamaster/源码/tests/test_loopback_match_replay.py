"""Verify the referee replay fixtures in memory. No GUI or network is required."""

import unittest
from types import SimpleNamespace
from unittest.mock import patch

import loopback_match_replay as replay


def coordinates(data):
    """Read the three uint32 fields of every nested RadarSingleRobotInfo."""
    def number():
        value = shift = 0
        while True:
            byte = next(stream)
            value |= (byte & 127) << shift
            if byte < 128:
                return value
            shift += 7

    stream = iter(data)
    positions = []
    for tag in stream:
        if tag != 10:
            raise ValueError("Expected nested position")
        size = number()
        fields = [(number(), number()) for _ in range(3)]
        if [tag for tag, _ in fields] != [8, 16, 24] or size != 8:
            raise ValueError("Unexpected coordinate fields")
        positions.append(tuple(value for _, value in fields))
    return positions


class FixtureTest(unittest.TestCase):
    def test_radar_both_teams(self):
        red = coordinates(replay.radar_snapshot(6, 0))
        blue = coordinates(replay.radar_snapshot(106, 0))
        self.assertEqual(len(red), 8)
        self.assertEqual(red[:4], blue[4:])
        self.assertEqual(red[4:], blue[:4])
        self.assertEqual(red[4], (376, 420, 0))
        self.assertEqual(red[0], (2424, 1080, 0))
        self.assertNotEqual(red, coordinates(replay.radar_snapshot(6, 1)))
        for role in (1, 3, 4):
            self.assertEqual(red, coordinates(replay.radar_snapshot(role, 0)))
            self.assertEqual(blue, coordinates(replay.radar_snapshot(role + 100, 0)))

    @patch.object(replay, "match_messages")
    def test_commander_is_independent_of_operator_data(self, match):
        args = SimpleNamespace(competition="uc2027", seconds=8, start_at=30, fixture_exe=None,
                               wrong_id=(106, 3, 4), drop_state=(106, 4, 5), drop_radar=(106, 6, 7))
        match.return_value = [[(b"GameStatus", bytes([i])),
                               (replay.STATIC, b"driver"), (b"RobotDynamicStatus", b"private"),
                               (b"GlobalUnitStatus", b"team")] for i in range(38)]
        ticks, video, _ = replay.load_session(args, 106)
        self.assertFalse(video)
        self.assertEqual(dict(ticks[0])[b"GameStatus"], bytes([30]))
        for tick in ticks:
            self.assertTrue(set(dict(tick)) <= replay.PUBLIC | {replay.STATIC, replay.RADAR})
        self.assertEqual(dict(ticks[0])[replay.STATIC], b"\x20\x6a")
        self.assertEqual(dict(ticks[3])[replay.STATIC], b"\x20\x06")
        self.assertEqual(ticks[4], [])
        self.assertEqual(dict(ticks[5])[replay.STATIC], b"\x20\x6a")
        self.assertNotIn(replay.RADAR, dict(ticks[6]))
        self.assertIn(replay.RADAR, dict(ticks[7]))
        for role in (9, 109):
            with self.assertRaises(ValueError):
                replay.load_session(args, role)
        args.competition = "ul2027"
        with self.assertRaises(ValueError):
            replay.load_session(args, 106)


if __name__ == "__main__":
    unittest.main()
