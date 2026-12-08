#!/usr/bin/env python3
"""Compare the two legs of the simulation parity check.

`bin/parity_sim` prints the hashes of a fixed world after N simulation ticks with
no engine in the process. `probes/probe_sim_parity.gd` prints the same lines from
inside the extension, where the same function runs with the engine loaded. If the
two agree line for line, nothing Godot-specific is hiding in the simulation.

Only lines that start with `[parity]` are compared: the binary also prints a
timing line, and a millisecond figure differs every run by design.

Usage:
    py -3 tools/check_parity.py --headless head.txt --extension ext.txt
    py -3 tools/check_parity.py --run bin/parity_sim --extension ext.txt

Exit status: 0 when the two agree, 1 when they differ.
"""

import argparse
import subprocess
import sys

PREFIX = "[parity]"


def read_lines(path):
    with open(path, encoding="utf-8", errors="replace") as handle:
        return [line.rstrip() for line in handle if line.startswith(PREFIX)]


def run_binary(command):
    """Runs the headless leg and returns its `[parity]` lines."""
    completed = subprocess.run(
        command, shell=isinstance(command, str), capture_output=True, text=True, check=False
    )
    if completed.returncode != 0:
        raise SystemExit(
            "check_parity: '%s' exited %d\n%s"
            % (command, completed.returncode, completed.stderr.strip())
        )
    return [line.rstrip() for line in completed.stdout.splitlines() if line.startswith(PREFIX)]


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

    for index in range(min(len(headless), len(extension))):
        if headless[index] != extension[index]:
            print("check_parity: line %d differs" % (index + 1))
            print("  headless  : %s" % headless[index])
            print("  extension : %s" % extension[index])
            return 1

    if len(headless) != len(extension):
        print(
            "check_parity: %d line(s) headless, %d in the extension"
            % (len(headless), len(extension))
        )
        return 1

    print("check_parity OK: %d line(s) identical" % len(headless))
    print("  %s" % headless[-1])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
