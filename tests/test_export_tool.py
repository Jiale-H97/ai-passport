#!/usr/bin/env python3
"""Verify tools/export_pomodoro_stats.py offline extraction of CSV and JSON blocks."""

from __future__ import annotations

import csv
import io
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "export_pomodoro_stats.py"

SAMPLE_LOG = """I (120) pomo_app: Ready
--- POMODORO_EXPORT_CSV_BEGIN ---
section,key,pomodoros,focus_min,extra
summary_day,2026-12-23,2,50,today
summary_week,2026-12-21_2026-12-27,4,120,active_days=3
summary_month,2026-12,4,120,active_days=3
summary_total,all,5,145,streak=4;best=4
daily,2026-12-23,2,50,
monthly,2026-12,4,120,
--- POMODORO_EXPORT_CSV_END ---
--- POMODORO_EXPORT_JSON_BEGIN ---
{"generated_date":"2026-12-23","today":{"date":"2026-12-23","pomodoros":2,"focus_min":50},"week":{"start":"2026-12-21","end":"2026-12-27","pomodoros":4,"focus_min":120,"active_days":3},"month":{"month":"2026-12","pomodoros":4,"focus_min":120,"active_days":3},"total":{"pomodoros":5,"focus_min":145,"current_streak":4,"best_streak":4},"daily":[{"date":"2026-12-23","pomodoros":2,"focus_min":50}],"monthly":[{"month":"2026-12","pomodoros":4,"focus_min":120}]}
--- POMODORO_EXPORT_JSON_END ---
"""


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="pomo-export-test-") as tmp:
        td = Path(tmp)
        log_path = td / "capture.log"
        csv_path = td / "out.csv"
        json_path = td / "out.json"
        log_path.write_text(SAMPLE_LOG, encoding="utf-8")

        subprocess.run(
            [
                sys.executable,
                str(TOOL),
                "--from-stream",
                str(log_path),
                "--csv",
                str(csv_path),
                "--json",
                str(json_path),
            ],
            check=True,
        )

        rows = list(csv.DictReader(io.StringIO(csv_path.read_text(encoding="utf-8"))))
        assert len(rows) == 6, rows
        assert rows[0]["section"] == "summary_day" and rows[0]["pomodoros"] == "2"

        data = json.loads(json_path.read_text(encoding="utf-8"))
        assert data["generated_date"] == "2026-12-23"
        assert data["week"]["pomodoros"] == 4
        assert data["month"]["focus_min"] == 120
        assert len(data["daily"]) == 1

        # Negative test: empty log must return non-zero.
        empty = td / "empty.log"
        empty.write_text("no export here\n", encoding="utf-8")
        res = subprocess.run(
            [sys.executable, str(TOOL), "--from-stream", str(empty)],
            capture_output=True,
        )
        assert res.returncode != 0

    print("test_export_tool: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
