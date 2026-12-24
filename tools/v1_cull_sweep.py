"""Run V1's cull A/B from about twenty viewpoints, and fail on any pixel difference.

`--shot a.bmp --shot-alt b.bmp` already captures one frame twice from one process -- once
culled, once with the test removed -- so a pair differs only in what the cull hid. What a
single pose cannot show is a cull bug that needs a particular view: looking straight up or
down, at a pitch extreme, standing exactly on a chunk boundary, or with the horizon running
through the middle of the screen. This walks those, one process each (so the fill is paid
per pose and the frame count stays out of the run's statistics), and compares.

    py -3 tools/v1_cull_sweep.py               # the whole sweep, exit 1 on any difference
    py -3 tools/v1_cull_sweep.py --frames 800  # shorter fill
    py -3 tools/v1_cull_sweep.py --pose 7      # one viewpoint, keeping its two BMPs

`--self-test` asks the opposite question: can this sweep see a fault at all? It runs up to
three poses with `--cull-fault`, which makes the device's cull test answer the wrong way
(it drops the chunks the camera can see). A pose that culls anything must then differ. If
no pose reports a pixel difference the sweep cannot tell a correct cull from a broken one,
and the run exits 2 instead of printing a zero nobody can trust:

    py -3 tools/v1_cull_sweep.py --self-test   # exit 0 when a fault is detected, 2 if not

Every pose prints the culled/unculled draw counts and the pixel difference the pair found.
The BMPs go to a temporary directory and are deleted unless `--keep` (or a single `--pose`)
asks for them.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

import bmp_diff

# yaw, pitch in degrees; then absolute x, z, y in blocks. Pitch -90 is straight down, +90 is
# straight up. The streamed camera starts at (0, 300, 0) looking -20 degrees, so the poses
# below keep that height unless a pose stands near - or across - a chunk boundary at a
# height a player would have.
POSES = [
    ("horizon, looking ahead", "0,0"),
    ("half a right turn", "90,0"),
    ("looking back", "180,0"),
    ("half a left turn", "270,0"),
    ("straight up", "0,89.5"),
    ("straight down", "0,-89.5"),
    ("straight up, turned", "90,89.5"),
    ("straight down, turned", "90,-89.5"),
    ("diagonal up, 45", "45,60"),
    ("diagonal up, 135", "135,60"),
    ("diagonal up, 225", "225,60"),
    ("diagonal up, 315", "315,60"),
    ("diagonal down, 45", "45,-60"),
    ("diagonal down, 135", "135,-60"),
    ("diagonal down, 225", "225,-60"),
    ("diagonal down, 315", "315,-60"),
    ("on a chunk boundary in x", "0,-20,32,0"),
    ("on a chunk boundary in z", "0,-20,0,32"),
    ("on a chunk corner", "0,-20,32,32"),
    ("across the corner, low", "45,-45,31.99,31.99,140"),
]


# The clock every run is pinned to. It has to be one value for all of them: the sun, the water's
# flow, the cloud drift, a pile's fade and a mob's walk all follow it, and an unpinned run draws
# a different frame every time it is started.
CLOCK = "11.5"


def run_pair(binary, cam, frames, chunk_columns, work_dir, tag, extra=()):
    shot = os.path.join(work_dir, tag + "_cull.bmp")
    alt = os.path.join(work_dir, tag + "_nocull.bmp")
    control = os.path.join(work_dir, tag + "_control.bmp")
    command = [binary, "--novsync", "--novalidation", "--stream",
               "--chunks", str(chunk_columns), "--frames", str(frames),
               "--cam", cam, "--clock", CLOCK, "--user", os.path.join(work_dir, tag + "_u"),
               "--shot", shot, "--shot-alt", alt, "--shot-control", control] + list(extra)
    done = subprocess.run(command, capture_output=True, text=True, timeout=600)
    counts = {"culled_drawn": None, "alt_drawn": None}
    for line in done.stdout.splitlines():
        if line.startswith("[v1] cull:"):
            counts["culled"] = line.strip()
            # `[v1] cull: 1029 of 1032 chunk surfaces culled (99.7%), 7 drawn`
            counts["culled_drawn"] = int(line.rsplit(" ", 2)[-2])
        elif line.startswith("[v1] shot-alt:"):
            counts["alt"] = line.strip()
            counts["alt_drawn"] = int(line.split("drawn ")[1].split(" ")[0])
        elif line.startswith("[v1] no-bounds:"):
            counts["no_bounds"] = line.strip()
    if not (os.path.exists(shot) and os.path.exists(alt) and os.path.exists(control)):
        return None, None, counts, done
    # The control is the frame drawn twice with the test ON, in this one process: 0 pixels is
    # what says the pair below differs only because of the cull test.
    control_differs = bmp_diff.compare(shot, control, quiet=True)
    return bmp_diff.compare(shot, alt, quiet=True), control_differs, counts, done


def self_test(args, chosen, work_dir):
    """Prove the sweep reports a difference when the cull test is made wrong.

    `--cull-fault` drops the chunks the camera can see, so any pose that culls something
    must differ from its unculled twin. A sweep that reports 0 pixels on every pose cannot
    tell a correct cull from a broken one, and that is what exit 2 says.
    """
    faults = []
    for index in chosen:
        label, cam = POSES[index]
        differing, control, counts, done = run_pair(args.binary, cam, args.frames, args.chunks,
                                                    work_dir, "selftest%02d" % index,
                                                    extra=["--cull-fault"])
        if differing is None or control is None:
            faults.append("pose %d: run failed (%s)" % (index, done.returncode))
            print("self-test pose %2d  %-28s RUN FAILED (%s), so the fault was not measured"
                  % (index, label, done.returncode))
            if done.stderr.strip():
                print("   " + done.stderr.strip().splitlines()[-1])
            continue
        print("self-test pose %2d  %-28s cam %-22s %d px differ, control %d"
              % (index, label, cam, differing, control))
        if control != 0:
            # The same frame twice must agree; when it does not, the difference below is
            # not evidence of the fault and counts as no measurement.
            faults.append("pose %d: control differs (%d px)" % (index, control))
            print("  the control differs, so this pose measured nothing")
            continue
        if differing > 0:
            print("v1_cull_sweep: self-test OK -- pose %d reports %d differing pixels, so the"
                  " sweep detects a broken cull test" % (index, differing))
            return 0
    print("v1_cull_sweep: SELF-TEST FAILED -- %d pose(s) run with --cull-fault and none"
          " reported a pixel difference." % len(chosen))
    print("  The sweep cannot detect a fault in the cull test, so a passing sweep says"
          " nothing. Check that the binary knows --cull-fault (`cmake --build --preset release`) and that"
          " these poses cull anything at all.")
    for fault in faults:
        print("  " + fault)
    return 2


def main(argv):
    global CLOCK
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--binary", default=os.path.join("bin", "vulkan_v1_release.exe"))
    parser.add_argument("--frames", type=int, default=1500,
                        help="frames per run; the fill is paid per pose, so keep it short")
    parser.add_argument("--chunks", type=int, default=32, help="render distance in chunks")
    parser.add_argument("--clock", default=CLOCK,
                        help="the clock value every run is pinned to (default %s)" % CLOCK)
    parser.add_argument("--pose", type=int, default=None, help="run only this pose index")
    parser.add_argument("--keep", action="store_true", help="keep the BMPs")
    parser.add_argument("--quiet", action="store_true", help="one line per pose")
    parser.add_argument("--self-test", action="store_true",
                        help="run poses with --cull-fault and require a pixel difference"
                             " (exit 2 when the sweep cannot detect one)")
    parser.add_argument("--self-test-poses", type=int, default=3,
                        help="how many poses --self-test may try before giving up (default 3)")
    args = parser.parse_args(argv[1:])

    if not os.path.exists(args.binary):
        print("v1_cull_sweep: no %s (build with `cmake --build --preset release`)" % args.binary,
              file=sys.stderr)
        return 1

    CLOCK = args.clock

    work_dir = tempfile.mkdtemp(prefix="v1-cull-sweep-")
    if args.self_test:
        # A single --pose narrows the self-test to it; otherwise a few is enough to prove
        # the sweep can see a fault, and the first one that differs ends the run.
        if args.pose is not None:
            chosen = [args.pose]
        else:
            chosen = list(range(max(1, min(args.self_test_poses, len(POSES)))))
        code = self_test(args, chosen, work_dir)
        if not (args.keep or args.pose is not None):
            shutil.rmtree(work_dir, ignore_errors=True)
        else:
            print("BMPs: %s" % work_dir)
        return code

    chosen = range(len(POSES)) if args.pose is None else [args.pose]
    keep = args.keep or args.pose is not None
    failures = 0
    untested = 0
    invalid = 0
    for index in chosen:
        label, cam = POSES[index]
        differing, control, counts, done = run_pair(args.binary, cam, args.frames, args.chunks,
                                                    work_dir, "pose%02d" % index)
        if differing is None or control is None:
            print("pose %2d  %-28s RUN FAILED (%s), no pictures to compare"
                  % (index, label, done.returncode))
            if done.stderr.strip():
                print("   " + done.stderr.strip().splitlines()[-1])
            failures += 1
            continue
        if control != 0:
            invalid += 1
            print("pose %2d  %-28s cam %-22s CONTROL DIFFERS (%d pixels, culling on twice)"
                  % (index, label, cam, control))
            continue
        bad = differing > 0
        failures += 1 if bad else 0
        # A pose where culling skipped nothing is not evidence: the frame may be empty,
        # and two pictures of nothing agree. Counted separately rather than as a pass.
        culled_drawn = counts.get("culled_drawn")
        alt_drawn = counts.get("alt_drawn")
        skipped = (alt_drawn - culled_drawn) if (culled_drawn is not None
                                                 and alt_drawn is not None) else 0
        empty = skipped <= 0 and not bad
        if empty:
            untested += 1
        print("pose %2d  %-28s cam %-22s %s  %d px differ, control %d"
              % (index, label, cam, "FAIL" if bad else ("no-test" if empty else "ok"),
                 differing, control))
        if not args.quiet or bad:
            if counts.get("culled"):
                print("         %s" % counts["culled"])
            if counts.get("alt"):
                print("         %s" % counts["alt"])
            if counts.get("no_bounds"):
                print("         %s" % counts["no_bounds"])
            if culled_drawn is not None and alt_drawn is not None:
                print("         %d drawn culled, %d with the test off (%d skipped)"
                      % (culled_drawn, alt_drawn, skipped))
            if bad:
                print("         %d pixels differ -- culling hid geometry" % differing)
            elif empty:
                print("         nothing was culled here, so the zero proves nothing")
            else:
                print("         %d pixels differ, so the skipped draws changed nothing"
                      % differing)

    if not keep:
        shutil.rmtree(work_dir, ignore_errors=True)
    else:
        print("BMPs: %s" % work_dir)
    if invalid:
        print("v1_cull_sweep: INVALID -- %d of %d poses drew different pixels with the cull test"
              " ON both times and the clock pinned. The pictures are not a function of the pose,"
              " so this sweep cannot say anything about culling." % (invalid, len(chosen)))
        return 2
    total = len(chosen)
    print("v1_cull_sweep: %d poses, %d with a pixel difference, %d where culling skipped"
          " nothing" % (total, failures, untested))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
