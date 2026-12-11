#!/usr/bin/env python3
"""Prove two writers of one save agree, with a tool that links neither engine.

Three checks, all on the machine that runs this script:

  a. dump(fixture) twice is byte-identical.              -- the digest is a function
                                                            of the files, nothing else
  b. V1 round trip: copy the fixture, run V1 headless on the copy (it opens the save,
     generates from its seed and writes on quit), dump the copy: the edits, the inventory
     and the world metadata are identical to the original, or the differing lines listed.
     The settings file is not part of that contract: both builds write `settings.cfg` on
     every quit (`SettingsMenu::_exit_tree` on the game's side).
  c. V1 edits survive: run V1 on another copy with a scripted edit (`--pond`, which
     writes through the game's own `BlockEditor::place_block`), dump it: the cells that
     changed are exactly the pond's, all inside the box around the camera column, and
     none of the fixture's own edits are lost.

What this cannot check is the direction that needs the Godot game: V1 on a
game-written world, and the game opening a V1-written one. Those steps are written out
in docs/save-cross-check.md.

    python tools/save_cross_check.py                        # fixture + bin/vulkan_v1_release.exe
    python tools/save_cross_check.py --fixture tests/mine --v1 bin/vulkan_v1_release.exe
    python tools/save_cross_check.py --skip-v1              # only the digest check

Exit codes: 0 all checks passed, 1 a check failed, 2 a tool or fixture was missing.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_FIXTURE = os.path.join(ROOT, "tools", "fixtures", "v1_save")
DEFAULT_V1 = os.path.join(ROOT, "bin", "vulkan_v1_release.exe")
POND_RADIUS = 2


def say(text=""):
    print(text, flush=True)


def find_compiler():
    """The dump tool is engine-free C++17: any of these three builds it.

    `CXX` wins when it is set, so the machine that needs clang++ at its own path can say
    so; then the usual names on PATH, then the Windows install paths a developer shell
    would put on it.
    """
    if os.environ.get("CXX"):
        return os.environ["CXX"]
    for name in ("g++", "clang++", "clang", "c++"):
        found = shutil.which(name)
        if found:
            return found
    for candidate in (r"C:/msys64/mingw64/bin/g++.exe", r"C:/mingw64/bin/g++.exe",
                      r"C:/Program Files/LLVM/bin/clang++.exe",
                      r"C:/Program Files (x86)/LLVM/bin/clang++.exe"):
        if os.path.exists(candidate):
            return candidate
    # A machine with only MSVC keeps cl.exe inside the developer shell, which this
    # script does not try to set up; say so instead of failing with a mystery.
    return None


def build_dump(work_dir, extra_args):
    compiler = find_compiler()
    if compiler is None:
        say("save_cross_check: no g++/clang++ on PATH; pass --save-dump with a built"
            " binary (g++ -std=c++17 -O2 -I. tools/save_dump.cpp -o save_dump)")
        return None, 2
    exe = os.path.join(work_dir, "save_dump.exe")
    command = [compiler, "-std=c++17", "-O2", "-I.", os.path.join(ROOT, "tools", "save_dump.cpp"),
               "-o", exe] + extra_args
    say("save_cross_check: building save_dump with %s" % os.path.basename(compiler))
    done = subprocess.run(command, capture_output=True, text=True, cwd=ROOT)
    if done.returncode != 0 or not os.path.exists(exe):
        say("save_cross_check: the dump tool did not build:\n" + done.stdout + done.stderr)
        return None, 2
    return exe, 0


def dump(exe, user_dir):
    """The digest lines; the `#` comment carries a path and is not part of it."""
    done = subprocess.run([exe, user_dir], capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError("save_dump failed on %s: %s" % (user_dir, done.stderr.strip()))
    lines = [line for line in done.stdout.splitlines() if not line.startswith("#")]
    return lines


def diff_lines(left, right):
    """Lines only in one side, as (side, line) -- the same shape `diff` prints."""
    left_set = list(left)
    right_set = list(right)
    only_left = [line for line in left_set if line not in right_set]
    only_right = [line for line in right_set if line not in left_set]
    return only_left, only_right


def run_v1(binary, user_dir, frames, extra):
    command = [binary, "--novsync", "--novalidation", "--user", user_dir, "--stream",
               "--chunks", "8", "--frames", str(frames)] + extra
    say("save_cross_check: %s" % " ".join(os.path.basename(part) if i == 0 else part
                                          for i, part in enumerate(command)))
    done = subprocess.run(command, capture_output=True, text=True, cwd=ROOT,
                          timeout=900)
    if done.returncode != 0:
        say("save_cross_check: V1 exited %d" % done.returncode)
        say((done.stderr.strip().splitlines() or ["(no stderr)"])[-1])
        return done
    return done


def check_a(exe, fixture):
    """Same input, same digest, twice."""
    first = dump(exe, fixture)
    second = dump(exe, fixture)
    if first == second:
        say("check a PASS: two dumps of the fixture are identical (%d lines)" % len(first))
        return True
    only_first, only_second = diff_lines(first, second)
    say("check a FAIL: the digest moved between two reads of one directory")
    for line in only_first:
        say("  - " + line)
    for line in only_second:
        say("  + " + line)
    return False


def copy_fixture(fixture, work_dir, name):
    target = os.path.join(work_dir, name)
    shutil.copytree(fixture, target)
    return target


def store_lines(lines):
    """The dump without its `settings=` flag: check b's contract is the edits, the inventory
    and the metadata. Both builds write `settings.cfg` on every quit, so the flag would
    fail the check for a file neither of them treats as part of the world."""
    out = []
    for line in lines:
        if line.startswith("total "):
            parts = [part for part in line.split() if not part.startswith("settings=")]
            out.append(" ".join(parts))
        else:
            out.append(line)
    return out


def check_b(exe, binary, fixture, work_dir, frames):
    """V1 opens the save, writes it back on quit, and the edits, inventory and metadata stay."""
    original = store_lines(dump(exe, fixture))
    copy = copy_fixture(fixture, work_dir, "round_trip")
    done = run_v1(binary, copy, frames, [])
    if done.returncode != 0:
        say("check b FAIL: V1 could not run on the copy")
        return False
    after = store_lines(dump(exe, copy))
    if after == original:
        say("check b PASS: V1 read the save and wrote it back with no change (%d lines)"
            % len(after))
        return True
    only_before, only_after = diff_lines(original, after)
    say("check b FAIL: V1 moved the edits, the inventory or the metadata it did not touch")
    for line in only_before:
        say("  - " + line)
    for line in only_after:
        say("  + " + line)
    return False


def cells(lines):
    """(chunk, local x, y, z, block) for every `edit` line, with its chunk."""
    out = set()
    chunk = None
    for line in lines:
        if line.startswith("chunk "):
            parts = line.split()
            chunk = (int(parts[1]), int(parts[2]), int(parts[3]))
        elif line.startswith("edit ") and chunk is not None:
            parts = line.split()
            local = (int(parts[1]), int(parts[2]), int(parts[3]))
            out.add((chunk[0] * 32 + local[0], chunk[1] * 32 + local[1],
                     chunk[2] * 32 + local[2], int(parts[4])))
    return out


def check_c(exe, binary, fixture, work_dir, frames):
    """A scripted edit through the game's editor lands, and only where it was aimed."""
    before_lines = dump(exe, fixture)
    copy = copy_fixture(fixture, work_dir, "v1_edited")
    done = run_v1(binary, copy, frames, ["--pond", str(POND_RADIUS), "--cam", "0,-45"])
    if done.returncode != 0:
        say("check c FAIL: V1 could not run the edit script")
        return False
    after_lines = dump(exe, copy)

    # The world's own description and the player's things must not move: an edit writes
    # chunk files, not metadata.
    stable_before = [line for line in before_lines
                     if line.startswith(("meta ", "inventory ", "slot ", "chunk_width "))]
    stable_after = [line for line in after_lines
                    if line.startswith(("meta ", "inventory ", "slot ", "chunk_width "))]
    if stable_before != stable_after:
        say("check c FAIL: the edit run changed the world metadata or the inventory")
        for line in diff_lines(stable_before, stable_after)[0]:
            say("  - " + line)
        for line in diff_lines(stable_before, stable_after)[1]:
            say("  + " + line)
        return False

    was = cells(before_lines)
    now = cells(after_lines)
    added = sorted(now - was)
    removed = sorted(was - now)
    if removed:
        say("check c FAIL: the edit run dropped %d cells it did not touch" % len(removed))
        for cell in removed[:10]:
            say("  - %s" % (cell,))
        return False
    if not added:
        say("check c FAIL: the scripted edit wrote nothing; the dump cannot prove it survived")
        return False

    # `--pond` fills the camera's own column: floor(x), floor(z) is (0, 0) and the
    # radius bounds the sheet. Anything outside that box is an edit nobody asked for.
    limit = POND_RADIUS + 1
    outside = [cell for cell in added if abs(cell[0]) > limit or abs(cell[2]) > limit]
    if outside:
        say("check c FAIL: %d edited cells lie outside the pond's box (|x|,|z| <= %d)"
            % (len(outside), limit))
        for cell in outside[:10]:
            say("  ! %s" % (cell,))
        return False

    say("check c PASS: %d cells changed, all within |x|,|z| <= %d of the camera column,"
        " and the fixture's %d edits are still there" % (len(added), limit, len(was)))
    for cell in added[:12]:
        say("  world (%d, %d, %d) = block %d" % cell)
    if len(added) > 12:
        say("  ... and %d more" % (len(added) - 12))
    return True


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--fixture", default=DEFAULT_FIXTURE,
                        help="a user directory holding chunks/ (default tools/fixtures/v1_save)")
    parser.add_argument("--v1", default=DEFAULT_V1, help="the V1 binary (default %s)" % DEFAULT_V1)
    parser.add_argument("--save-dump", default=None,
                        help="use this built save_dump instead of compiling one")
    parser.add_argument("--frames", type=int, default=900,
                        help="frames per V1 run; the fill settles well inside this")
    parser.add_argument("--skip-v1", action="store_true",
                        help="run only check a (a machine with no GPU can still check the digest)")
    parser.add_argument("--keep", action="store_true", help="keep the working directory")
    args = parser.parse_args(argv[1:])

    if not os.path.isdir(os.path.join(args.fixture, "chunks")):
        say("save_cross_check: %s has no chunks/ directory; build one with"
            " python tools/make_save_fixture.py" % args.fixture)
        return 2
    if not args.skip_v1 and not os.path.exists(args.v1):
        say("save_cross_check: no %s (build with `scons v1release`), or pass --skip-v1"
            % args.v1)
        return 2

    work_dir = tempfile.mkdtemp(prefix="save-cross-check-")
    try:
        if args.save_dump:
            exe = args.save_dump
        else:
            exe, code = build_dump(work_dir, [])
            if exe is None:
                return code
        results = [check_a(exe, args.fixture)]
        if args.skip_v1:
            say("check b SKIPPED: --skip-v1")
            say("check c SKIPPED: --skip-v1")
        else:
            results.append(check_b(exe, args.v1, args.fixture, work_dir, args.frames))
            results.append(check_c(exe, args.v1, args.fixture, work_dir, args.frames))
        if args.keep:
            say("save_cross_check: work directory %s" % work_dir)
        passed = sum(1 for ok in results if ok)
        say("save_cross_check: %d of %d checks passed" % (passed, len(results)))
        if args.skip_v1:
            say("save_cross_check: b and c were not run; they need the V1 binary and a GPU."
                " A game-written fixture still needs the Godot game (docs/save-cross-check.md)")
        return 0 if passed == len(results) else 1
    finally:
        if not args.keep:
            shutil.rmtree(work_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
