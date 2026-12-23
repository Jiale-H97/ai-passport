#!/usr/bin/env python3
"""Export Pomodoro statistics from an AI Passport USB serial stream or log file."""

from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
import time
from pathlib import Path

CSV_BEGIN = "--- POMODORO_EXPORT_CSV_BEGIN ---"
CSV_END = "--- POMODORO_EXPORT_CSV_END ---"
JSON_BEGIN = "--- POMODORO_EXPORT_JSON_BEGIN ---"
JSON_END = "--- POMODORO_EXPORT_JSON_END ---"


def extract_block(text: str, start_marker: str, end_marker: str) -> str | None:
    start = text.find(start_marker)
    if start < 0:
        return None
    body_start = start + len(start_marker)
    end = text.find(end_marker, body_start)
    if end < 0:
        return None
    return text[body_start:end].strip()


def read_from_serial(port: str, baud: int, sync_date: bool, timeout_s: float) -> str:
    try:
        import serial  # type: ignore
    except ImportError as exc:
        raise RuntimeError(
            "pyserial is required for --port mode (install with `pip install pyserial`)."
        ) from exc

    chunks: list[str] = []
    with serial.Serial(port=port, baudrate=baud, timeout=0.25) as ser:
        time.sleep(0.15)
        if sync_date:
            now = dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
            ser.write(f"DATE {now}\n".encode("ascii"))
            ser.flush()
            time.sleep(0.2)
        ser.write(b"EXPORT\n")
        ser.flush()
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            data = ser.read(4096)
            if data:
                chunks.append(data.decode("utf-8", errors="replace"))
                joined = "".join(chunks)
                if CSV_END in joined and JSON_END in joined:
                    break
    return "".join(chunks)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument("--port", help="USB serial port (e.g. /dev/ttyACM0 or COM3)")
    src.add_argument("--from-stream", type=Path, help="Captured serial log file")
    parser.add_argument("--baud", type=int, default=115200, help="Serial baud rate")
    parser.add_argument(
        "--sync-date",
        action="store_true",
        help="Send host DATE YYYY-MM-DD HH:MM:SS before requesting EXPORT",
    )
    parser.add_argument(
        "--timeout", type=float, default=6.0, help="Serial read timeout (seconds)"
    )
    parser.add_argument("--csv", type=Path, help="Output path for extracted CSV")
    parser.add_argument("--json", type=Path, help="Output path for extracted JSON")
    args = parser.parse_args(argv)

    if args.from_stream is not None:
        raw = args.from_stream.read_text(encoding="utf-8")
    else:
        raw = read_from_serial(args.port, args.baud, args.sync_date, args.timeout)

    csv_block = extract_block(raw, CSV_BEGIN, CSV_END)
    json_block = extract_block(raw, JSON_BEGIN, JSON_END)
    if csv_block is None and json_block is None:
        print("ERROR: no Pomodoro export blocks found in stream", file=sys.stderr)
        return 1

    if csv_block is not None:
        if args.csv is not None:
            args.csv.write_text(csv_block + "\n", encoding="utf-8")
            print(f"Wrote CSV: {args.csv}")
        else:
            print(csv_block)

    if json_block is not None:
        parsed = json.loads(json_block)
        pretty = json.dumps(parsed, ensure_ascii=False, indent=2)
        if args.json is not None:
            args.json.write_text(pretty + "\n", encoding="utf-8")
            print(f"Wrote JSON: {args.json}")
        elif args.csv is None:
            print(pretty)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
