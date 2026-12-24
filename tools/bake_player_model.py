"""Bake `assets/models/player.glb` into V1's own table: `src/render/player_model.hpp`.

V1 has no glTF reader, and the player's body is the one model the game owns that is not an OBJ.
This tool reads the file once, at build time, and writes the six parts the model is made of --
name, node pivot and the box around each mesh -- into a header `src/client/player/vk_player_body.cpp`
draws from. A model change means running this again; nothing is parsed at run time.

What the file is, measured from `player.glb` itself: an engine-neutral glTF binary, a 12-byte
header then a JSON chunk then a BIN chunk. Six nodes, one mesh each, in this order:

    index  node    translation (units)   POSITION accessor min .. max (units)
    0      leg     -2, 12, 1.5           -2,-12,-2  ..  2,0,2
    1      leg      2, 12, 1.5           -2,-12,-2  ..  2,0,2
    2      torso    0, 18, 0             -4,-6,-0.5 ..  4,6,3.5
    3      arm     -5.5, 24, 1.5         -1.5,-12,-2 .. 1.5,0,2
    4      arm      5.5, 24, 1.5         -1.5,-12,-2 .. 1.5,0,2
    5      head     0, 24, 1.5           -4,0,-4   ..   4,8,4

There are no skins, no animations and no images: the model is six boxes, and the game colours
them from the body's skin palette rather than a texture. The glb's own units are 17.78 to the block
in the game, not Blockbench's 16: `Main.tscn` draws `Player/PlayerModel` at a 0.05625 scale, which
is 16/0.9 -- a glb unit is 0.05625 blocks -- so the 32 units the file is tall are 1.8 blocks, the
vanilla player's height. The tool writes every number in blocks at that scale.

Run it from the repository root:

    py -3 tools/bake_player_model.py

It is idempotent: the same file in writes the same bytes out.
"""

import json
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "assets", "models", "player.glb")
TARGET = os.path.join(ROOT, "src", "render", "player_model.hpp")

# The game's own scale, not Blockbench's 16: `Main.tscn` draws the model at 0.05625 blocks a glb
# unit (`godot_bindings/player_controller_body.cpp`), so a block is 1 / 0.05625 = 17.7778 units.
# At 16 the body came out 2.0 blocks tall and every joint sat 0.15 too high for its 1.62 eye.
UNITS_PER_BLOCK = 16.0 / 0.9
# The limb each index is, by the node order the file writes. The names repeat ("leg" twice), which
# is why the order is the identity and not the name.
LIMBS = ("left leg", "right leg", "torso", "left arm", "right arm", "head")


def number(value):
    """One float as C++ source: six decimals at most, trimmed, always with a point."""
    if abs(value) < 1e-9:
        value = 0.0
    text = f"{value:.6f}".rstrip("0").rstrip(".")
    if "." not in text:
        text += ".0"
    return text + "f"


def read_glb(path):
    """The JSON chunk of a glTF binary, after checking the magic and the version."""
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < 20:
        raise ValueError(f"{path}: shorter than a glb header and its first chunk")
    magic, version, length = struct.unpack("<III", data[:12])
    if magic != 0x46546C67:
        raise ValueError(f"{path}: not a glb (magic {magic:#x})")
    if version != 2:
        raise ValueError(f"{path}: glTF version {version}, this tool reads 2")
    if length != len(data):
        raise ValueError(f"{path}: header says {length} bytes, the file is {len(data)}")
    chunk_length, chunk_type = struct.unpack("<II", data[12:20])
    if chunk_type != 0x4E4F534A:
        raise ValueError(f"{path}: first chunk is not JSON ({chunk_type:#x})")
    return json.loads(data[20:20 + chunk_length].decode("utf-8"))


def parts_of(document):
    """One row a part: its name, its node's pivot and the box around its mesh, in blocks."""
    nodes = document.get("nodes", [])
    meshes = document.get("meshes", [])
    accessors = document.get("accessors", [])
    if len(nodes) != len(LIMBS):
        raise ValueError(f"expected {len(LIMBS)} nodes, the file has {len(nodes)}")
    rows = []
    for index, node in enumerate(nodes):
        mesh_index = node.get("mesh")
        if mesh_index is None:
            raise ValueError(f"node {index} ({node.get('name')}) holds no mesh")
        primitive = meshes[mesh_index]["primitives"][0]
        position = accessors[primitive["attributes"]["POSITION"]]
        low = position.get("min")
        high = position.get("max")
        if low is None or high is None or len(low) != 3 or len(high) != 3:
            raise ValueError(f"node {index} ({node.get('name')}) has no bounds")
        pivot = node.get("translation", [0.0, 0.0, 0.0])
        rows.append({
            "name": node.get("name", ""),
            "pivot": [float(v) / UNITS_PER_BLOCK for v in pivot],
            "min": [float(v) / UNITS_PER_BLOCK for v in low],
            "max": [float(v) / UNITS_PER_BLOCK for v in high],
            "accessor": primitive["attributes"]["POSITION"],
            "units_min": low,
            "units_max": high,
            "units_pivot": pivot,
        })
    return rows


