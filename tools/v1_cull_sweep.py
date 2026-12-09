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


def run_pair(binary, cam, frames, chunk_columns, work_dir, tag):
    shot = os.path.join(work_dir, tag + "_cull.bmp")
    alt = os.path.join(work_dir, tag + "_nocull.bmp")
    command = [binary, "--novsync", "--novalidation", "--stream",
               "--chunks", str(chunk_columns), "--frames", str(frames),
               "--cam", cam, "--clock", CLOCK, "--user", os.path.join(work_dir, tag + "_u"),
               "--shot", shot, "--shot-alt", alt]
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
    if not os.path.exists(shot) or not os.path.exists(alt):
        return None, counts, done
    return bmp_diff.compare(shot, alt, quiet=True), counts, done


def run_control(binary, cam, culled_shot, frames, chunk_columns, work_dir, tag):
    """The same pose, culling ON twice, in two processes.

    This is the sweep's own proof that its method works. If two culled runs of one pose do not
    match, the picture is not a function of the pose and the clock, and every difference this
    sweep reports would be noise from somewhere else -- so a control that differs invalidates
    the sweep rather than proving a cull bug.
    """
    again = os.path.join(work_dir, tag + "_control.bmp")
    command = [binary, "--novsync", "--novalidation", "--stream",
               "--chunks", str(chunk_columns), "--frames", str(frames),
               "--cam", cam, "--clock", CLOCK, "--user", os.path.join(work_dir, tag + "_uc"),
               "--shot", again]
    done = subprocess.run(command, capture_output=True, text=True, timeout=600)
    if not os.path.exists(again):
        return None
    return bmp_diff.compare(culled_shot, again, quiet=True)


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
    args = parser.parse_args(argv[1:])

    if not os.path.exists(args.binary):
        print("v1_cull_sweep: no %s (build with `scons v1release`)" % args.binary,
              file=sys.stderr)
        return 1

    CLOCK = args.clock

    chosen = range(len(POSES)) if args.pose is None else [args.pose]
    keep = args.keep or args.pose is not None
    work_dir = tempfile.mkdtemp(prefix="v1-cull-sweep-")
    failures = 0
    untested = 0
    invalid = 0
    for index in chosen:
        label, cam = POSES[index]
        differing, counts, done = run_pair(args.binary, cam, args.frames, args.chunks,
                                           work_dir, "pose%02d" % index)
        control = None
        if differing is not None:
            control = run_control(args.binary, cam,
                                  os.path.join(work_dir, "pose%02d_cull.bmp" % index),
                                  args.frames, args.chunks, work_dir, "pose%02d" % index)
        if control is None or control != 0:
            invalid += 1
            print("pose %2d  %-28s cam %-22s CONTROL DIFFERS (%s pixels, culling on twice)"
                  % (index, label, cam, control))
            if differing is None:
                failures += 1
            continue
        if differing is None:
            print("pose %2d  %-28s RUN FAILED (%s)" % (index, label,
                                                       done.returncode))
            if done.stderr.strip():
                print("   " + done.stderr.strip().splitlines()[-1])
            failures += 1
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
