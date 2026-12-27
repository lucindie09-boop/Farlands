#!/usr/bin/env python3
"""Bake a Blockbench OBJ model into data/block_models.json.

The chunk mesher draws axis-aligned box faces and knows nothing about Wavefront
files, so this tool is the bridge: it reads an OBJ whose parts are either cubes
(eight vertices, six quad faces) or free quads (the campfire's flames), and writes
the geometry the mesher consumes -- per box, the six face UVs in the corner order
the mesher emits; per quad, four corners with their own UVs.

Coordinates come out in cell space: the OBJ's origin is the cell's centre on X/Z
and its floor on Y, so X and Z are shifted by +0.5. UVs are flipped on V: Wavefront
vt has its origin at the image's bottom-left while the PNG rows the GPU samples run
top-down, so the stored v is 1 - vt_v -- the same correction every OBJ loader makes.

    py tools/bake_block_model.py assets/models/Campfire_off.obj campfire campfire_off \
        assets/models/Campfire_on.obj campfire_lit campfire_on

writes data/block_models.json (merging into any entries already there) and prints
the block_definitions.json "model" keys to add. Run it again after re-exporting
the model; the file is generated, not hand-edited.
"""

import json
import math
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
MODELS_JSON = REPO / "data" / "block_models.json"

# FaceDirection order, the same one mesh_types.hpp declares and the mesher indexes
# by: Top, Bottom, Right, Left, Front, Back.
FACES = ["top", "bottom", "right", "left", "front", "back"]

# The four corners compute_aabb_face_corners emits per direction, in order, as
# fractions of the box: which side of the box each corner sits on per axis
# (0 = min, 1 = max). The mesher's kFaceUVs pairs with this order, so the baked
# UVs must be stored against it.
CORNER_SIDE = {
    "top":    [(0, 1, 0), (1, 1, 0), (1, 1, 1), (0, 1, 1)],
    "bottom": [(0, 0, 1), (1, 0, 1), (1, 0, 0), (0, 0, 0)],
    "right":  [(1, 0, 0), (1, 0, 1), (1, 1, 1), (1, 1, 0)],
    "left":   [(0, 0, 1), (0, 0, 0), (0, 1, 0), (0, 1, 1)],
    "front":  [(1, 0, 1), (0, 0, 1), (0, 1, 1), (1, 1, 1)],
    "back":   [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)],
}

EPS = 1e-4


def parse_obj(path):
    """Vertices, texcoords and (part name, corners) faces, in file order."""
    vertices = []
    texcoords = []
    parts = []
    current = None
    for raw in path.read_text().splitlines():
        tokens = raw.split()
        if not tokens:
            continue
        kind = tokens[0]
        if kind == "v" and len(tokens) >= 4:
            vertices.append(tuple(float(t) for t in tokens[1:4]))
        elif kind == "vt" and len(tokens) >= 3:
            texcoords.append((float(tokens[1]), float(tokens[2])))
        elif kind in ("o", "g"):
            current = {"name": tokens[1] if len(tokens) > 1 else "", "faces": []}
            parts.append(current)
        elif kind == "f" and current is not None:
            corners = []
            for token in tokens[1:]:
                fields = token.split("/")
                vi = int(fields[0])
                if vi < 0:
                    vi = len(vertices) + vi
                else:
                    vi -= 1
                ti = None
                if len(fields) > 1 and fields[1]:
                    ti = int(fields[1])
                    if ti < 0:
                        ti = len(texcoords) + ti
                    else:
                        ti -= 1
                corners.append((vi, ti))
            current["faces"].append(corners)
    return vertices, texcoords, parts


def cell_point(v):
    """OBJ position -> cell-local position: centred XZ shifted into [0,1]."""
    return (v[0] + 0.5, v[1], v[2] + 0.5)


def face_plane(corners, vertices):
    """The axis and side a quad lies on, or None for a non-axis-aligned face."""
    pts = [cell_point(vertices[vi]) for vi, _ in corners]
    for axis in range(3):
        values = [p[axis] for p in pts]
        if all(abs(v - values[0]) < EPS for v in values):
            return axis, values[0]
    return None