def write_header(rows):
    """The header, byte for byte. Nothing here depends on the clock or on a path's spelling."""
    height = max(row["pivot"][1] + row["max"][1] for row in rows)
    floor = min(row["pivot"][1] + row["min"][1] for row in rows)
    lines = []
    lines.append("#ifndef FARLANDS_RENDER_PLAYER_MODEL_HPP")
    lines.append("#define FARLANDS_RENDER_PLAYER_MODEL_HPP")
    lines.append("")
    lines.append("// GENERATED FILE -- do not edit.")
    lines.append("//")
    lines.append("// Written by `py -3 tools/bake_player_model.py` from `assets/models/player.glb`. Run")
    lines.append("// that tool again after the model changes; a hand edit here is lost on the next run.")
    lines.append("//")
    lines.append("// What the file holds, in the file's own units and in blocks: six nodes, one box each,")
    lines.append(f"// {UNITS_PER_BLOCK:.2f} units to the block, so the body is {height - floor:.1f} blocks tall")
    lines.append(f"// ({height:.1f} at the head's top, {floor:.1f} at the feet). There are no skins, no animations")
    lines.append("// and no images in the glb: the game colours these boxes from the body's skin palette, so")
    lines.append("// a part's own colour is not in this table.")
    lines.append("//")
    lines.append("// The index is the node order, which is how a limb is named (the names repeat):")
    for index, limb in enumerate(LIMBS):
        row = rows[index]
        low = ", ".join(f"{v:g}" for v in row["units_min"])
        high = ", ".join(f"{v:g}" for v in row["units_max"])
        pivot = ", ".join(f"{v:g}" for v in row["units_pivot"])
        lines.append(f"//   {index}  {limb:<9} node '{row['name']}' pivot ({pivot}) units,")
        lines.append(f"//      POSITION accessor {row['accessor']}: ({low}) .. ({high}) units")
    lines.append("")
    lines.append("namespace VoxelEngine {")
    lines.append("namespace player_model {")
    lines.append("")
    lines.append("inline constexpr float kUnitsPerBlock = "
                 f"{UNITS_PER_BLOCK:.4f}f;")
    lines.append(f"inline constexpr int kPartCount = {len(rows)};")
    lines.append(f"inline constexpr float kHeightBlocks = {number(height - floor)};")
    lines.append("")
    lines.append("// One part of the body, in blocks and in body-local space: the node's pivot, and the")
    lines.append("// box around the mesh as the file's accessor declares it, relative to that pivot.")
    lines.append("struct Part {")
    lines.append("    const char* name;")
    lines.append("    float pivot[3];")
    lines.append("    float min[3];")
    lines.append("    float max[3];")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr Part kParts[kPartCount] = {")
    for row in rows:
        name = row["name"].replace('"', '')
        pivot = ", ".join(number(v) for v in row["pivot"])
        low = ", ".join(number(v) for v in row["min"])
        high = ", ".join(number(v) for v in row["max"])
        lines.append(f'    {{"{name}", {{{pivot}}}, {{{low}}}, {{{high}}}}},')
    lines.append("};")
    lines.append("")
    lines.append("// The centre of a part's box, in the same space: pivot + (min + max) / 2.")
    lines.append("[[nodiscard]] inline float centre(int part, int axis) {")
    lines.append("    const Part& p = kParts[part];")
    lines.append("    return p.pivot[axis] + 0.5f * (p.min[axis] + p.max[axis]);")
    lines.append("}")
    lines.append("")
    lines.append("// Half the box's size on one axis: (max - min) / 2.")
    lines.append("[[nodiscard]] inline float half(int part, int axis) {")
    lines.append("    const Part& p = kParts[part];")
    lines.append("    return 0.5f * (p.max[axis] - p.min[axis]);")
    lines.append("}")
    lines.append("")
    lines.append("} // namespace player_model")
    lines.append("} // namespace VoxelEngine")
    lines.append("")
    lines.append("#endif // FARLANDS_RENDER_PLAYER_MODEL_HPP")
    lines.append("")
    return "\n".join(lines), height, floor


def main():
    try:
        document = read_glb(SOURCE)
        rows = parts_of(document)
    except (OSError, ValueError) as error:
        print(f"bake_player_model: {error}", file=sys.stderr)
        return 1
    text, height, floor = write_header(rows)
    for index, row in enumerate(rows):
        pivot = ", ".join(f"{v:g}" for v in row["pivot"])
        low = ", ".join(f"{v:g}" for v in row["min"])
        high = ", ".join(f"{v:g}" for v in row["max"])
        print(f"player_model: {index} {row['name']:<6} ({LIMBS[index]}) pivot ({pivot}) "
              f"box ({low}) .. ({high}) blocks")
    os.makedirs(os.path.dirname(TARGET), exist_ok=True)
    with open(TARGET, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)
    print(f"player_model: wrote {os.path.relpath(TARGET, ROOT)} -- {len(rows)} parts, "
          f"{height - floor:.3f} blocks tall ({floor:.1f}..{height:.1f}), "
          f"{len(text.splitlines())} lines")
    return 0


if __name__ == "__main__":
    sys.exit(main())
