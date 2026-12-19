"""Compare one steady 30-second single/dual window in a local RMUC 2027 session log."""
import argparse
import re
from pathlib import Path

FRAME = re.compile(
    r"SEAT_FRAME ms=(\d+) id=(\d+) role=(heavy|commander) dual=([01]) "
    r"front=(\d+) desk=(\d+) shown=([01]) desk_id=(\d+) v=(\d+),(\d+),(\d+),(\d+)"
)


def summarize(path, role, start, dual):
    end = start + 30_000
    desktop_frames = {}
    seen = [0] * 4
    stamps = [[] for _ in seen]
    last_desk = 0
    first = last = None

    def observe(slot, version):
        if version and version != seen[slot]:
            seen[slot] = version
            if start <= now < end:
                stamps[slot].append(now)

    with path.open(encoding="utf-8") as log:
        for line in log:
            m = FRAME.search(line)
            if not m or m[3] != role:
                continue
            now, frame = int(m[1]), int(m[2])
            if first is None:
                first = now
            last = now
            if now >= end:
                break
            two_screens = int(m[4])
            if now >= start and two_screens != dual:
                raise ValueError("Screen layout changed inside the sample")
            front, desk, shown, presented_id = map(int, m.group(5, 6, 7, 8))
            serials = tuple(map(int, m.group(9, 10, 11, 12)))
            if two_screens:
                desktop_frames[frame] = desk, serials
            else:
                desktop_frames.clear()
            for i, serial in enumerate(serials):
                if shown and front & (1 << i) and (not two_screens or i == 3):
                    observe(i, serial)
            if two_screens and presented_id and presented_id != last_desk:
                desk, versions = desktop_frames[presented_id]
                for i in range(3):
                    if desk & (1 << i):
                        observe(i, versions[i])
                desktop_frames = {k: v for k, v in desktop_frames.items() if k > presented_id}
            last_desk = presented_id
    if first is None or first > start or last < end:
        raise ValueError("The log does not cover the entire 30-second sample")
    names = ("infantry3", "infantry4", None, "industrial") if role == "heavy" else ("heavy1", "infantry3", "infantry4", None)
    for name, times in zip(names, stamps):
        if name:
            bounds = [start, *times, end]
            gap = max(b - a for a, b in zip(bounds, bounds[1:]))
            print(f"{name}  new_frames={len(times)}  longest_gap_ms={gap}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("role", choices=("heavy", "commander"))
    parser.add_argument("layout", choices=("single", "dual"))
    parser.add_argument("start_ms", type=int, help="Starting SEAT_FRAME ms in a stable full-screen interval")
    args = parser.parse_args()
    summarize(args.log, args.role, args.start_ms, args.layout == "dual")
