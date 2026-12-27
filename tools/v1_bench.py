#!/usr/bin/env python3
"""V1's own frame-time benchmark: three scenarios, worst-1% frames tracked.

`check_timings.py` gates the boot/fill/settle numbers a player feels once; this one
tracks the frame DISTRIBUTION a player feels every second -- the mean says the build
is fast, the p99 says whether it hitches. Three scenarios, all on the streamed world
at a pinned render distance and window so two runs price the same load:

  still  -- a body standing in the settled world (`--player --frames`)
  fly    -- the scripted 32 blocks/s flight through terrain the streamer is still
           generating (`--fly-seconds`, the same flight check_timings compares)
  crowd  -- the same standing frame with 500 goblins on the summon ring
           (`--mob-crowd`, the game's own `spawn_many` pattern)

Each scenario runs the RELEASE binary (`cmake --build --preset release`), uncapped (`--novsync
--novalidation`), in an isolated `--user` directory so no run reads the player's
save. The metrics gated are the wall-clock mean and p99 per scenario -- p99 is the
worst-1% boundary the mean hides; the worst frame and the GPU p99 are printed for
the record but not gated, because a single frame is machine noise where a percentile
is a distribution.

    python tools/v1_bench.py                 # check against v1_bench_baseline.txt
    python tools/v1_bench.py --write         # print ceilings from this run
    python tools/v1_bench.py --runs 3        # median of three launches per scenario
    python tools/v1_bench.py --binary PATH   # measure a different build
    python tools/v1_bench.py --selftest      # prove the parse/compare fires, no game

Local-only like the timing gate: it needs a window and a GPU, so CI runs only the
self-test (the timing-gate job does both scripts' self-tests).
"""

import argparse
import os
import re
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASELINE = ROOT / "v1_bench_baseline.txt"
V1_DEFAULT = ROOT / "bin" / (
    "vulkan_v1_release.exe" if os.name == "nt" else "vulkan_v1_release"
)
# The window check_timings pins for the Godot comparison; the same pixel count keeps
# this benchmark comparable to those numbers.
WINDOW = "1152x648"
RD = 32
FLY_SECS = 20
STILL_FRAMES = 1800
CROWD = 500
# Settled frames skipped before the stats count (~1 s at the settled frame rate):
# the spawn area's tail -- the player's drop, the first stats print, the crowd's
# one-time placement -- is a different distribution from the steady state the
# scenarios exist to measure, and at 1800 frames it was most of the "still" window.
MEASURE_DELAY = 1200
# Ceilings sit this far above the median, like timings_baseline.txt's 1.5x: frame tails
# on a shared desktop swing wider than boot numbers do, so the factor is 2x and --runs
# exists for the day a single launch is not enough.
CEILING_FACTOR = 2.0

# name -> the flags that make the scenario. Everything else is shared.
SCENARIOS = {
    "still": ["--stream", "--chunks", str(RD), "--player",
              "--frames", str(STILL_FRAMES)],
    "fly": ["--stream", "--chunks", str(RD), "--fly-seconds", "%g" % FLY_SECS],
    "crowd": ["--stream", "--chunks", str(RD), "--player",
              "--mob-crowd", str(CROWD), "--frames", str(STILL_FRAMES)],
}

RAN = re.compile(
    r"\[v1\] ran (\d+) frames: ([\d.]+) ms avg, ([\d.]+) ms worst, "
    r"gpu ([\d.]+) ms avg, gpu ([\d.]+) ms worst")
HITCHES = re.compile(
    r"wall p95 ([\d.]+) ms, p99 ([\d.]+) ms"
    r"(?:, worst-1% avg ([\d.]+) ms)?; gpu p95 ([\d.]+) ms, p99 ([\d.]+) ms")


def find_binary(explicit):
    if explicit:
        path = Path(explicit)
        if not path.exists():
            sys.exit("v1_bench: %s does not exist" % path)
        return path
    if V1_DEFAULT.exists():
        return V1_DEFAULT
    sys.exit(
        "v1_bench: %s is missing; frame times from the debug build are not a "
        "baseline.\n  Build it with: cmake --build --preset release\n"
        "  Or pass --binary to measure a specific build on purpose." % V1_DEFAULT)


