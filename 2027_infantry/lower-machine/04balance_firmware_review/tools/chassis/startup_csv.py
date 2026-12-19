"""Decode a frozen chassis_startup_trace memory dump. No probe connection required."""
import argparse
import csv
from pathlib import Path
import struct

HEADER = struct.Struct("<II")
SAMPLE = struct.Struct("<II10f10B2x4f")
CAPACITY = 512
STAGES = ("IDLE", "WAIT", "SWING", "RETRACT", "BLEND", "SYNC")
FIELDS = ["elapsed_ms", "tick_ms", "can1_rejected", "left_m", "right_m", "left_ref_m",
          "right_ref_m", "left_rad", "right_rad", *(f"request_{i}_nm" for i in range(1, 5)),
          "stage", "mit_ready", "fresh", "speed_requested", "pending", "speed_mode",
          *(f"state_{i}" for i in range(1, 5)), *(f"feedback_{i}_nm" for i in range(1, 5))]


def decode(data):
    size = HEADER.size + CAPACITY * SAMPLE.size
    if len(data) != size:
        raise ValueError(f"expected {size} bytes, got {len(data)}")
    cursor, count = HEADER.unpack_from(data)
    if cursor >= CAPACITY or not 0 < count <= CAPACITY or (count < CAPACITY and cursor != count):
        raise ValueError("empty or inconsistent trace header")
    for n in range(count):
        index = (cursor - count + n) % CAPACITY
        row = list(SAMPLE.unpack_from(data, HEADER.size + index * SAMPLE.size))
        if n == 0:
            start = row[0]
        if row[12] >= len(STAGES):
            raise ValueError(f"invalid recovery stage in sample {n}")
        row[12] = STAGES[row[12]]
        yield [(row[0] - start) & 0xffffffff, *row]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dump", type=Path)
    parser.add_argument("csv", type=Path)
    args = parser.parse_args()
    if args.dump.resolve() == args.csv.resolve():
        parser.error("input and output must differ")
    try:
        rows = list(decode(args.dump.read_bytes()))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    with args.csv.open("w", newline="", encoding="utf-8-sig") as output:
        writer = csv.writer(output)
        writer.writerow(FIELDS)
        writer.writerows(rows)
    print(f"{len(rows)} samples, {rows[-1][0]} ms, {args.csv}")


if __name__ == "__main__":
    main()
