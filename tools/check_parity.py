#!/usr/bin/env python3
"""Compare the two legs of the headless parity check.

`bin/parity_sim` prints hashes of a fixed world after N simulation ticks, and the lines of
the three phases beyond the simulation -- the streaming ring, the player and the item drops
-- with no engine in the process. `probes/probe_sim_parity.gd` prints the same lines from
inside the extension, where the same functions run with the engine loaded. If the two agree
line for line, nothing Godot-specific is hiding in any of them.

Only lines that start with `[parity]` are compared. What that leaves out, and why:

  * `[parity-time]` -- the binary's own timing line. A millisecond figure differs every run
    by design, and a comparison that included it could never pass twice.
  * `[parity-registry]` -- how THIS process numbers its blocks. The extension's controller
    has loaded `data/block_definitions.json`, so its ids are not the binary's, and that is
    expected: every compared hash is over block NAMES for exactly this reason. The line is
    printed so a reader can see which numbering produced the hashes they are reading.

Each compared line belongs to one phase, named after the word that follows `[parity]`:
`stream` (the streaming disc and its rim), `player` (the walk), `items` (the drops),
`tick=` and `final` (the simulation itself). A mismatch is reported with its phase so the
part that disagrees is named rather than counted.

Usage:
    py -3 tools/check_parity.py --headless head.txt --extension ext.txt
    py -3 tools/check_parity.py --run "bin/parity_sim.exe --ticks 100" --extension ext.txt

Exit status: 0 when the two agree, 1 when they differ.
"""

import argparse
import collections
import os
import shlex
import subprocess
import sys

PREFIX = "[parity]"
# Printed by the binary and compared by nothing, with the reason a reader needs.
EXCLUDED = [
    ("[parity-time]", "a timing line: it differs every run by design"),
    (
        "[parity-registry]",
        "this process's block numbering: the extension loads its ids from a file, and "
        "the compared hashes are over block names",
    ),
]


def phase_of(line):
    """The phase a `[parity]` line belongs to."""
    rest = line[len(PREFIX) :].strip()
    word = rest.split("=", 1)[0].split(" ", 1)[0]
    return "simulation" if word in ("tick", "final") else word


def read_lines(path):
    with open(path, encoding="utf-8", errors="replace") as handle:
        return [line.rstrip() for line in handle if line.startswith(PREFIX)]


def run_binary(command):
    """Runs the headless leg and returns its `[parity]` lines.

    Split into arguments and run without a shell: a shell would read `bin/parity_sim` as a
    switch on Windows, where it is a path this script is meant to be handed.
    """
    argv = shlex.split(command) if isinstance(command, str) else list(command)
    if not argv:
        raise SystemExit("check_parity: --run needs a command")
    # Windows does not find a bare relative `bin/parity_sim` (no `.exe`, and a forward slash
    # is not resolved the way a shell resolves it), so the program is made absolute first.
    program = argv[0]
    if not os.path.exists(program) and os.path.exists(program + ".exe"):
        program += ".exe"
    if os.path.exists(program):
        argv[0] = os.path.abspath(program)
    try:
        completed = subprocess.run(argv, capture_output=True, text=True, check=False)
    except FileNotFoundError:
        raise SystemExit("check_parity: cannot run '%s'" % argv[0])
    if completed.returncode != 0:
        raise SystemExit(
            "check_parity: '%s' exited %d\n%s"
            % (command, completed.returncode, completed.stderr.strip())
        )
    return [line.rstrip() for line in completed.stdout.splitlines() if line.startswith(PREFIX)]


def count_by_phase(lines):
    counts = collections.Counter()
    for line in lines:
        counts[phase_of(line)] += 1
    return counts


def report_phases(headless, extension):
    head_counts = count_by_phase(headless)
    ext_counts = count_by_phase(extension)
    for phase in sorted(set(head_counts) | set(ext_counts)):
        head = head_counts.get(phase, 0)
        ext = ext_counts.get(phase, 0)
        note = "" if head == ext else "   <-- counts differ"
        print("  %-11s %3d line(s)%s" % (phase, head, note))


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", help="file holding bin/parity_sim's output")
    parser.add_argument(
        "--run", help="a command to run for the headless leg instead of a file (quoted)"
    )
    parser.add_argument("--extension", required=True, help="file holding the probe's output")
    args = parser.parse_args(argv)

    if args.headless and args.run:
        parser.error("give --headless or --run, not both")
    if not args.headless and not args.run:
        parser.error("one of --headless or --run is required")

    headless = read_lines(args.headless) if args.headless else run_binary(args.run)
    extension = read_lines(args.extension)

    if not headless:
        print("check_parity: no [parity] lines in the headless leg")
        return 1
    if not extension:
        print("check_parity: no [parity] lines in the extension leg")
        return 1

    diffs = [
        index
        for index in range(min(len(headless), len(extension)))
        if headless[index] != extension[index]
    ]

    if diffs or len(headless) != len(extension):
        print(
            "check_parity: %d line(s) headless, %d in the extension, %d differ"
            % (len(headless), len(extension), len(diffs))
        )
        report_phases(headless, extension)
        for index in diffs[:5]:
            print("  line %d (%s) differs" % (index + 1, phase_of(headless[index])))
            print("    headless  : %s" % headless[index])
            print("    extension : %s" % extension[index])
        if not diffs and len(headless) != len(extension):
            longer, name = (
                (headless, "headless") if len(headless) > len(extension) else (extension, "extension")
            )
            index = min(len(headless), len(extension))
            print("  first line with no twin (%s, line %d): %s" % (name, index + 1, longer[index]))
        return 1

    print("check_parity OK: %d line(s) identical across both legs" % len(headless))
    report_phases(headless, extension)
    for prefix, why in EXCLUDED:
        print("  not compared: %-17s %s" % (prefix, why))
    print("  %s" % headless[-1])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
