#!/usr/bin/env python3
"""Independently check a candump-format CAN log of EngineData (0x100) frames.

This re-implements the receiver's rules in Python (CRC-8 SAE J1850, 4-bit
alive counter, 30 ms timeout) and decodes the signals, so the C code is
checked by a second implementation instead of by itself.

    ./build/canlite_sim -f 2>/dev/null | python3 tools/check_log.py \
        --expect INITIAL=1,OK=88,OK_SOME_LOST=2,REPEATED=1,WRONG_SEQUENCE=2,WRONG_CRC=1,TIMEOUTS=1

Exit code 0 if the log matches --expect (or no --expect was given), 1 if not.
"""
import argparse
import re
import sys
from collections import Counter

ENGINE_ID = 0x100
LINE_RE = re.compile(r"^\((\d+)\.(\d{6})\)\s+\S+\s+([0-9A-Fa-f]{3})#([0-9A-Fa-f]*)$")


def crc8_sae_j1850(data: bytes) -> int:
    crc = 0xFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1D) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc ^ 0xFF


def frame_crc(can_id: int, data: bytes) -> int:
    return crc8_sae_j1850(bytes([can_id & 0xFF, (can_id >> 8) & 0xFF]) + data[1:])


def decode(data: bytes) -> dict:
    """Decode the signals. Intel ones via int.from_bytes, torque by hand."""
    rpm = int.from_bytes(data[2:4], "little") * 0.25
    coolant = data[4] - 40
    throttle = data[5] * 0.4
    torque_raw = (data[6] << 4) | (data[7] >> 4)  # Motorola, 12 bits from bit 55
    if torque_raw & 0x800:
        torque_raw -= 0x1000
    return {"rpm": rpm, "coolant": coolant, "throttle": throttle,
            "torque": torque_raw * 0.5}


def parse(lines):
    for n, line in enumerate(lines, 1):
        line = line.strip()
        if not line:
            continue
        m = LINE_RE.match(line)
        if not m:
            raise ValueError(f"line {n}: not a candump log line: {line!r}")
        t_us = int(m.group(1)) * 1_000_000 + int(m.group(2))
        yield t_us, int(m.group(3), 16), bytes.fromhex(m.group(4))


def check(lines, max_delta=2, timeout_ms=30):
    stats = Counter()
    ranges = {}
    last_counter = None
    last_valid_us = None

    for t_us, can_id, data in parse(lines):
        if can_id != ENGINE_ID:
            stats["IGNORED_IDS"] += 1
            continue
        if len(data) < 2 or data[0] != frame_crc(can_id, data):
            stats["WRONG_CRC"] += 1
            continue

        counter = data[1] & 0x0F
        if last_counter is None:
            status = "INITIAL"
        else:
            delta = (counter - last_counter) % 16
            if delta == 0:
                status = "REPEATED"
            elif delta == 1:
                status = "OK"
            elif delta <= max_delta:
                status = "OK_SOME_LOST"
            else:
                status = "WRONG_SEQUENCE"
        stats[status] += 1
        if status != "REPEATED":
            last_counter = counter

        if status in ("INITIAL", "OK", "OK_SOME_LOST"):
            # The receiver times out if valid frames are more than
            # timeout_ms apart (it checks once per 10 ms period).
            if last_valid_us is not None and \
                    (t_us - last_valid_us) > timeout_ms * 1000:
                stats["TIMEOUTS"] += 1
            last_valid_us = t_us
            for name, value in decode(data).items():
                lo, hi = ranges.get(name, (value, value))
                ranges[name] = (min(lo, value), max(hi, value))

    return stats, ranges


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("logfile", nargs="?", help="candump log (default: stdin)")
    ap.add_argument("--expect", help="comma list NAME=count, e.g. OK=10,WRONG_CRC=1")
    args = ap.parse_args()

    with (open(args.logfile) if args.logfile else sys.stdin) as fh:
        stats, ranges = check(fh)

    print("E2E results:")
    for name in sorted(stats):
        print(f"  {name:15s} {stats[name]}")
    print("Signal ranges (valid frames):")
    for name, (lo, hi) in ranges.items():
        print(f"  {name:15s} {lo:g} .. {hi:g}")

    if not args.expect:
        return 0
    failed = False
    for item in args.expect.split(","):
        name, _, want = item.partition("=")
        got = stats.get(name.strip(), 0)
        if got != int(want):
            print(f"MISMATCH {name}: expected {want}, got {got}")
            failed = True
    print("RESULT:", "FAIL" if failed else "PASS")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
