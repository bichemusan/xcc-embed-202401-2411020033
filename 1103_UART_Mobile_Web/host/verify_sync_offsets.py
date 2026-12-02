#!/usr/bin/env python3
"""Repeat the 0xFF boundary recovery against a real serial port."""

from __future__ import annotations

import argparse
import time

import serial

from server import SyncSession, parse_line


def drain_for(handle: serial.Serial, duration: float = 0.15) -> None:
    end = time.monotonic() + duration
    while time.monotonic() < end:
        if handle.in_waiting:
            handle.read(handle.in_waiting)
        else:
            time.sleep(0.01)


def run_case(handle: serial.Serial, offset: int) -> tuple[bool, str]:
    handle.reset_input_buffer()
    if offset:
        handle.write(b"\xff" * offset)
        handle.flush()
        time.sleep(0.03)
        drain_for(handle)

    session = SyncSession()
    now = time.monotonic()
    outgoing = session.start(now)
    handle.write(outgoing)
    handle.flush()
    probe_position = None

    while session.active and time.monotonic() < session.deadline + 0.2:
        raw = handle.readline()
        if not raw:
            continue
        text = raw.decode("ascii", errors="replace")
        event = parse_line(text)
        if event is None:
            continue
        outgoing, outcome = session.handle(
            event["kind"], event.get("value"), time.monotonic()
        )
        if outgoing:
            handle.write(outgoing)
            handle.flush()
        if outcome and "probe_position" in outcome:
            probe_position = outcome["probe_position"]
        if outcome and outcome.get("done"):
            return (
                bool(outcome["success"]),
                f"seed={offset}, probe_position={probe_position}, {outcome['reason']}",
            )

    return False, f"seed={offset}, probe_position={probe_position}, timeout"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("port")
    parser.add_argument("--baud", type=int, default=115200)
    args = parser.parse_args()

    failures = 0
    with serial.Serial(args.port, args.baud, timeout=0.1) as handle:
        handle.reset_input_buffer()
        time.sleep(0.2)
        for offset in range(7):
            ok, detail = run_case(handle, offset)
            print(("PASS" if ok else "FAIL"), detail)
            if not ok:
                failures += 1
            time.sleep(0.15)
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
