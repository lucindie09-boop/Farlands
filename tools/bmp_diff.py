"""Compare two frames from V1's `--shot`, pixel by pixel.

`--shot a.bmp --shot-alt b.bmp` writes the same frame twice from one process: once
culled, once with the test removed, at the same camera and the same world, so the only
difference between the files is which surfaces the cull let through. This reads both and
says how many pixels moved and roughly where -- the mechanical answer to "is culling
hiding geometry".

Comparing two *runs* does not work: the streamed world differs between them (3,657
surfaces against 5,006 in one such pair), and a 0.12% difference that looked like a
culling bug was one chunk of terrain present in one run and not the other.

Exit status is 0 when the files compared (whatever the difference), 1 when they could not
be read or do not agree on size.
"""
import struct
import sys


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


def main(argv):
    if len(argv) != 3:
        print("usage: bmp_diff.py <culled.bmp> <unculled.bmp>", file=sys.stderr)
        return 1
    try:
        compare(argv[1], argv[2])
    except (OSError, ValueError, struct.error) as error:
        print("bmp_diff: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
