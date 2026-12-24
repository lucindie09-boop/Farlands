#!/usr/bin/env python3
"""Run the headless v1_probes suite and compare each probe's stdout to its golden.

Every flag that runs a check and exits without opening the game is pinned here: the
probe's whole stdout is compared, normalised for the platform differences that are not
the check (line endings, path separators, the checkout's absolute path). A probe that
exits nonzero fails the suite whether or not its output matches -- the exit code is the
probe's own verdict.

    python tools/run_probe_suite.py            # check every probe against its golden
    python tools/run_probe_suite.py --update   # regenerate the goldens (after an intended change)
    python tools/run_probe_suite.py --probe mob-demo

Goldens live in tools/probe_golden/<slug>.txt. Regenerate them only when a change to a
probe's output is intended, and read the diff before committing it -- a golden that was
regenerated without looking is a test that was deleted.
"""

import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GOLDEN_DIR = os.path.join(ROOT, "tools", "probe_golden")
EXE = os.path.join(ROOT, "bin", "v1_probes.exe" if os.name == "nt" else "v1_probes")

# (slug, arguments after `v1_probes`). One entry per headless flag; the arguments are the
# ones a person would type, so a probe that needs a file uses a path inside the repo.
PROBES = [
    ("look-demo", ["--look-demo", "37,-12"]),
    ("skin-demo", ["--skin-demo"]),
    ("clips-demo", ["--clips-demo"]),
    ("seam-probe", ["--seam-probe"]),
    ("ui-rules-demo", ["--ui-rules-demo"]),
    ("brief41-demo", ["--brief41-demo"]),
    ("brief42-demo", ["--brief42-demo"]),
    ("brief43-demo", ["--brief43-demo"]),
    ("skin-tools-demo", ["--skin-tools-demo"]),
    ("liquid-lab-demo", ["--liquid-lab-demo"]),
    ("pose-tools-demo", ["--pose-tools-demo"]),
    ("dummy-demo", ["--dummy-demo"]),
    ("skin-maker-demo", ["--skin-maker-demo"]),
    ("liquid-lab-screen-demo", ["--liquid-lab-screen-demo"]),
    ("block-painter-demo", ["--block-painter-demo"]),
    ("ui-demo", ["--ui-demo"]),
    ("launcher-demo", ["--launcher-demo"]),
    ("settings-demo", ["--settings-demo"]),
    ("export-codes", ["--export-codes"]),
    ("shift-demo", ["--shift-demo"]),
    ("mob-demo", ["--mob-demo"]),
    # `--mob-loot-demo` is deliberately absent: it is the recorded open finding that a
    # pile at a body's feet is never taken (`vk_mob_loot_run.cpp`'s take gate wants the
    # errand's `loot_target_id`, which only the loot scan sets), so it exits 1 by design.
    # It stays a manual probe until the finding is fixed; pinning it here would pin a bug.
    ("mine-demo", ["--mine-demo", "stone,stone_pickaxe,120"]),
    ("kit-demo", ["--kit-demo", "torch"]),
    ("liquid-demo", ["--liquid-demo", "water"]),
    ("schematic", ["--schematic", "schematics/church.schematic"]),
    ("biome", ["--biome", "100,200"]),
    ("nearest-biome", ["--nearest-biome", "ocean"]),
    ("far-hole-demo", ["--far-hole-demo"]),
    # `--parity` is deliberately absent: its hashes fold raw float bits, so a golden made
    # on one platform cannot pin them on another. It is covered per-platform by
    # tests/test_parity.cpp and across legs by tools/check_parity.py.
]

TIMEOUT_SECONDS = 180


