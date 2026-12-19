"""Serve a 2027 match fixture to the Windows client's official login on this PC.

TCP MQTT 3.1.1 and UDP both use 127.0.0.1. No client application messages
are applied or forwarded. Pass --check to validate the inputs without networking.
"""

import argparse
import concurrent.futures
import functools
import hashlib
import heapq
import socket
import struct
import subprocess
import threading
import time
import zlib
from pathlib import Path


HERE = Path(__file__).resolve().parent
HOST = "127.0.0.1"
CAPTURE_SHA = "80673f9373cb8a9e50fff48cc290a1b75c05ba1fa6f2a1c9c2b40980ef7b9554"
UDP = b"video-stream"
CBB = b"CustomByteBlock"
RADAR = b"RadarInfoToClient"
STATIC = b"RobotStaticStatus"
PUBLIC = {b"GameStatus", b"GlobalUnitStatus", b"GlobalSpecialMechanism", b"Event"}


def allowed(competition):
    return ((1, 3, 4, 6, 101, 103, 104, 106) if competition == "uc2027"
            else (1, 3, 101, 103))


def varint(value):
    out = bytearray()
    while value >= 128:
        out.append(128 | (value & 127))
        value >>= 7
    out.append(value)
    return bytes(out)


def radar_snapshot(role, second):
    """Eight illustrative positions in cm. The field origin is the viewer's current assumption."""
    bases = ((280, 420), (880, 1040), (1120, 560), (440, 1150))
    out = bytearray()
    # RadarInfoToClient.robots_info = 1, opposing 1/3/4/7 before allied 1/3/4/7.
    for blue in (role < 100, role > 100):
        for i, (x, y) in enumerate(bases):
            x += 6 * abs((second + 3 * i) % 32 - 16)
            if blue:
                x, y = 2800 - x, 1500 - y
            item = b"\x08" + varint(x) + b"\x10" + varint(y) + b"\x18\x00"
            out.extend(b"\x0a" + varint(len(item)) + item)
    return bytes(out)


def fault_window(value):
    try:
        role, start, end = map(int, value.split(":"))
    except ValueError as error:
        raise argparse.ArgumentTypeError("Expected role:start:end, e.g. 3:6:12") from error
    return role, start, end


def active(window, role, second):
    return bool(window and role == window[0] and window[1] <= second < window[2])


@functools.lru_cache(maxsize=1)
def recording(path):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != CAPTURE_SHA:
        raise ValueError("Use the embedded dual video sample from tests/fixtures.")
    return packet_timeline(data)


def packet_timeline(data):
    if data[:8] != b"RBNCAP1\n":
        raise ValueError("Unexpected recording header")
    lanes = {UDP: [], CBB: []}
    pos = 16
    while pos < len(data):
        magic, length, crc = struct.unpack_from("<4sII", data, pos)
        body = data[pos + 12:pos + 12 + length]
        pos += 12 + length
        if magic != b"REC2" or len(body) != length or zlib.crc32(body) != crc:
            raise ValueError("Damaged capture")
        us, transport, direction, nch, npeer, size = struct.unpack_from("<QBBHHI", body)
        topic = body[18:18+nch]
        packet = body[18+nch+npeer:]
        if direction != 1 or (transport, topic) not in {(2, UDP), (1, CBB)} or len(packet) != size:
            raise ValueError("Unexpected record")
        lanes[topic].append((us, topic, packet))
    # LocalSessionReplay sorts each lane by capture timestamp, with UDP first on ties.
    for packets in lanes.values():
        packets.sort(key=lambda p: p[0])
    merged = list(heapq.merge(lanes[UDP], lanes[CBB], key=lambda p: p[0]))
    first = merged[0][0]
    period_us = merged[-1][0] - first + 50_000
    return [(us - first, topic, data) for us, topic, data in merged], period_us


def match_messages(exe, role, seconds, competition):
    command = [str(exe), "--emit-fixture", str(role), str(seconds), competition]
    result = subprocess.run(command,
                            check=True, capture_output=True, text=True, encoding="ascii", timeout=20)
    return parse_fixture(result.stdout, seconds)


