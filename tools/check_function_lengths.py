#!/usr/bin/env python3
"""Function-length guard: keeps individual functions short enough to hold in your head.

`check_file_sizes.py` bounds a file; this bounds what is inside one. A 480-line file of
40-line functions is fine; a 200-line file that is one function is not, and the file cap
alone cannot see the difference. Every .cpp/.hpp under src/, tests/ and tools/ is scanned
for function bodies over MAX_LINES.

    python tools/check_function_lengths.py          # check, exit 1 on a violation
    python tools/check_function_lengths.py --list   # list the longest functions and exit 0

`cmake --build --preset debug --target funcsize` runs the first form, and CI runs it as well.

How a function is found, without a C++ parser: comments and string literals are blanked,
then every `{` is checked. The header is the text back to the nearest `;`, `{` or `}`; a
header that ends in `)` (allowing cv-qualifiers and ref-qualifiers after it), contains a
`(` and contains no `=`, no control/type keyword and no lambda capture is a function
signature, and the matching `}` gives the body length. A signature the heuristic misses
is a function it does not police, which is the safe direction for a gate.
"""

import argparse
import os
import re
import sys

MAX_LINES = 350
WARN_LINES = 320
ROOTS = ("src", "tests", "tools")
EXTS = (".cpp", ".hpp")

# Functions already over the cap when the gate was added, keyed "<basename>::<name>" to a
# signature substring, each allowed a little headroom over its measured size. Shrink one
# and its entry can go; grow it past the limit and the gate fails. Everything else must
# fit under MAX_LINES.
GRANDFATHERED = {
    "chunk_world.cpp::process_completed_chunks": 475,
    "chunk_generator.cpp::generate_chunk": 425,
    "body_pose_frame.cpp::crowd_frame": 400,
    "mesh_manager_rebuild.cpp::rebuild_rendering_server_mesh": 370,
    "schematic_report.cpp::main(": 370,
    "settings_menu_frame.cpp::build_scrolling_page": 365,
    "scene_chunks.cpp::build_chunks": 365,
}

# A header containing one of these is not a function signature: control flow, a type
# declaration, a statement or a template head (template lines are stripped first).
NOT_A_FUNCTION = re.compile(
    r"(^|[^A-Za-z0-9_:])(if|for|while|switch|catch|else|do|try|case|return|sizeof|alignof|"
    r"namespace|class|struct|enum|union|typedef|using|requires|co_await|co_yield|"
    r"co_return|new|delete)\b"
)
# The signature's tail after the parameter list closes: `)`, `) const`, `) noexcept`,
# `) const override`, `) &`, and friends.
SIG_TAIL = re.compile(
    r"\)\s*(const\s*)?(noexcept\s*)?(override\s*)?(final\s*)?(volatile\s*)?(&&?|\s*)$"
)
# A lambda's capture list ends in `](`; a function signature's attributes end in `]]`
# followed by a type, never a bare `](`.
LAMBDA = re.compile(r"\]\s*\(")
TEMPLATE_HEAD = re.compile(r"template\s*<[^;{}]*>")


def strip_comments_and_strings(text):
    """Blank out // and /* */ comments and string/char literals, keeping newlines."""
    out = []
    i = 0
    n = len(text)
    state = None  # None, 'line', 'block', 'str', 'chr'
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state is None:
            if c == "/" and nxt == "/":
                state = "line"
                out.append("  ")
                i += 2
                continue
            if c == "/" and nxt == "*":
                state = "block"
                out.append("  ")
                i += 2
                continue
            if c == '"':
                state = "str"
                out.append(" ")
                i += 1
                continue
            if c == "'":
                state = "chr"
                out.append(" ")
                i += 1
                continue
            out.append(c)
            i += 1
            continue
        if state == "line":
            if c == "\n":
                state = None
                out.append("\n")
            else:
                out.append(" ")
            i += 1
            continue
        if state == "block":
            if c == "*" and nxt == "/":
                state = None
                out.append("  ")
                i += 2
                continue
            out.append("\n" if c == "\n" else " ")
            i += 1
            continue
        # string or char literal: honour backslash escapes, end on the quote
        if c == "\\":
            out.append("  " if nxt != "\n" else "\n")
            i += 2
            continue
        if (state == "str" and c == '"') or (state == "chr" and c == "'"):
            state = None
        out.append("\n" if c == "\n" else " ")
        i += 1
    return "".join(out)


