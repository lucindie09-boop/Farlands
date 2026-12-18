"""Compare two frames from V1's `--shot`, pixel by pixel.

`--shot a.bmp --shot-alt b.bmp` writes the same frame twice from one process: once
culled, once with the test removed, at the same camera and the same world, so the only
difference between the files is which surfaces the cull let through. This reads both and
says how many pixels moved and roughly where -- the mechanical answer to "is culling
hiding geometry".

Comparing two *runs* does not work unless the frame is pinned: the streamed world
differs between them (3,657 surfaces against 5,006 in one such pair), and a 0.12%
difference that looked like a culling bug was one chunk of terrain present in one run
and not the other. With `--clock` pinned the picture is nearly repeatable -- a title
pair still moved 90 of 746,496 pixels (0.01%) with the sun and cloud sheet stepping on
the frame's own dt -- so a kept frame is a golden and the budget is explicit:

    py -3 tools/bmp_diff.py fresh.bmp golden.bmp               # report, always exit 0
    py -3 tools/bmp_diff.py --max-diff 200 fresh.bmp golden.bmp # exit 1 past the budget

`--self-test` proves the comparison, the threshold and the size check fire on synthetic
BMPs, with no V1 binary and no GPU (so CI runs it).

Exit status is 0 when the files compared (whatever the difference, unless `--max-diff`
says otherwise), 1 when they could not be read, do not agree on size, or moved more
pixels than `--max-diff` allows.
"""
import argparse
import contextlib
import io
import os
import struct
import sys
import tempfile