def run_scenario(binary, name, args, log_dir, tag):
    """One launch; returns the parsed metric dict. Stdout+stderr land in log_dir."""
    with tempfile.TemporaryDirectory(prefix="farlands-bench-user-") as user_dir:
        command = [str(binary), "--novsync", "--novalidation",
                   "--window", WINDOW, "--user", user_dir,
                   "--no-mouse-capture", "--measure-delay", str(MEASURE_DELAY)] + args
        print("  %s%s: %s" % (name, "" if tag is None else " (%s)" % tag,
                              " ".join(args)), flush=True)
        done = subprocess.run(command, capture_output=True, text=True,
                              errors="replace", timeout=420, cwd=str(ROOT))
        log = Path(log_dir) / ("%s-%s.log" % (name, tag or "run"))
        log.write_text(done.stdout + "\n--- stderr ---\n" + done.stderr,
                       encoding="utf-8")
        if done.returncode != 0:
            sys.exit("v1_bench: %s exited %d (log: %s)" % (name, done.returncode, log))
        return parse_summary(done.stdout, name, log)


def parse_summary(out, name, log):
    """The LAST `ran` and `hitches` lines are the run's own -- the 1s interval lines
    print the same prefixes while the run is going (check_timings' parse_v1 note)."""
    ran = RAN.findall(out)
    hitches = HITCHES.findall(out)
    if not (ran and hitches):
        sys.exit("v1_bench: %s printed no run summary\n%s\n(log: %s)" %
                 (name, out[-1500:], log))
    frames, avg, worst, gpu_avg, gpu_worst = ran[-1]
    wall_p95, wall_p99, top1_avg, gpu_p95, gpu_p99 = hitches[-1]
    return {
        "frames": int(frames),
        "avg_ms": float(avg),
        "worst_ms": float(worst),
        "gpu_avg_ms": float(gpu_avg),
        "gpu_worst_ms": float(gpu_worst),
        "wall_p95_ms": float(wall_p95),
        "wall_p99_ms": float(wall_p99),
        # Empty on a binary that predates the field; the print shows it as n/a.
        "top1_avg_ms": float(top1_avg) if top1_avg else -1.0,
        "gpu_p95_ms": float(gpu_p95),
        "gpu_p99_ms": float(gpu_p99),
    }


def gate_values(results):
    """Scenario name -> the two numbers the baseline gates: mean and p99 wall ms."""
    values = {}
    for name, runs in results.items():
        values["%s_avg_ms" % name] = statistics.median(r["avg_ms"] for r in runs)
        values["%s_p99_ms" % name] = statistics.median(r["wall_p99_ms"] for r in runs)
    return values


def print_run(name, run):
    fps = 1000.0 / run["avg_ms"] if run["avg_ms"] > 0.0 else 0.0
    top1 = ("%.2f" % run["top1_avg_ms"]) if run["top1_avg_ms"] >= 0.0 else "n/a"
    print("    %-5s %5d frames  avg %6.2f ms (%5.0f fps)  p99 %6.2f ms  "
          "worst-1%% avg %6s ms  worst %7.2f ms  "
          "| gpu avg %5.2f  p99 %5.2f  worst %6.2f"
          % (name, run["frames"], run["avg_ms"], fps, run["wall_p99_ms"], top1,
             run["worst_ms"], run["gpu_avg_ms"], run["gpu_p99_ms"],
             run["gpu_worst_ms"]))


def load_baseline(path):
    if not path.exists():
        return {}
    ceilings = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) == 2:
            ceilings[parts[0]] = float(parts[1])
    return ceilings