def parse_fixture(text, seconds):
    """Read the same offline fixture format from the client or a game snapshot check."""
    ticks = [[] for _ in range(seconds)]
    for line in text.splitlines():
        tick, topic, hex_payload = line.split(" ", 2)
        tick = int(tick)
        if not 0 <= tick < seconds:
            raise ValueError(f"Invalid fixture tick {tick}")
        ticks[tick].append((topic.encode("ascii"), bytes.fromhex(hex_payload)))
    if any(not tick for tick in ticks):
        raise ValueError("Fixture does not cover all requested seconds")
    return ticks


def load_session(args, role):
    if role not in allowed(args.competition):
        raise ValueError("Seat is not in the selected competition")
    commander = role in (6, 106)
    # A commander gets the same team's public score and its own test identity.
    # Never forward a vehicle's individual status, camera or industrial feed.
    base = role - 5 if commander else role
    ticks = match_messages(args.fixture_exe, base, args.seconds + args.start_at,
                           args.competition)[args.start_at:]
    for second, messages in enumerate(ticks):
        if commander:
            messages[:] = [message for message in messages if message[0] in PUBLIC]
            messages.insert(1, (STATIC, b"\x20" + varint(role)))
        if active(args.wrong_id, role, second):
            other = role + 100 if role < 100 else role - 100
            messages[:] = [(topic, b"\x20" + varint(other) if topic == STATIC else payload)
                           for topic, payload in messages]
        if args.competition == "uc2027" and not active(args.drop_radar, role, second):
            messages.append((RADAR, radar_snapshot(role, second + args.start_at)))
        if active(args.drop_state, role, second):
            messages.clear()
    events, period = recording(args.capture) if not commander else ([], 0)
    return ticks, events, period


def mqtt_packet(header, payload):
    length = len(payload)
    prefix = bytearray([header])
    while length >= 128:
        prefix.append(128 | length % 128)
        length //= 128
    prefix.append(length)
    return bytes(prefix) + payload


def mqtt_read(conn):
    def exact(n):
        out = bytearray()
        while len(out) < n:
            chunk = conn.recv(n - len(out))
            if not chunk:
                raise EOFError()
            out.extend(chunk)
        return bytes(out)

    header = exact(1)[0]
    length = 0
    for digit in range(4):
        value = exact(1)[0]
        length |= (value & 127) << (7 * digit)
        if value < 128:
            if length > 65535:
                raise ValueError("MQTT input too large")
            return header, exact(length)
    raise ValueError("Invalid MQTT length")


def mqtt_string(data, i):
    n, = struct.unpack_from(">H", data, i)
    end = i + 2 + n
    if end > len(data):
        raise ValueError("Truncated MQTT string")
    return data[i+2:end], end


def handshake(conn, roles, blocked_role=None):
    header, body = mqtt_read(conn)
    if header != 0x10 or body[:7] != b"\x00\x04MQTT\x04":
        raise ValueError("Expected MQTT 3.1.1 CONNECT")
    role = int(mqtt_string(body, 10)[0])
    if role not in roles:
        raise ValueError(f"Expected one of {roles}, got {role}")
    if role == blocked_role:
        conn.sendall(mqtt_packet(0x20, b"\x00\x03"))  # server unavailable
        return role, None
    conn.sendall(mqtt_packet(0x20, bytes(2)))
    header, body = mqtt_read(conn)
    if header != 0x82:
        raise ValueError("Expected SUBSCRIBE")
    topics = []
    i = 2
    while i < len(body):
        topic, i = mqtt_string(body, i)
        if i >= len(body):
            raise ValueError("Missing subscription QoS")
        topics.append(topic)
        i += 1
    conn.sendall(mqtt_packet(0x90, body[:2] + bytes(len(topics))))
    return role, set(topics)


