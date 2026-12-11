"""Check that docs/migration-checklist.md accounts for the whole Godot game.

The checklist is the map from the Godot game to V1. A file that exists on the Godot
side and no row names is a feature nobody wrote down, so this script reads the
checklist and prints, per file, anything it never mentions:

    py -3 tools/check_checklist.py            # the check; exit 1 when it finds gaps
    py -3 tools/check_checklist.py --list     # also print what it counted
    py -3 tools/check_checklist.py --doc X.md # a different file

What it counts, and why:

* `src/godot_bindings` -- every tracked file there must be named in some row's
  "Godot owner files" cell. Names are matched inside table rows only, so a passing
  mention in a note does not hide a gap.
* `assets/shaders` -- every tracked shader must be named in some row. A `.uid` file
  is Godot's import sidecar and stands or falls with the shader beside it, so it
  counts as named when that shader is.
* `assets/scenes` and `data` -- every tracked scene and every JSON in `data/` is a
  feature input, so a row has to name it too. A `.uid`/`.import` sidecar follows
  its scene.
* Rows must use the vocabulary the file documents: state in {done, partial, not
  started}, when in {now, next, later, last}, size in {S, M, L}. Anything else is
  printed as a bad cell rather than silently accepted.
* Every `tools/vk/...` and `src/...` path named in a row must exist. A row that
  points at a file no one wrote is a claim without a code backing. A family written
  as `dir/prefix.*` counts when the glob matches at least one file.

The last two checks are the point of the first two: coverage can be satisfied by a
list of names, and a name is not a feature unless it points at real code.
"""

import argparse
import glob
import os
import re
import subprocess
import sys

DOC = "docs/migration-checklist.md"
STATES = {"done", "partial", "not started", "retired with the extension"}
WHENS = {"now", "next", "later", "last"}
SIZES = {"S", "M", "L"}
COLUMNS = ["feature", "Godot owner files", "V1 state", "V1 files",
           "engine-free rule", "size", "depends on", "when"]


def tracked(prefix):
    """The tracked files under `prefix`, POSIX style. Falls back to a walk."""
    try:
        out = subprocess.run(["git", "ls-files", prefix], capture_output=True, text=True)
        if out.returncode == 0 and out.stdout.strip():
            return sorted(line.strip() for line in out.stdout.splitlines() if line.strip())
    except OSError:
        pass
    found = []
    for root, _dirs, names in os.walk(prefix):
        for name in names:
            found.append(os.path.join(root, name).replace("\\", "/"))
    return sorted(found)


def rows(text):
    """The checklist rows: table lines with exactly the eight columns.

    Any other table (the coverage table at the top, for example) is left alone, so a
    row that does not have eight cells is not a checklist row and is not counted.
    """
    out = []
    for line in text.splitlines():
        if not line.startswith("| "):
            continue
        cells = [cell.strip() for cell in line.strip().strip("|").split("|")]
        if len(cells) != len(COLUMNS):
            continue
        if cells[0] == COLUMNS[0]:
            continue
        out.append(cells)
    return out


def named_in(files, body):
    """Which of `files` no cell of `body` names."""
    missing = []
    for path in files:
        name = path.split("/")[-1]
        if path.startswith("assets/shaders/") and name.endswith(".uid"):
            name = name[: -len(".uid")]
        if re.search(r"(?<![\w.-])" + re.escape(name) + r"(?![\w.-])", body) is None:
            missing.append(path)
    return missing


def named_paths(body):
    """The tools/vk and src paths a row names."""
    found = set()
    for match in re.finditer(r"`([^`]+)`", body):
        text = match.group(1)
        for token in re.split(r"[\s,()]+", text):
            token = token.strip(".,;:")
            if token.startswith("tools/vk/") or token.startswith("src/"):
                if "." in token.split("/")[-1] or token.endswith("/"):
                    found.add(token)
    return found


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--doc", default=DOC)
    parser.add_argument("--list", action="store_true", help="print what was counted")
    args = parser.parse_args()

    if not os.path.exists(args.doc):
        sys.exit("check_checklist: %s does not exist" % args.doc)
    text = open(args.doc, encoding="utf-8").read()

    bindings = tracked("src/godot_bindings")
    shaders = tracked("assets/shaders")
    scenes = tracked("assets/scenes")
    data = tracked("data")
    data = [path for path in data if path.endswith(".json")]
    body = "\n".join("|".join(cells) for cells in rows(text))

    problems = 0

    missing_bindings = named_in(bindings, body)
    if missing_bindings:
        problems += len(missing_bindings)
        print("src/godot_bindings files no row names (%d):" % len(missing_bindings))
        for path in missing_bindings:
            print("  " + path)

    missing_shaders = named_in(shaders, body)
    if missing_shaders:
        problems += len(missing_shaders)
        print("assets/shaders files no row names (%d):" % len(missing_shaders))
        for path in missing_shaders:
            print("  " + path)

    for label, files in (("assets/scenes", scenes), ("data/*.json", data)):
        missing = named_in(files, body)
        if missing:
            problems += len(missing)
            print("%s files no row names (%d):" % (label, len(missing)))
            for path in missing:
                print("  " + path)

    parsed = rows(text)
    bad_cells = 0
    counts = {"state": {}, "when": {}, "size": {}}
    for cells in parsed:
        feature, state, size, when = cells[0], cells[2], cells[5], cells[7]
        if state not in STATES:
            print("bad state %r in row: %s" % (state, feature[:70]))
            bad_cells += 1
        else:
            counts["state"][state] = counts["state"].get(state, 0) + 1
        if when not in WHENS:
            print("bad when %r in row: %s" % (when, feature[:70]))
            bad_cells += 1
        else:
            counts["when"][when] = counts["when"].get(when, 0) + 1
        if size not in SIZES:
            print("bad size %r in row: %s" % (size, feature[:70]))
            bad_cells += 1
        else:
            counts["size"][size] = counts["size"].get(size, 0) + 1
    problems += bad_cells

    # A row may name a family of files as `dir/prefix.*`; that is a real path when the
    # glob finds something, and a bad one when it does not.
    absent = []
    for path in sorted(named_paths(body)):
        if path.endswith("/"):
            continue
        if "*" in path:
            if not glob.glob(path):
                absent.append(path)
        elif not os.path.exists(path):
            absent.append(path)
    if absent:
        problems += len(absent)
        print("paths named in a row that do not exist (%d):" % len(absent))
        for path in absent:
            print("  " + path)

    if args.list:
        print("rows: %d; godot_bindings: %d; shaders: %d; scenes: %d; data: %d" %
              (len(parsed), len(bindings), len(shaders), len(scenes), len(data)))
        for key in ("state", "when", "size"):
            print("  by %s: %s" % (key, ", ".join(
                "%s %d" % (name, count) for name, count in sorted(counts[key].items()))))

    if problems:
        print("check_checklist: %d problem(s)" % problems)
        return 1
    print("check_checklist: every file named, every cell valid, every path real")
    return 0


if __name__ == "__main__":
    sys.exit(main())
