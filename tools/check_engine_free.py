#!/usr/bin/env python3
"""Keep the directories that build without the engine free of the engine.

`src/ui`, `src/fluids`, `src/pathfinding`, `src/schematic`, `src/worldgen` and
`src/lighting` are the tree's engine-free cores: the test binary, the fuzz
harnesses and the tools compile them with no Godot in the link.  A `godot::` name
or a `godot_cpp` include in one of them does not fail where it is written -- the
extension build has the engine anyway, and MSVC resolves the include -- but it
fails the Linux fuzz and coverage legs, which are the only place those builds
run, and the failure is a missing symbol in a link nobody runs locally.

That is the same class as `check_portability.py`: green on this machine, a build
break in CI.  Both exist so the mistake is caught by a script instead of by
remembering.

Five files still reach the engine.  They are named below rather than their
directories being skipped, so a third cannot appear quietly and so cleaning one
is a one-line deletion here: the two worldgen JSON loaders read
`godot::Dictionary`, and the light propagator logs through the engine's own
`print_string`.

Usage:
    python tools/check_engine_free.py            # or: scons enginefree
    python tools/check_engine_free.py --selftest
"""

import os
import re
import sys

# The directories the fuzz harnesses and the test binary build without Godot.
DIRS = [
    "src/ui",
    "src/fluids",
    "src/pathfinding",
    "src/schematic",
    "src/worldgen",
    "src/lighting",
]
EXTS = (".cpp", ".hpp")

# The residue, file by file: what still reaches the engine and why.  Deleting a
# line is the last step of cleaning that file, and the gate then holds it.
ALLOWED = {
    "src/worldgen/biome_config.cpp": "reads data/biomes.json through godot::Dictionary",
    "src/worldgen/biome_config.hpp": "the loader's signature names godot:: types",
    "src/worldgen/vegetation_config.cpp": "reads data/vegetation.json through godot::Dictionary",
    "src/worldgen/vegetation_config.hpp": "the loader's signature names godot:: types",
    "src/lighting/light_propagator.cpp": "logs through the engine's print_string",
}

GODOT_INCLUDE = re.compile(r'#\s*include\s*[<"]godot_cpp/')
GODOT_NAME = re.compile(r"\bgodot::")
USING_GODOT = re.compile(r"\busing\s+namespace\s+godot\b")
# A `godot::` inside a string is text the program prints, not a type it names.
STRING_LITERAL = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'')


def strip_comments(line, in_block):
    """Blank out comments and string literals, keeping the line's length."""
    out = []
    i = 0
    while i < len(line):
        if in_block:
            end = line.find("*/", i)
            if end < 0:
                return "".join(out) + " " * (len(line) - i), True
            out.append(" " * (end + 2 - i))
            i = end + 2
            in_block = False
            continue
        two = line[i:i + 2]
        if two == "//":
            break
        if two == "/*":
            in_block = True
            i += 2
            continue
        if line[i] in "\"'":
            quote = line[i]
            out.append(quote)
            i += 1
            while i < len(line):
                if line[i] == "\\":
                    out.append(line[i:i + 2])
                    i += 2
                    continue
                out.append(line[i])
                if line[i] == quote:
                    i += 1
                    break
                i += 1
            continue
        out.append(line[i])
        i += 1
    return "".join(out), in_block


def scan_text(text):
    """Yield (line_no, message) for every engine reference in one file's source."""
    findings = []
    in_block_comment = False
    for number, raw in enumerate(text.splitlines(), 1):
        code, in_block_comment = strip_comments(raw, in_block_comment)
        # The include is read from the line as written, because a quoted include
        # path is inside the string literal the next test drops.
        if GODOT_INCLUDE.search(code):
            findings.append((number, "includes the engine (godot_cpp header)"))
            continue
        bare = STRING_LITERAL.sub("", code)
        if GODOT_NAME.search(bare):
            findings.append((number, "names a godot:: type"))
        elif USING_GODOT.search(bare):
            findings.append((number, "imports the whole godot namespace"))
    return findings


def sources():
    for directory in DIRS:
        for dirpath, dirnames, filenames in os.walk(directory):
            dirnames[:] = sorted(d for d in dirnames if d not in (".git", "build"))
            for name in sorted(filenames):
                if name.endswith(EXTS):
                    yield os.path.join(dirpath, name).replace(os.sep, "/")


def main(argv):
    if "--selftest" in argv:
        return selftest()
    total = 0
    for path in sources():
        if path in ALLOWED:
            continue
        with open(path, encoding="utf-8-sig", errors="replace") as handle:
            text = handle.read()
        findings = scan_text(text)
        if findings:
            total += len(findings)
            print(path)
            for number, message in findings:
                print("  %s:%d: %s" % (path, number, message))
    if total:
        print("engine-free: %d finding(s); the fuzz and test legs link no engine" % total)
        return 1
    print("engine-free OK (%d directories, %d allowed file(s))" % (len(DIRS), len(ALLOWED)))
    return 0


def selftest():
    """A reaching copy, a citing copy and the namespace-adopting form."""
    bad = (
        "#include <godot_cpp/variant/string.hpp>\n"
        "\n"
        "godot::String name() { return godot::String(); }\n"
    )
    citing = (
        "// Engine-free on purpose: `godot::JSON` is the engine's own reader, and\n"
        "// the loader that uses it lives in worldgen/biome_config.cpp.\n"
        "\n"
        'std::string name() { return "godot::String"; }\n'
    )
    adopting = "using namespace godot;\n"
    bad_hits = scan_text(bad)
    citing_hits = scan_text(citing)
    adopt_hits = scan_text(adopting)
    wanted = ["includes the engine", "names a godot:: type"]
    flat = " | ".join(message for _, message in bad_hits)
    missing = [w for w in wanted if w not in flat]
    if missing or citing_hits or len(adopt_hits) != 1:
        print("selftest FAILED: missing %s, unexpected %s" % (missing, citing_hits))
        return 1
    print("selftest OK: %d finding(s) in the reaching copy, %d in the adopting one, 0 in the citing one"
          % (len(bad_hits), len(adopt_hits)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