def run_session(conn, udp, args, role, subscriptions, fixture, start, video_port):
    ticks, events, period = fixture
    sent_topics = {topic for tick in ticks for topic, _ in tick}
    if events:
        sent_topics.add(CBB)
    if not sent_topics <= subscriptions:
        raise ValueError(f"Missing official subscriptions: {sent_topics - subscriptions}")
    running = threading.Event()
    running.set()
    send_lock = threading.Lock()

    def send_mqtt(header, payload):
        with send_lock:
            conn.sendall(mqtt_packet(header, payload))

    def read_requests():
        try:
            while running.is_set():
                header, body = mqtt_read(conn)
                if header == 0xC0:
                    send_mqtt(0xD0, b"")
                elif header == 0xE0:
                    break
                elif (header & 0xF6) == 0x32:
                    # Transport acknowledgement only; discard application payload.
                    _, offset = mqtt_string(body, 0)
                    send_mqtt(0x40, body[offset:offset+2])
        except (ConnectionError, EOFError, OSError):
            pass
        finally:
            running.clear()

    conn.settimeout(None)
    reader = threading.Thread(target=read_requests, daemon=True)
    reader.start()
    # Late logins follow the existing scoreboard. Start a new video group at
    # login instead of delivering old UDP packets in a burst.
    first_us = epoch_us = int((time.monotonic() - start) * 1_000_000)
    tick = epoch_us // 1_000_000
    index = 0
    counts = {UDP: 0, CBB: 0}
    print(f"CONNECTED role={role} topics={len(subscriptions)} start={time.time():.3f} tick={tick} udp={video_port if events else 'none'}", flush=True)
    try:
        while running.is_set():
            video_us = args.seconds * 1_000_000
            if events:
                relative_us, video_topic, video_payload = events[index]
                video_us = epoch_us + relative_us
            tick_us = max(first_us, tick * 1_000_000)
            next_us = min(tick_us, video_us)
            if next_us >= args.seconds * 1_000_000:
                # A view-only seat has no video packets between whole seconds.
                # Keep its final scoreboard visible for the same second as drivers.
                time.sleep(max(0, start + args.seconds - time.monotonic()))
                break
            delay = start + next_us * 1e-6 - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            if time.monotonic() - (start + next_us * 1e-6) > 0.2:
                raise RuntimeError("Playback lost its clock by over 200 ms; timing comparison stopped.")
            if active(args.disconnect, role, next_us // 1_000_000):
                print(f"DISCONNECT role={role} until={args.disconnect[2]}", flush=True)
                break
            if next_us == tick_us:
                # With --hold-state-at, stop producing later match telemetry but
                # continue streaming normal video. This is for manual screenshots.
                if args.hold_state_at is None or tick <= args.hold_state_at:
                    for topic, payload in ticks[tick]:
                        send_mqtt(0x30, struct.pack(">H", len(topic)) + topic + payload)
                if (tick in (0, 9, 14, 16, 18, 20, 26, 39) or tick == args.hold_state_at or
                        any(w and w[0] == role and tick in w[1:] for w in
                            (args.drop_state, args.drop_radar, args.wrong_id))):
                    print(f"tick={tick} udp={counts[UDP]} cbb={counts[CBB]} role={role} "
                          f"state={bool(ticks[tick])} radar={any(t == RADAR for t, _ in ticks[tick])} "
                          f"wrong_id={active(args.wrong_id, role, tick)}", flush=True)
                tick += 1
                continue
            second = video_us // 1_000_000
            if video_topic == UDP:
                if not 16 <= second < 18:
                    udp.sendto(video_payload, (HOST, video_port))
                    counts[UDP] += 1
            elif not 20 <= second < 26:
                send_mqtt(0x30, struct.pack(">H", len(CBB)) + CBB + video_payload)
                counts[CBB] += 1
            index += 1
            if index == len(events):
                index = 0
                epoch_us += period
    except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
        pass
    finally:
        running.clear()
        try:
            conn.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        reader.join(timeout=2)
        print(f"END udp={counts[UDP]} cbb={counts[CBB]} seconds={time.monotonic()-start:.2f} role={role}", flush=True)


def serve(args):
    roles = args.roles or allowed(args.competition)
    fixtures = {role: load_session(args, role) for role in args.roles or ()}
    ports = {role: args.video_port + (i if args.roles else 0) for i, role in enumerate(roles)}
    with socket.socket() as srv, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp, \
            concurrent.futures.ThreadPoolExecutor(max_workers=len(roles)) as pool:
        srv.bind((HOST, args.mqtt_port))
        srv.listen(len(roles))
        srv.settimeout(0.25)
        udp.bind((HOST, 0))
        print(f"READY {HOST}:{args.mqtt_port} UDP destination={HOST}:{args.video_port} "
              f"seats={ports if args.roles else 'one'}", flush=True)
        deadline = time.monotonic() + 600
        start = None
        sessions = {}

        def replay(client, seat, topics):
            with client:
                run_session(client, udp, args, seat, topics, fixtures[seat], start, ports[seat])

        while time.monotonic() < deadline:
            for worker in sessions.values():
                if worker.done():
                    worker.result()
            if sessions and not args.roles and not args.disconnect and all(w.done() for w in sessions.values()):
                return
            try:
                conn, _ = srv.accept()
            except socket.timeout:
                continue
            try:
                conn.settimeout(10)
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                blocked = None
                if start and args.disconnect and active(args.disconnect, args.disconnect[0], time.monotonic()-start):
                    blocked = args.disconnect[0]
                role, subscriptions = handshake(conn, roles, blocked)
                if subscriptions is None or (role in sessions and not sessions[role].done()):
                    conn.close()
                    continue
                if role not in fixtures:
                    fixtures[role] = load_session(args, role)
                if start is None:
                    start = time.monotonic()
                    deadline = start + args.seconds
                    if not args.roles:
                        roles = (role,)
                sessions[role] = pool.submit(replay, conn, role, subscriptions)
            except (OSError, EOFError, ValueError, struct.error) as error:
                conn.close()
                print(f"REJECT {error}", flush=True)
        for worker in sessions.values():
            worker.result()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", type=Path, default=HERE / "fixtures" / "双路视频样本.bin")
    parser.add_argument("--fixture-exe", type=Path, default=HERE.parent / "build/release/match_session_test.exe")
    parser.add_argument("--competition", choices=("ul2027", "uc2027"), default="ul2027")
    parser.add_argument("--mqtt-port", type=int, default=59335)
    parser.add_argument("--video-port", type=int, default=59336)
    parser.add_argument("--seconds", type=int, default=180)
    parser.add_argument("--roles", type=int, nargs="+", help="Shared MQTT, consecutive UDP ports in seat order.")
    parser.add_argument("--start-at", type=int, default=0, help="Offset into the scoreboard fixture, in seconds.")
    parser.add_argument("--disconnect", type=fault_window, help="Disconnect MQTT: role:start:end in session seconds.")
    parser.add_argument("--drop-state", type=fault_window, help="Pause telemetry only: role:start:end.")
    parser.add_argument("--drop-radar", type=fault_window, help="Pause UC positions only: role:start:end.")
    parser.add_argument("--wrong-id", type=fault_window, help="Report opposite-team identity: role:start:end.")
    parser.add_argument("--hold-state-at", type=int)
    parser.add_argument("--check-role", type=int, default=3, help="Seat used by --check without a login.")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if not (1 <= args.seconds <= 600 and 49152 <= args.mqtt_port <= 65535 and 49152 <= args.video_port <= 65535):
        parser.error("Use 1..600 seconds and ports 49152..65535.")
    if args.hold_state_at is not None and not 0 <= args.hold_state_at < args.seconds:
        parser.error("Hold tick must fall within replay.")
    if not 0 <= args.start_at <= 3600 - args.seconds:
        parser.error("Start tick and duration must fit in the 3600-second fixture.")
    roles = args.roles or ((args.check_role,) if args.check else allowed(args.competition))
    if not set(roles) <= set(allowed(args.competition)) or len(roles) != len(set(roles)):
        parser.error(f"Choose distinct roles from {allowed(args.competition)}")
    if args.roles and args.video_port+len(args.roles)-1 > 65535:
        parser.error("Not enough consecutive UDP ports.")
    for window in (args.disconnect, args.drop_state, args.drop_radar, args.wrong_id):
        if window and (window[0] not in roles or not 0 <= window[1] < window[2] <= args.seconds):
            parser.error("Fault windows must reference an enabled seat and seconds within this session.")
    if args.check:
        for role in roles:
            ticks, events, period = load_session(args, role)
            for lane in (UDP, CBB):
                packets = [packet for _, topic, packet in events if topic == lane]
                print(f"{lane.decode()}: records={len(packets)} wire_sha256={hashlib.sha256(b''.join(packets)).hexdigest()}")
            print(f"competition={args.competition} role={role} ticks={len(ticks)} messages={sum(map(len,ticks))} period_us={period} "
                  f"radar={sum(t == RADAR for tick in ticks for t, _ in tick)}")
        return
    serve(args)


if __name__ == "__main__":
    main()