def compare(values, ceilings):
    """(report lines, regression count); kept pure so --selftest needs no game."""
    lines = []
    regressions = 0
    for key, value in values.items():
        ceiling = ceilings.get(key)
        if ceiling is None:
            lines.append("  SKIP %s: no baseline entry (measured %.2f)" % (key, value))
            continue
        if value > ceiling:
            lines.append("  REGRESSION %s: %.2f > %.2f" % (key, value, ceiling))
            regressions += 1
        else:
            lines.append("  OK %s: %.2f <= %.2f" % (key, value, ceiling))
    return lines, regressions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", help="V1 binary to measure (default the release build)")
    parser.add_argument("--runs", type=int, default=1,
                        help="launches per scenario to median (default 1)")
    parser.add_argument("--write", action="store_true",
                        help="print baseline ceiling lines, do not check")
    parser.add_argument("--selftest", action="store_true",
                        help="prove the parse and comparison fire, no game launch")
    args = parser.parse_args()

    if args.selftest:
        log = ("[v1] 1s: 600 frames: 1.60 ms avg, 9.00 ms worst, gpu 1.40 ms avg, "
               "gpu 2.00 ms worst; 32 columns, 64 chunks, 100 surfaces, 50 draw calls, "
               "1000 vertices, 500 triangles\n"
               "[v1] hitches: 3 of 600 frames over 16.7 ms (0.5%, 1.00/s), 0 over 33.3 ms "
               "(0.0%), worst 9.00 ms; wall p95 2.00 ms, p99 4.00 ms, worst-1% avg 5.50 ms; "
               "gpu p95 2.50 ms, p99 3.00 ms\n"
               "[v1] ran 1800 frames: 1.50 ms avg, 8.00 ms worst, gpu 1.30 ms avg, "
               "gpu 2.10 ms worst; 32 columns, 64 chunks, 100 surfaces, 50 draw calls, "
               "1000 vertices, 500 triangles\n"
               "[v1] hitches: 5 of 1800 frames over 16.7 ms (0.3%, 0.50/s), 1 over 33.3 ms "
               "(0.1%), worst 8.00 ms; wall p95 1.80 ms, p99 3.50 ms, worst-1% avg 4.25 ms; "
               "gpu p95 2.20 ms, p99 2.80 ms\n")
        parsed = parse_summary(log, "selftest", Path("selftest.log"))
        expected = {"frames": 1800, "avg_ms": 1.5, "wall_p99_ms": 3.5,
                    "worst_ms": 8.0, "gpu_p99_ms": 2.8, "top1_avg_ms": 4.25}
        for key, want in expected.items():
            if parsed[key] != want:
                print("FAILED: parse_summary %s = %r, want %r" % (key, parsed[key], want))
                return 1
        passing, ok = compare({"still_avg_ms": 1.5}, {"still_avg_ms": 3.0})
        failing, bad = compare({"still_avg_ms": 4.0}, {"still_avg_ms": 3.0})
        missing, skipped = compare({"still_avg_ms": 1.5}, {})
        if ok != 0 or bad != 1 or skipped != 0 or "SKIP" not in missing[0]:
            print("FAILED: pass=%d fail=%d skip=%d" % (ok, bad, skipped))
            return 1
        print("v1_bench selftest OK: the last ran/hitches lines parse (interval lines "
              "ignored), and pass/fail/missing-entry paths fire")
        return 0

    binary = find_binary(args.binary)
    stat = binary.stat()
    print("binary: %s (%.1f MB, %s)" % (
        binary, stat.st_size / 1048576.0,
        time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(stat.st_mtime))))

    log_dir = tempfile.mkdtemp(prefix="farlands-bench-")
    print("raw logs: %s" % log_dir)
    results = {}
    for name, scenario_args in SCENARIOS.items():
        runs = []
        for index in range(max(1, args.runs)):
            tag = None if args.runs <= 1 else "run%d" % (index + 1)
            runs.append(run_scenario(binary, name, scenario_args, log_dir, tag))
            print_run(name, runs[-1])
        results[name] = runs

    values = gate_values(results)
    print("\n--- gated medians (%d launch(es) per scenario) ---" % max(1, args.runs))
    for key in sorted(values):
        print("  %-16s %.2f ms" % (key, values[key]))

    if args.write:
        print("\n--- ceilings at %.1fx this run ---" % CEILING_FACTOR)
        for key, value in values.items():
            print("%s %.2f" % (key, value * CEILING_FACTOR))
        return 0

    ceilings = load_baseline(BASELINE)
    if not ceilings:
        sys.exit("v1_bench: %s has no entries; run --write first" % BASELINE)
    print("\n--- ceiling check (%s) ---" % BASELINE.name)
    lines, regressions = compare(values, ceilings)
    print("\n".join(lines))
    if regressions:
        print("\nFAILED: %d metric(s) regressed beyond the baseline." % regressions)
        return 1
    print("\nAll frame times within baseline.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