def is_function_header(header):
    """Whether the text before a `{` reads as a function signature."""
    paren = header.find("(")
    if paren == -1 or ")" not in header[paren:]:
        return False
    # Everything before the parameter list is the declarator's head: an `=` there is an
    # initialiser or a lambda capture (a default argument's `=` sits inside the parens
    # and is fine), and a control/type keyword there is what rules the brace out.
    head = header[:paren]
    if "=" in head or LAMBDA.search(head) or NOT_A_FUNCTION.search(head):
        return False
    # `template <...>` heads precede the signature; drop them before judging the tail.
    header = TEMPLATE_HEAD.sub(" ", header)
    return SIG_TAIL.search(header) is not None


def function_bodies(clean):
    """(start_offset, end_offset, signature) for each detected function body."""
    # Walk the text once. `boundary` is the index just past the last ; { } seen, which is
    # where the next statement's or declaration's header begins.
    results = []
    boundary = 0
    i = 0
    n = len(clean)
    line_of = [0] * (n + 1)
    # Line numbers for reporting, built lazily per hit instead of a full table.
    while i < n:
        ch = clean[i]
        if ch == ";" or ch == "{" or ch == "}":
            if ch == "{":
                header = clean[boundary:i]
                if is_function_header(header):
                    # The matching close: count braces from here on the cleaned text.
                    depth = 1
                    j = i + 1
                    while j < n and depth > 0:
                        if clean[j] == "{":
                            depth += 1
                        elif clean[j] == "}":
                            depth -= 1
                        j += 1
                    if depth == 0:
                        sig = " ".join(header.split())
                        results.append((boundary, j, sig))
            boundary = i + 1
        i += 1
    return results


def line_number(text, offset):
    return text.count("\n", 0, offset) + 1


def collect(root_dir):
    found = []
    for root in ROOTS:
        base = os.path.join(root_dir, root)
        if not os.path.isdir(base):
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = [d for d in dirnames if d not in (".git", "build", "gen", "bin")]
            for name in filenames:
                if not name.endswith(EXTS):
                    continue
                full = os.path.join(dirpath, name)
                try:
                    with open(full, "r", encoding="utf-8", errors="replace") as handle:
                        text = handle.read()
                except OSError as exc:  # pragma: no cover
                    print(f"warning: cannot read {full}: {exc}", file=sys.stderr)
                    continue
                rel = os.path.relpath(full, root_dir)
                clean = strip_comments_and_strings(text)
                for start, end, sig in function_bodies(clean):
                    # Body length in lines: the signature's first line through the line
                    # holding the matching close brace.
                    count = clean.count("\n", start, end) + 1
                    found.append((count, rel, line_number(clean, start), sig))
    found.sort(key=lambda item: item[0], reverse=True)
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true",
                        help="print the longest functions and exit 0")
    parser.add_argument("--limit", type=int, default=25, help="rows to print with --list")
    parser.add_argument("--max", type=int, default=MAX_LINES,
                        help="body-length cap in lines (default %(default)s)")
    args = parser.parse_args()

    root_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    functions = collect(root_dir)

    if args.list:
        print(f"{len(functions)} functions; cap is {args.max} body lines")
        for count, rel, start, sig in functions[: args.limit]:
            flag = "OVER" if count > args.max else "    "
            print(f"  {flag} {count:5d}  {rel}:{start}  {sig[-110:]}")
        return 0

    over = []
    for count, rel, start, sig in functions:
        if count <= args.max:
            continue
        base = os.path.basename(rel)
        limit = next((limit for key, limit in GRANDFATHERED.items()
                      if key.split("::")[0] == base and key.split("::")[1] in sig), 0)
        if count > limit:
            over.append((count, rel, start, sig))
    warn = [f for f in functions if args.max - (args.max - WARN_LINES) < f[0] <= args.max]

    for count, rel, start, sig in warn:
        print(f"warning: {rel}:{start} is {count} lines (cap {args.max}, "
              f"{args.max - count} left)")

    if not over:
        print(f"function sizes OK: {len(functions)} functions, none above {args.max} lines")
        return 0

    print(f"function size check FAILED: {len(over)} function(s) above {args.max} lines",
          file=sys.stderr)
    for count, rel, start, sig in over:
        print(f"  {count:5d}  {rel}:{start}  {sig[-110:]}", file=sys.stderr)
    print("\nSplit the function along its steps (see docs/archive/file_size_plan.md).",
          file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