def bake_box(part, vertices, texcoords):
    """One cube part -> {min, max, uv[6][4][2]}, or None when it is not a cube."""
    used = sorted({vi for face in part["faces"] for vi, _ in face})
    pts = [cell_point(vertices[vi]) for vi in used]
    lo = [min(p[a] for p in pts) for a in range(3)]
    hi = [max(p[a] for p in pts) for a in range(3)]
    # A cube part is exactly six quads; anything else is not box geometry.
    if len(part["faces"]) != 6 or len(used) != 8:
        return None
    for axis in range(3):
        if hi[axis] - lo[axis] < EPS:
            return None

    # Index the part's faces by the direction they lie on.
    by_dir = {}
    for face in part["faces"]:
        plane = face_plane(face, vertices)
        if plane is None:
            return None
        axis, value = plane
        if abs(value - hi[axis]) < EPS:
            direction = {1: "top", 0: "right", 2: "front"}[axis]
        elif abs(value - lo[axis]) < EPS:
            direction = {1: "bottom", 0: "left", 2: "back"}[axis]
        else:
            return None
        if direction in by_dir:
            return None
        by_dir[direction] = face
    if len(by_dir) != 6:
        return None

    face_uvs = []
    for direction in FACES:
        face = by_dir[direction]
        # Canonical corner i sits at CORNER_SIDE[direction][i] of the box; find the
        # OBJ corner at that position and take its texcoord.
        ordered = []
        for corner_index, sides in enumerate(CORNER_SIDE[direction]):
            target = tuple(lo[a] + sides[a] * (hi[a] - lo[a]) for a in range(3))
            match = None
            for vi, ti in face:
                p = cell_point(vertices[vi])
                if all(abs(p[a] - target[a]) < 1e-3 for a in range(3)):
                    match = ti
                    break
            if match is None or match >= len(texcoords):
                return None
            ordered.append([texcoords[match][0], 1.0 - texcoords[match][1]])
        face_uvs.append(ordered)

    return {
        "min": [round(v, 6) for v in lo],
        "max": [round(v, 6) for v in hi],
        "uv": face_uvs,
    }


def bake_quad(face, vertices, texcoords):
    """A non-cube face -> {v: 4 positions, uv: 4 texcoords}, or None."""
    if len(face) != 4:
        return None
    positions = []
    uvs = []
    for vi, ti in face:
        positions.append([round(c, 6) for c in cell_point(vertices[vi])])
        if ti is None or ti >= len(texcoords):
            return None
        uvs.append([texcoords[ti][0], 1.0 - texcoords[ti][1]])
    return {"v": positions, "uv": uvs}


def bake_model(obj_path):
    vertices, texcoords, parts = parse_obj(obj_path)
    boxes = []
    quads = []
    for part in parts:
        box = bake_box(part, vertices, texcoords)
        if box is not None:
            boxes.append(box)
            continue
        for face in part["faces"]:
            quad = bake_quad(face, vertices, texcoords)
            if quad is not None:
                quads.append(quad)
    if not boxes and not quads:
        raise SystemExit(f"{obj_path}: no cube or quad geometry found")
    return {"boxes": boxes, "quads": quads}


def merge_models(path, entries):
    data = {}
    if path.exists():
        data = json.loads(path.read_text())
    data.update(entries)
    path.write_text(json.dumps(data, indent=1) + "\n")


def main(argv):
    if len(argv) < 4 or (len(argv) - 1) % 3 != 0:
        raise SystemExit(__doc__)
    entries = {}
    for i in range(1, len(argv), 3):
        obj_path = Path(argv[i])
        model_name, texture = argv[i + 1], argv[i + 2]
        geometry = bake_model(obj_path)
        entries[model_name] = {"texture": texture, **geometry}
        print(f"{model_name}: {len(geometry['boxes'])} boxes, "
              f"{len(geometry['quads'])} quads, texture {texture}")
    merge_models(MODELS_JSON, entries)
    print(f"wrote {MODELS_JSON.relative_to(REPO)}")


if __name__ == "__main__":
    main(sys.argv)