def normalise(text):
    # Line endings and path separators first: a Windows run prints `a\b`, a Linux run `a/b`,
    # and neither is the check. The checkout's absolute path is folded to <root> for the
    # same reason -- a golden must not name the machine that made it.
    text = text.replace("\r\n", "\n").replace("\\", "/")
    root_variants = {ROOT.replace("\\", "/"), os.path.abspath(ROOT).replace("\\", "/")}
    for variant in root_variants:
        text = text.replace(variant, "<root>")
    # A measured millisecond count is the one number a probe prints that is allowed to
    # differ every run; the digest beside it is the check.
    text = re.sub(r"\d+(?:\.\d+)? ms\b", "<ms>", text)
    # Floats print at whatever precision the probe chose, and a last-ulp difference
    # between libms shows up in the last digit. Rounding every literal to two decimals
    # keeps the check -- a drift that matters moves more than that -- while making the
    # golden portable across platforms.
    # Scientific notation is a tolerance figure (`projection*inverse within 1.19e-07`);
    # its exact ulp differs between compilers and libms, and the probe's exit code is
    # the verdict that the figure stays under its limit, so fold it whole.
    text = re.sub(r"-?\d+\.\d+[eE][+-]\d+", "<e>", text)
    text = re.sub(r"-?\d+\.\d+",
                  lambda m: f"{float(m.group(0)):.2f}", text)
    # mob-demo's closing hash is FNV over its own printed lines, so it inherits every
    # float above; the lines themselves are the check, the hash is their digest.
    text = re.sub(r"hash 0x[0-9a-f]+", "hash 0x<h>", text)
    lines = [line.rstrip() for line in text.split("\n")]
    while lines and lines[-1] == "":
        lines.pop()
    return "\n".join(lines) + "\n"


def run_probe(args):
    proc = subprocess.run([EXE] + args, cwd=ROOT, capture_output=True, text=True,
                          timeout=TIMEOUT_SECONDS)
    # stdout is the checked text; stderr carries timing and warnings, which are not the
    # check (a millisecond figure differs every run by design).
    return proc.returncode, normalise(proc.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--update", action="store_true",
                        help="write the goldens instead of checking them")
    parser.add_argument("--probe", action="append", default=[],
                        help="run only this slug (repeatable)")
    options = parser.parse_args()

    probes = PROBES
    if options.probe:
        wanted = set(options.probe)
        probes = [p for p in PROBES if p[0] in wanted]
        missing = wanted - {p[0] for p in probes}
        if missing:
            print("unknown probe(s): " + ", ".join(sorted(missing)), file=sys.stderr)
            return 2

    if not os.path.exists(EXE):
        print(f"missing {EXE} -- build it first (cmake --build --preset debug)", file=sys.stderr)
        return 2

    os.makedirs(GOLDEN_DIR, exist_ok=True)
    failures = []
    for slug, args in probes:
        golden_path = os.path.join(GOLDEN_DIR, slug + ".txt")
        try:
            code, output = run_probe(args)
        except subprocess.TimeoutExpired:
            print(f"FAIL {slug}: timed out after {TIMEOUT_SECONDS}s")
            failures.append(slug)
            continue
        if options.update:
            with open(golden_path, "w", encoding="utf-8", newline="\n") as handle:
                handle.write(output)
            print(f"wrote {os.path.relpath(golden_path, ROOT)} ({len(output.splitlines())} lines)")
            continue
        if code != 0:
            print(f"FAIL {slug}: exit {code}")
            failures.append(slug)
            continue
        if not os.path.exists(golden_path):
            print(f"FAIL {slug}: no golden at {os.path.relpath(golden_path, ROOT)} "
                  "(run with --update)")
            failures.append(slug)
            continue
        with open(golden_path, "r", encoding="utf-8", newline="") as handle:
            expected = handle.read()
        if output != expected:
            print(f"FAIL {slug}: output differs from its golden")
            failures.append(slug)
            continue
        print(f"PASS {slug}")

    if failures:
        print(f"\n{len(failures)} probe(s) failed: " + ", ".join(failures))
        return 1
    print(f"\n{len(probes)} probe(s) passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
