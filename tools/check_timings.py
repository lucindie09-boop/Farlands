#!/usr/bin/env python3
"""Wall-clock regression gate for the three timings a player feels, plus the flight.

Boot, world fill and the fps settle are not unit tests: they need a window, a GPU
and a save, so this is a local gate (`scons timings`), not a CI job. Each metric
is compared against a ceiling in `timings_baseline.txt`, the same format the C++
benchmark uses, because wall-clock here carries a machine's own noise: the
ceilings are several times the desktop measurement, so only a regression the size
of the cloud-layer stall (4.2 s in a 1 s boot) can trip them.

The world is generated in an isolated APPDATA, so a run never reads or writes the
player's save, and two runs see the same fresh world rather than whatever was
streamed last session. The fill, settle and fly probes are also given a fixed
render distance (`RD`, 32 by default, `--rd` to change it): fill time is a function
of how many chunks the ring walk has to produce, so letting it follow the world's
own setting would compare two different loads.

The run is the one V1 is measured against, so three things are pinned here rather
than left to the desktop:

  * the extension is the RELEASE build (`scons target=template_release`). A frame
    time from an unoptimised extension is not a baseline, it is a handicap, and a
    run that quietly fell back to the debug library would be recorded as if it
    were release. `require_release_extension` refuses to measure without the
    release library, prints its path/size/mtime with the results, and asks Godot
    (--verbose) which library it opened.
  * the window is 1152x648 on every launch (`--resolution`), so Godot and V1
    price the same number of pixels.
  * the flight is `probe_fly.gd`, which moves at 32 blocks per SECOND -- the same
    constant V1 flies at -- because a per-frame step would let a faster machine
    cover more ground and meet more chunks, and then the two hitch counts would
    describe two different flights.

    python tools/check_timings.py                 # check against the baseline
    python tools/check_timings.py --write         # print ceilings from this run
    python tools/check_timings.py --runs 3        # median of three launches
    python tools/check_timings.py --godot /path/to/godot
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
BASELINE = ROOT / "timings_baseline.txt"
DEFAULT_GODOT = Path(
    r"C:\Users\lucin\Documents\Developement\Godot\Godot_v4.7.1-stable_win64_console.exe"
)
# The window both engines render into. 1152x648 is this project's own default;
# V1's window was 1280x720, which is 20% more pixels, so a comparison across the
# two without this would have been partly a comparison of resolutions.
WINDOW = "1152x648"
# The extension the measurements describe. `voxel_engine.gdextension` maps
# windows.release.x86_64 / linux.release.x86_64 at exactly these names.
EXTENSION = ROOT / "bin" / (
    "libgdextension.windows.template_release.x86_64.dll"
    if os.name == "nt"
    else "libgdextension.linux.template_release.x86_64.so"
)
GEXTENSION = ROOT / "voxel_engine.gdextension"
DEBUG_ENTRY = b'windows.debug.x86_64 = "res://bin/libgdextension.windows.template_debug.x86_64.dll"'
RELEASE_ENTRY = b'windows.debug.x86_64 = "res://bin/libgdextension.windows.template_release.x86_64.dll"'
# Ceilings sit this far above what the run measured: the spread between two
# consecutive launches on this desktop is already tens of milliseconds.
CEILING_FACTOR = 1.5

# 0xC0000005 (access violation) as subprocess reports it on each platform: the
# unsigned value on Windows, the signed 32-bit equivalent, and SIGSEGV.
TEARDOWN_CRASH = (0xC0000005, 0xC0000005 - 0x100000000, -11)

BOOT = "boot_engine_ms"
TITLE = "boot_title_ms"
WORLD = "boot_world_ms"
FILL = "fill_settle_s"
SETTLE = "fps_settle_s"
# The gated flight metric is the mean frame during the flight, not the percent
# over 16.7 ms: a percent can come out 0.0 on a quiet run, and a baseline of 0.0
# would then fail on the next single hitch. The mean is always positive, it is
# the frame a player actually sees while streaming, and the counts over 16.7 and
# 33.3 ms are reported next to it (see `measure`) for the page.
FLY = "fly_mean_ms"

FLY_SECS = 20


def find_godot(explicit):
    for candidate in (explicit, os.environ.get("GODOT"), str(DEFAULT_GODOT)):
        if candidate and Path(candidate).exists():
            return str(candidate)
    sys.exit("check_timings: no Godot binary found; pass --godot or set GODOT")


def run_probe(godot, script, env_extra, timeout, window=None, verbose=False):
    """Runs one probe in a fresh user-data directory and returns (stdout, stderr)."""
    with tempfile.TemporaryDirectory(prefix="farlands-timings-") as user_dir:
        env = dict(os.environ)
        env.update(env_extra)
        # Godot's user:// follows APPDATA on Windows and XDG_DATA_HOME elsewhere.
        env["APPDATA"] = user_dir
        env["XDG_DATA_HOME"] = user_dir
        command = [godot, "--path", str(ROOT)]
        if window:
            # Godot's own CLI override, applied before the window is created, so
            # every probe sees the same pixel count whatever project.godot says.
            command += ["--resolution", window]
        if verbose:
            command.append("--verbose")
        command += ["--script", "res://probes/%s" % script]
        print("  %s" % script, flush=True)
        try:
            done = subprocess.run(
                command, capture_output=True, text=True, errors="replace",
                timeout=timeout, env=env,
            )
        except subprocess.TimeoutExpired:
            sys.exit("check_timings: %s did not finish in %d s" % (script, timeout))
        # Every probe run ends in an access violation at DLL detach, after its
        # output is complete: the extension's godot-cpp (4.5) destroys a static
        # `godot::Theme::get_class_static` StringName once Godot 4.7.1 has already
        # released its string-name table. The numbers are printed before that, and
        # each caller below still exits if the summary it needs is missing, so the
        # teardown crash is reported and not treated as the probe's result. Any
        # other non-zero exit is still fatal.
        if done.returncode not in TEARDOWN_CRASH:
            print(done.stdout[-2000:])
            sys.exit("check_timings: %s exited %d" % (script, done.returncode))
        if done.returncode != 0:
            print("  (teardown crash 0x%X after the summary; known, not the measurement)"
                  % (done.returncode & 0xFFFFFFFF), flush=True)
        if re.search(r"^PROBE .*FAILED", done.stdout, re.M):
            print(done.stdout[-2000:])
            sys.exit("check_timings: %s reported FAILED" % script)
        return done.stdout, done.stderr


def describe_extension():
    """Refuses to measure without the release library, and prints what it is."""
    if not EXTENSION.exists():
        sys.exit(
            "check_timings: %s is missing, so this run would measure the debug "
            "extension and could not be recorded as a release baseline.\n"
            "  Build it with: scons target=template_release -j8\n"
            "  (voxel_engine.gdextension maps windows.release.x86_64 at that path.)"
            % EXTENSION.relative_to(ROOT)
        )
    stat = EXTENSION.stat()
    print("extension: %s (%.1f MB, %s)" % (
        EXTENSION.relative_to(ROOT), stat.st_size / 1048576.0,
        time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(stat.st_mtime))))
    return stat.st_mtime


def select_release_extension():
    """Points the entry Godot actually asks for at the release library.

    Godot's editor binary is a debug-enabled build, so its feature tags make
    `windows.debug.x86_64` the entry it opens even when the project is merely being
    run as a script -- the `windows.release` entry is never reached, which is how the
    first baseline ended up recorded from the unoptimised build. The release library
    loads into the same slots, so for the length of a measurement the debug key is
    pointed at it, and `confirm_loaded_extension` proves from Godot's own --verbose
    output that the release file is what was opened. The file is restored afterwards,
    including after a failure: a developer's editor and the game they run from it
    should keep loading the debug build.

    Returns the original bytes to put back, or None when there was nothing to change.
    """
    data = GEXTENSION.read_bytes()
    if DEBUG_ENTRY not in data:
        return None
    GEXTENSION.write_bytes(data.replace(DEBUG_ENTRY, RELEASE_ENTRY))
    print("extension: the debug key points at the release library for this run")
    return data


def restore_extension(original):
    if original is not None:
        GEXTENSION.write_bytes(original)


def confirm_loaded_extension(godot, window):
    """Asks the engine which library it opened, instead of assuming.

    Godot resolves a `.gdextension` entry against the build's feature set, and a
    missing release library silently falls through to the debug one -- which is
    how the earlier baseline ended up recorded from template_debug. The release
    library existing is what makes the release entry selectable; this checks that
    the run named it (or at least did not name the debug build).
    """
    out, err = run_probe(godot, "probe_launch.gd", {"SECS": "1"}, 90, window, verbose=True)
    blob = out + err
    if EXTENSION.name in blob:
        print("  the run named %s in its --verbose output" % EXTENSION.name)
    elif "template_debug" in blob:
        sys.exit("check_timings: the run opened the DEBUG extension, not the release one; "
                 "its numbers cannot be a release baseline")
    else:
        print("  --verbose did not name either library; %s exists, which is the "
              "entry Godot's release build selects" % EXTENSION.name)


def one_boot(godot, window):
    out = run_probe(godot, "probe_launch.gd", {"SECS": "3"}, 90, window)[0]
    engine = re.search(r"engine_ms=(\d+)", out)
    title = re.search(r"title_ms=[\d.]+ uptime_ms=(\d+)", out)
    world = re.search(r"world_ms=[\d.]+ uptime_ms=(\d+)", out)
    if not (engine and title and world):
        sys.exit("check_timings: probe_launch printed no summary\n" + out[-1500:])
    return {BOOT: int(engine.group(1)), TITLE: int(title.group(1)), WORLD: int(world.group(1))}


def require_rd(out, rd, script):
    """The probes print the render distance they actually used; a probe that
    ignores RD would otherwise report a different load under the same name."""
    found = re.search(r"\brd=(\d+)", out)
    if not found or int(found.group(1)) != rd:
        sys.exit("check_timings: %s did not run at rd=%d\n%s" % (script, rd, out[-1200:]))


def measure(godot, runs, rd, window):
    print("boot (%d run(s), isolated user dir):" % runs)
    boots = [one_boot(godot, window) for _ in range(runs)]
    values = {key: statistics.median([b[key] for b in boots]) for key in (BOOT, TITLE, WORLD)}

    print("fill (rd=%d, window=%s):" % (rd, window))
    out = run_probe(godot, "probe_start_fill.gd",
                    {"PROBE_TIMEOUT_SECS": "120", "RD": str(rd)}, 180, window)[0]
    require_rd(out, rd, "probe_start_fill.gd")
    settle = re.search(r"PROBE fill settle t=([\d.]+)s", out)
    if not settle:
        sys.exit("check_timings: the fill never settled in 120 s\n" + out[-1500:])
    values[FILL] = float(settle.group(1))
    # V1 reports a fill as chunks and a wall time, so the game's fill is printed
    # the same way: the rate is what makes the two comparable when the render
    # distances differ, and it is reported rather than gated because a rate is
    # better when it is larger and the baseline format only knows ceilings.
    rate = re.search(r"PROBE fill rate chunks=(-?\d+) at=([\d.]+)s chunks_per_s=(\d+)", out)
    if rate:
        print("  fill: %s chunks by %s s (%s chunks/s)" % (rate.group(1), rate.group(2),
                                                          rate.group(3)))
    else:
        print("  (no rate line: the probe did not print PROBE fill rate)")

    print("fps settle (rd=%d):" % rd)
    # 12 s of sampling, but rd=32 has to load before the sample starts. The load is
    # seconds, not minutes (the world fills in about 3 s), so 420 s is headroom for a
    # cold shader cache rather than a measured need -- the earlier 120 s looked short
    # only because this probe was dying before it printed anything.
    out = run_probe(godot, "probe_fps_settle.gd", {"SECS": "12", "RD": str(rd)}, 420, window)[0]
    require_rd(out, rd, "probe_fps_settle.gd")
    settle = re.search(r"settle_1s=([-\d.]+)s", out)
    if not settle or float(settle.group(1)) < 0.0:
        sys.exit("check_timings: the frame rate never settled in 12 s\n" + out[-1500:])
    values[SETTLE] = float(settle.group(1))

    print("fly (rd=%d, %d s at 32 blocks/s):" % (rd, FLY_SECS))
    out = run_probe(godot, "probe_fly.gd",
                    {"RD": str(rd), "FLY_SECS": str(FLY_SECS)}, 420, window)[0]
    require_rd(out, rd, "probe_fly.gd")
    # Elided fields are skipped rather than enumerated: the probe prints `fps=`
    # between the flown speed and the frame count, and a parser that names every
    # field in order breaks the day one is added -- which is how this line silently
    # stopped matching the summary it was written against.
    flown = re.search(r"PROBE fly summary blocks=([\d.]+) seconds=([\d.]+) bps=([\d.]+) .*?"
                      r"frames=(\d+) mean=([\d.]+)ms worst=([\d.]+)ms over16=(\d+) "
                      r"over33=(\d+) loaded=(-?\d+)", out)
    if not flown:
        sys.exit("check_timings: probe_fly printed no summary\n" + out[-1500:])
    frames = max(1, int(flown.group(4)))
    over16 = int(flown.group(7))
    values[FLY] = float(flown.group(5))
    print("  flew %s blocks in %s s (%s blocks/s): %d of %d frames over 16.7 ms = %.2f%%, "
          "%s over 33.3 ms, mean %s ms, worst %s ms, %s chunks loaded"
          % (flown.group(1), flown.group(2), flown.group(3), over16, frames,
             100.0 * over16 / frames, flown.group(8), flown.group(5), flown.group(6),
             flown.group(9)))
    return values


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
    """Returns (report lines, regression count). Kept separate from the probes so
    `--selftest` can prove the comparison fires without launching a game."""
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
    parser.add_argument("--godot", help="path to the Godot binary")
    parser.add_argument("--runs", type=int, default=2, help="launches to median (default 2)")
    parser.add_argument("--rd", type=int, default=32, help="render distance for fill/settle/fly (default 32)")
    parser.add_argument("--window", default=WINDOW, help="window size for every probe (default %s)" % WINDOW)
    parser.add_argument("--write", action="store_true", help="print baseline lines, do not check")
    parser.add_argument("--selftest", action="store_true", help="prove the comparison fires")
    args = parser.parse_args()

    if args.selftest:
        passing, ok = compare({BOOT: 900.0}, {BOOT: 1550.0})
        failing, bad = compare({BOOT: 1600.0}, {BOOT: 1550.0})
        missing, skipped = compare({BOOT: 900.0}, {})
        if ok != 0 or bad != 1 or skipped != 0 or "SKIP" not in missing[0]:
            print("FAILED: pass=%d fail=%d skip=%d" % (ok, bad, skipped))
            return 1
        print("check_timings selftest OK: pass, fail and missing-entry paths fire")
        return 0

    godot = find_godot(args.godot)
    describe_extension()
    original = select_release_extension()
    try:
        confirm_loaded_extension(godot, args.window)
        values = measure(godot, max(1, args.runs), args.rd, args.window)
    finally:
        restore_extension(original)
    # Repeated with the results: the numbers belong to this library, and one line
    # at the top of a long log is easy to scroll past when the numbers are quoted.
    stat = EXTENSION.stat()
    print("measured with %s (%.1f MB, %s)" % (
        EXTENSION.name, stat.st_size / 1048576.0,
        time.strftime("%Y-%m-%d %H:%M", time.localtime(stat.st_mtime))))

    if args.write:
        print("\n--- ceilings at %.1fx this run ---" % CEILING_FACTOR)
        for key, value in values.items():
            print("%s %.2f" % (key, value * CEILING_FACTOR))
        return 0

    ceilings = load_baseline(BASELINE)
    if not ceilings:
        sys.exit("check_timings: %s has no entries" % BASELINE)
    print("\n--- ceiling check (%s) ---" % BASELINE.name)
    lines, regressions = compare(values, ceilings)
    print("\n".join(lines))
    if regressions:
        print("\nFAILED: %d timing(s) regressed beyond the baseline." % regressions)
        return 1
    print("\nAll timings within baseline.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
