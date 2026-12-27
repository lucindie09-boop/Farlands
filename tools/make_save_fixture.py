#!/usr/bin/env python3
"""Write the V1-format save fixture `tools/save_cross_check.py` runs on.

This fixture is V1-WRITTEN IN FORMAT, NOT BY THE GAME. Its bytes are the ones
`ChunkWorld::save_world_metadata`, `serialize_edit_map` and `serialize_inventory`
write (src/world/chunk_world_persistence.cpp, src/core/edit_map.cpp,
src/core/inventory.cpp), and V1 opens it as a save: `--user <dir>` finds
`chunks/world.meta`, generates the same ground from its seed, and loads the edits.
A world the Godot game wrote is the other direction, and only a machine with the
game can supply that one (docs/archive/save-cross-check.md).

    python tools/make_save_fixture.py                     # tools/fixtures/v1_save
    python tools/make_save_fixture.py --out /tmp/world    # anywhere

The output is byte-identical on every run, so `git diff` of the fixture is a real
change and never a timestamp.

The edits it plants (chunk 32 wide, so world cell = chunk * 32 + local):

    chunk 0 0 0   local (10,20,12) = stone      world (10, 20, 12)
                  local (11,20,12) = air         world (11, 20, 12)   a broken cell
                  local (12,20,12) = stone      world (12, 20, 12)
    chunk 1 0 0   local (0,21,0)   = stone      world (32, 21, 0)
                  local (0,21,1)   = air         world (32, 21, 1)

Block ids are positional in data/block_definitions.json: 0 is air and 1 is stone.
Ids the build does not register make the game refuse the whole edit file, so these
two are the safe pair to plant.
"""

import argparse
import os
import struct
import sys
import zlib

CHUNK_WIDTH = 32
EDIT_COORD_BITS = 5  # a v1 edit map: 2-byte coordinates, 5 bits a axis

# (chunk_x, chunk_y, chunk_z) -> [(local_x, local_y, local_z, block_id), ...]
EDITS = {
    (0, 0, 0): [(10, 20, 12, 1), (11, 20, 12, 0), (12, 20, 12, 1)],
    (1, 0, 0): [(0, 21, 0, 1), (0, 21, 1, 0)],
}

# The world's terrain: the seed the game's own data files default to, and the same
# sea level, so V1 generates recognisable ground rather than a wall of stone.
SEED = 12345


def put_u32(out, value):
    out += struct.pack("<I", value & 0xFFFFFFFF)


def put_f32(out, value):
    out += struct.pack("<f", value)


def world_meta():
    """[magic][meta version 3][seed][sea_level][bedrock][reserved f32 x2]
    [subsurface][temp][humidity][biome_size][chunk format 3], 48 bytes."""
    out = bytearray()
    put_u32(out, 0x574F524C)   # "WORL"
    put_u32(out, 3)            # metadata version
    put_u32(out, SEED)
    put_f32(out, 200.0)        # sea level
    put_u32(out, 0)            # bedrock height
    put_f32(out, 0.0)          # reserved (removed cave tuning)
    put_f32(out, 0.0)          # reserved (removed cave tuning)
    put_u32(out, 3)            # subsurface cover depth
    put_f32(out, 1.0)          # climate temperature scale
    put_f32(out, 1.0)          # climate humidity scale
    put_f32(out, 1.0)          # biome size
    put_u32(out, 3)            # chunk save format version
    assert len(out) == 48, len(out)
    return bytes(out)


def pack_coord(x, y, z):
    mask = (1 << EDIT_COORD_BITS) - 1
    return (x & mask) | ((y & mask) << EDIT_COORD_BITS) | ((z & mask) << (2 * EDIT_COORD_BITS))


def edit_file(entries):
    """[version 1][count][crc32 of the body][(coord u16, block u16) x count].

    The body is written in key order, which is the order the map iterates for a small
    map; the reader does not depend on it (the digest sorts), but a fixture that is
    stable byte for byte is easier to read in a diff.
    """
    ordered = sorted(entries, key=lambda e: pack_coord(e[0], e[1], e[2]))
    body = bytearray()
    for local_x, local_y, local_z, block_id in ordered:
        body += struct.pack("<HH", pack_coord(local_x, local_y, local_z), block_id)
    out = bytearray()
    put_u32(out, 1)                                    # edit-map version
    put_u32(out, len(ordered))
    put_u32(out, zlib.crc32(bytes(body)) & 0xFFFFFFFF)  # IEEE crc32 of the body
    out += body
    return bytes(out)


def inventory_file():
    """INVE v2: [magic][version][9 hotbar slots][27 bag slots][selected][crc32].

    A hotbar the game recognises (stone in slot 0, a stack of 64) and one bag slot, so
    the dump shows the player's things rather than an empty file.
    """
    out = bytearray()
    put_u32(out, 0x494E5645)  # "INVE"
    put_u32(out, 2)           # inventory version
    hotbar = [(1, 64)] + [(0, 0)] * 8
    bag = [(1, 12)] + [(0, 0)] * 26
    for block_id, count in hotbar + bag:
        put_u32(out, block_id)
        put_u32(out, count)
    put_u32(out, 2)           # selected slot
    put_u32(out, zlib.crc32(bytes(out)) & 0xFFFFFFFF)
    return bytes(out)


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as handle:
        handle.write(data)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", default=os.path.join("tools", "fixtures", "v1_save"),
                        help="directory to write (default tools/fixtures/v1_save)")
    parser.add_argument("--force", action="store_true",
                        help="overwrite an existing fixture (it is deterministic, so this"
                             " only matters for a directory this script did not write)")
    args = parser.parse_args(argv[1:])

    chunks = os.path.join(args.out, "chunks")
    if os.path.exists(chunks) and not args.force:
        print("make_save_fixture: %s already exists (use --force to rewrite)" % chunks,
              file=sys.stderr)
        return 1

    write(os.path.join(chunks, "world.meta"), world_meta())
    write(os.path.join(chunks, "inventory.bin"), inventory_file())
    for (cx, cy, cz), entries in sorted(EDITS.items()):
        write(os.path.join(chunks, "chunk_%d_%d_%d.edit" % (cx, cy, cz)), edit_file(entries))

    print("make_save_fixture: wrote V1-format fixture to %s (seed %d, %d chunk files, %d edits)"
          % (args.out, SEED, len(EDITS), sum(len(e) for e in EDITS.values())))
    print("make_save_fixture: V1-format, not game-written; a game-written world is needed"
          " for the other direction (docs/archive/save-cross-check.md)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
