#!/usr/bin/env python3
"""Summarize completed STARSHIP_PERF_TRACE runs. All durations are milliseconds."""

import argparse
import csv
import math
import statistics
from pathlib import Path


def summarize(path, start, end):
    intervals = []
    hud = []
    reads = []
    captures = []
    submissions = []
    with path.open(newline="") as trace:
        for row in csv.DictReader(trace):
            if not start < float(row["time_ms"]) <= end:
                continue
            intervals.append(float(row["interval_ms"]))
            hud.append(float(row["hud_ms"]))
            reads.append(float(row["readback_ms"]))
            captures.append(float(row.get("capture_ms", 0)))
            submissions.append(float(row["submit_ms"]))

    if not intervals:
        raise ValueError(f"{path} has no frames in the selected window")
    intervals.sort()
    slowest = intervals[-math.ceil(len(intervals) / 100):]
    count = sum(ms > 0 for ms in submissions)
    # Poll and capture can occur on different frames. Amortize the
    # entire window over completed submissions, including pending polls.
    per_update = sum(hud) / count if count else 0
    print(f"{path}  {len(intervals)} frames, {count} HUD submissions")
    print(f"  FPS {1000 / statistics.mean(intervals):.2f}  1% low {1000 / statistics.mean(slowest):.2f}")
    for p in (50, 95, 99, 100):
        print(f"  p{p} {intervals[math.ceil(len(intervals) * p / 100) - 1]:.3f}", end="")
    print(f"  >12.5 ms {sum(ms > 12.5 for ms in intervals)}")
    print(f"  HUD mean/frame {statistics.mean(hud):.3f}  peak {max(hud):.3f}  per update {per_update:.3f}")
    if count:
        print(f"  capture {sum(captures)/count:.3f}  poll/copy {(sum(reads)-sum(captures))/count:.3f}"
              f"  submit {sum(submissions)/count:.3f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("traces", nargs="+", type=Path)
    parser.add_argument("--start-ms", type=float, default=0)
    parser.add_argument("--end-ms", type=float, default=math.inf)
    args = parser.parse_args()
    for trace in args.traces:
        summarize(trace, args.start_ms, args.end_ms)