def read_bmp(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if data[:2] != b"BM":
        raise ValueError("%s is not a BMP" % path)
    offset = struct.unpack("<I", data[10:14])[0]
    width, height = struct.unpack("<ii", data[18:26])
    bpp = struct.unpack("<H", data[28:30])[0]
    if bpp != 32:
        raise ValueError("%s is %d bpp, expected 32" % (path, bpp))
    return width, abs(height), data[offset:]


def write_bmp(path, width, height, pixels):
    """Write a 32 bpp bottom-up BMP, the layout `read_bmp` reads and `--shot` writes."""
    body = bytes(pixels)
    file_header = struct.pack("<2sIHHI", b"BM", 54 + len(body), 0, 0, 54)
    info_header = struct.pack("<IiiHHIIiiII", 40, width, height, 1, 32, 0,
                              len(body), 0, 0, 0, 0)
    with open(path, "wb") as handle:
        handle.write(file_header + info_header + body)


def compare(first, second, quiet=False):
    w1, h1, p1 = read_bmp(first)
    w2, h2, p2 = read_bmp(second)
    if (w1, h1) != (w2, h2):
        raise ValueError("sizes differ: %dx%d vs %dx%d" % (w1, h1, w2, h2))
    if len(p1) != len(p2):
        raise ValueError("pixel counts differ: %d vs %d" % (len(p1), len(p2)))
    differing = 0
    max_delta = 0
    worst = None
    blocks = {}
    for i in range(0, len(p1), 4):
        delta = max(abs(p1[i] - p2[i]), abs(p1[i + 1] - p2[i + 1]),
                    abs(p1[i + 2] - p2[i + 2]))
        if not delta:
            continue
        differing += 1
        if delta > max_delta:
            max_delta = delta
            worst = ((i // 4) % w1, (i // 4) // w1)
        key = (((i // 4) % w1) // 64, ((i // 4) // w1) // 64)
        blocks[key] = blocks.get(key, 0) + 1
    total = w1 * h1
    if quiet:
        return differing
    print("%dx%d, %d pixels, %d differ (%.2f%%), max channel delta %d"
          % (w1, h1, total, differing, 100.0 * differing / total, max_delta))
    if worst is not None:
        print("worst pixel at x=%d y=%d delta=%d" % (worst[0], worst[1], max_delta))
    if blocks:
        densest = sorted(blocks.items(), key=lambda item: -item[1])[:8]
        print("densest 64x64 blocks: " + ", ".join(
            "(%d,%d):%d" % (bx, by, n) for (bx, by), n in densest))
    return differing


def run_diff(args):
    """Compare args.first and args.second; return the exit status."""
    try:
        differing = compare(args.first, args.second, quiet=args.quiet)
    except (OSError, ValueError, struct.error) as error:
        print("bmp_diff: %s" % error, file=sys.stderr)
        return 1
    if args.max_diff is not None and differing > args.max_diff:
        print("bmp_diff: %d pixels moved, more than --max-diff %d"
              % (differing, args.max_diff), file=sys.stderr)
        return 1
    return 0


def self_test():
    """Prove identical, one-pixel, threshold and size-mismatch paths, with no GPU."""
    def image(width, height):
        return bytearray(bytes((10, 20, 30, 255)) * (width * height))

    with tempfile.TemporaryDirectory(prefix="farlands-bmpdiff-") as work:
        same_a = os.path.join(work, "a.bmp")
        same_b = os.path.join(work, "b.bmp")
        write_bmp(same_a, 4, 4, image(4, 4))
        write_bmp(same_b, 4, 4, image(4, 4))
        if compare(same_a, same_b, quiet=True) != 0:
            print("bmp_diff selftest: identical frames reported a difference")
            return 1

        moved = image(4, 4)
        moved[(1 * 4 + 2) * 4 + 1] += 7          # (x=2, y=1), green channel, +7
        moved_b = os.path.join(work, "moved.bmp")
        write_bmp(moved_b, 4, 4, moved)
        capture = io.StringIO()
        with contextlib.redirect_stdout(capture):
            count = compare(same_a, moved_b)
        text = capture.getvalue()
        if count != 1 or "worst pixel at x=2 y=1 delta=7" not in text:
            print("bmp_diff selftest: one moved pixel reported %d:\n%s" % (count, text))
            return 1

        cases = [
            (["--max-diff", "0", same_a, moved_b], 1, "--max-diff 0 passed a moved pixel"),
            (["--max-diff", "1", same_a, moved_b], 0, "--max-diff 1 failed on one moved pixel"),
            (["--max-diff", "0", same_a, same_b], 0, "--max-diff 0 failed identical frames"),
        ]
        for extra, expected, message in cases:
            args = argparse.Namespace(first=extra[-2], second=extra[-1],
                                      max_diff=int(extra[1]), quiet=True)
            sink = io.StringIO()
            with contextlib.redirect_stdout(sink), contextlib.redirect_stderr(sink):
                status = run_diff(args)
            if status != expected:
                print("bmp_diff selftest: " + message)
                return 1

        small = os.path.join(work, "small.bmp")
        write_bmp(small, 2, 2, image(2, 2))
        args = argparse.Namespace(first=same_a, second=small, max_diff=None, quiet=True)
        sink = io.StringIO()
        with contextlib.redirect_stdout(sink), contextlib.redirect_stderr(sink):
            status = run_diff(args)
        if status == 0:
            print("bmp_diff selftest: mismatched sizes were accepted")
            return 1
    print("bmp_diff selftest OK: identical, moved-pixel, threshold and size paths fire")
    return 0


def main(argv):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("first", nargs="?")
    parser.add_argument("second", nargs="?")
    parser.add_argument("--max-diff", type=int, default=None, metavar="N",
                        help="exit 1 when more than N pixels differ")
    parser.add_argument("--quiet", action="store_true",
                        help="print nothing unless it fails")
    parser.add_argument("--self-test", action="store_true",
                        help="prove the comparison and --max-diff fire on synthetic BMPs")
    args = parser.parse_args(argv[1:])
    if args.self_test:
        return self_test()
    if not args.first or not args.second:
        parser.error("two BMP files are required (or --self-test)")
    if args.max_diff is not None and args.max_diff < 0:
        parser.error("--max-diff must be zero or more")
    return run_diff(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
