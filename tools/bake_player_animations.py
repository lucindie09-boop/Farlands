"""Bake `assets/animations/Idle.anim` and `Run.anim` into V1's own table header.

V1 has no Godot resource loader, so the two clips the player's body plays are read once, here,
and written as quaternion samples: `src/render/player_animations.hpp`. The bake repeats the
rules the game applies at load, in the same order:

  * retarget the clip's limb names onto the six body parts (`arm`, `arm_001`, `leg`, `leg_001`,
    `torso`; the head is never a channel of either clip),
  * `smooth_cycle(Run)`: one harmonic per limb track, so the cycle closes in value and slope,
  * measure each run limb's peak turn from rest and scale it to vanilla's full swing -- 1.4 rad
    of leg, 1.0 rad of arm -- which is `PlayerModel::prepare_run_clip`,
  * store `Idle` as a delta from the rest pose (`rest^-1 * key`), the way the game's blend adds
    it over the walk,
  * sample each at 32 phases, the same count the crowd's tables use.

The baked rest pose is the identity: `player.glb` carries no node rotations.

Run from the repository root:

    py -3 tools/bake_player_animations.py

It is idempotent: the same clips in write the same bytes out.
"""

import math
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = {
    "run": os.path.join(ROOT, "assets", "animations", "Run.anim"),
    "idle": os.path.join(ROOT, "assets", "animations", "Idle.anim"),
}
TARGET = os.path.join(ROOT, "src", "render", "player_animations.hpp")

SAMPLES = 32
PART_COUNT = 6
# The source clip's name -> V1's part index. The index is the FILE's node order
# (`bake_player_model.py`): the clip calls the first arm and leg `arm`/`leg` and the second pair
# `arm_001`/`leg_001`, so the un-suffixed track is node 3 (the arm) and node 0 (the leg) -- the
# pair the walk opposes. `arm` is the game's main hand, the one that holds a block.
PART_OF_TRACK = {
    "arm": 3,
    "arm_001": 4,
    "leg": 0,
    "leg_001": 1,
    "torso": 2,
}
PART_NAMES = ("left leg", "right leg", "torso", "left arm", "right arm", "head")
LEG_TARGET = 1.4  # radians, the game's full leg swing
ARM_TARGET = 1.0  # radians, the game's full arm swing

# Variant type ids, from `core/io/resource_format_binary.cpp`.
VARIANT_NIL = 1
VARIANT_BOOL = 2
VARIANT_INT = 3
VARIANT_FLOAT = 4
VARIANT_STRING = 5
VARIANT_VECTOR2 = 10
VARIANT_RECT2 = 11
VARIANT_VECTOR3 = 12
VARIANT_PLANE = 13
VARIANT_QUATERNION = 14
VARIANT_AABB = 15
VARIANT_BASIS = 16
VARIANT_TRANSFORM3D = 17
VARIANT_TRANSFORM2D = 18
VARIANT_COLOR = 20
VARIANT_NODE_PATH = 22
VARIANT_RID = 23
VARIANT_OBJECT = 24
VARIANT_INPUT_EVENT = 25
VARIANT_DICTIONARY = 26
VARIANT_ARRAY = 30
VARIANT_PACKED_BYTE_ARRAY = 31
VARIANT_PACKED_INT32_ARRAY = 32
VARIANT_PACKED_FLOAT32_ARRAY = 33
VARIANT_PACKED_STRING_ARRAY = 34
VARIANT_PACKED_VECTOR3_ARRAY = 35
VARIANT_PACKED_COLOR_ARRAY = 36
VARIANT_PACKED_VECTOR2_ARRAY = 37
VARIANT_INT64 = 40
VARIANT_DOUBLE = 41
VARIANT_STRING_NAME = 44
VARIANT_VECTOR2I = 45
VARIANT_RECT2I = 46
VARIANT_VECTOR3I = 47
VARIANT_PACKED_INT64_ARRAY = 48
VARIANT_PACKED_FLOAT64_ARRAY = 49
VARIANT_VECTOR4 = 50
VARIANT_VECTOR4I = 51
VARIANT_PROJECTION = 52
VARIANT_PACKED_VECTOR4_ARRAY = 53

OBJECT_EMPTY = 0
OBJECT_EXTERNAL_RESOURCE = 1
OBJECT_INTERNAL_RESOURCE = 2
OBJECT_EXTERNAL_RESOURCE_INDEX = 3


class Reader:
    """A little-endian cursor over the file's bytes."""

    def __init__(self, data, big_endian):
        self.data = data
        self.pos = 0
        self.order = ">" if big_endian else "<"

    def take(self, count):
        if self.pos + count > len(self.data):
            raise ValueError(f"read past the end at {self.pos} (+{count})")
        start = self.pos
        self.pos += count
        return self.data[start:self.pos]

    def u16(self):
        return struct.unpack(self.order + "H", self.take(2))[0]

    def u32(self):
        return struct.unpack(self.order + "I", self.take(4))[0]

    def i32(self):
        return struct.unpack(self.order + "i", self.take(4))[0]

    def u64(self):
        return struct.unpack(self.order + "Q", self.take(8))[0]

    def f32(self):
        return struct.unpack(self.order + "f", self.take(4))[0]

    def f64(self):
        return struct.unpack(self.order + "d", self.take(8))[0]

    def real(self, is_double):
        return self.f64() if is_double else self.f32()

    def string(self):
        length = self.u32()
        if length == 0:
            return ""
        raw = self.take(length)
        return raw.split(b"\0", 1)[0].decode("utf-8", "replace")

    def named(self, strings):
        """`_get_string`: a string-table index, or an inline string when the high bit is set."""
        ident = self.u32()
        if ident & 0x80000000:
            length = ident & 0x7FFFFFFF
            if length == 0:
                return ""
            return self.take(length).split(b"\0", 1)[0].decode("utf-8", "replace")
        if ident >= len(strings):
            raise ValueError(f"string index {ident} past the table ({len(strings)})")
        return strings[ident]


def read_variant(reader, strings, is_double):
    kind = reader.u32()
    if kind == VARIANT_NIL:
        return None
    if kind == VARIANT_BOOL:
        return reader.u32() != 0
    if kind == VARIANT_INT:
        return reader.i32()
    if kind == VARIANT_INT64:
        return struct.unpack(reader.order + "q", reader.take(8))[0]
    if kind == VARIANT_FLOAT:
        return reader.real(is_double)
    if kind == VARIANT_DOUBLE:
        return reader.f64()
    if kind in (VARIANT_STRING, VARIANT_STRING_NAME):
        return reader.string()
    if kind in (VARIANT_VECTOR2, VARIANT_RECT2):
        return tuple(reader.real(is_double) for _ in range(4 if kind == VARIANT_RECT2 else 2))
    if kind == VARIANT_VECTOR3:
        return tuple(reader.real(is_double) for _ in range(3))
    if kind in (VARIANT_PLANE, VARIANT_QUATERNION):
        return tuple(reader.real(is_double) for _ in range(4))
    if kind == VARIANT_COLOR:
        return tuple(reader.f32() for _ in range(4))
    if kind == VARIANT_NODE_PATH:
        names = reader.u16()
        subnames = reader.u16()
        subnames &= 0x7FFF
        parts = [reader.named(strings) for _ in range(names)]
        parts += [reader.named(strings) for _ in range(subnames)]
        # A NODE_PATH is only ever used as a track's node path in these clips.
        return parts[-1] if parts else ""
    if kind == VARIANT_DICTIONARY:
        count = reader.u32() & 0x7FFFFFFF
        out = {}
        for _ in range(count):
            key = read_variant(reader, strings, is_double)
            out[key] = read_variant(reader, strings, is_double)
        return out
    if kind == VARIANT_ARRAY:
        count = reader.u32() & 0x7FFFFFFF
        return [read_variant(reader, strings, is_double) for _ in range(count)]
    if kind == VARIANT_PACKED_BYTE_ARRAY:
        count = reader.u32()
        return list(reader.take(count))
    if kind == VARIANT_PACKED_INT32_ARRAY:
        count = reader.u32()
        return list(struct.unpack(reader.order + str(count) + "i", reader.take(count * 4)))
    if kind == VARIANT_PACKED_INT64_ARRAY:
        count = reader.u32()
        return list(struct.unpack(reader.order + str(count) + "q", reader.take(count * 8)))
    if kind == VARIANT_PACKED_FLOAT32_ARRAY:
        count = reader.u32()
        return list(struct.unpack(reader.order + str(count) + "f", reader.take(count * 4)))
    if kind == VARIANT_PACKED_FLOAT64_ARRAY:
        count = reader.u32()
        return list(struct.unpack(reader.order + str(count) + "d", reader.take(count * 8)))
    if kind == VARIANT_PACKED_STRING_ARRAY:
        count = reader.u32()
        return [reader.string() for _ in range(count)]
    if kind == VARIANT_PACKED_VECTOR3_ARRAY:
        count = reader.u32()
        return [tuple(reader.real(is_double) for _ in range(3)) for _ in range(count)]
    if kind == VARIANT_OBJECT:
        objtype = reader.u32()
        if objtype == OBJECT_EMPTY:
            return None
        if objtype == OBJECT_INTERNAL_RESOURCE:
            return ("internal", reader.u32())
        if objtype == OBJECT_EXTERNAL_RESOURCE_INDEX:
            return ("external", reader.u32())
        if objtype == OBJECT_EXTERNAL_RESOURCE:
            return (reader.string(), reader.string())
        raise ValueError(f"object subtype {objtype}")
    raise ValueError(f"variant type {kind} at {reader.pos - 4}")


def read_resource(path):
    with open(path, "rb") as handle:
        data = handle.read()
    reader = Reader(data, big_endian=False)
    if reader.take(4) != b"RSRC":
        raise ValueError(f"{path}: not an RSRC file")
    big_endian = reader.u32() != 0
    is_double = reader.u32() != 0
    reader = Reader(data, big_endian)
    reader.pos = 12
    major = reader.u32()
    reader.u32()  # minor
    file_format = reader.u32()
    kind = reader.string()
    reader.u64()  # import metadata offset
    flags = reader.u32()
    reader.u64()  # uid
    for _ in range(11):
        reader.u32()  # reserved fields
    strings = [reader.string() for _ in range(reader.u32())]
    for _ in range(reader.u32()):
        reader.string()  # external type
        reader.string()  # external path
        if flags & 2:
            reader.u64()
    internal = []
    for _ in range(reader.u32()):
        internal.append((reader.string(), reader.u64()))
    out = []
    for _, offset in internal:
        reader.pos = offset
        resource_type = reader.string()
        properties = {}
        for _ in range(reader.u32()):
            name = strings[reader.u32()]
            properties[name] = read_variant(reader, strings, is_double)
        out.append({"type": resource_type, "properties": properties})
    print(f"bake_animations: {os.path.basename(path)} engine {major}, format {file_format}, "
          f"type {kind}, {len(out)} resource(s)")
    return out[-1]["properties"]


def q_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def q_normalize(q):
    length = math.sqrt(sum(v * v for v in q))
    return tuple(v / length for v in q) if length > 0.0 else (0.0, 0.0, 0.0, 1.0)


def q_inverse(q):
    return (-q[0], -q[1], -q[2], q[3])


def q_angle_axis(q):
    q = q_normalize(q)
    w = max(-1.0, min(1.0, q[3]))
    angle = 2.0 * math.acos(w)
    s = math.sqrt(max(0.0, 1.0 - w * w))
    if s < 1e-9:
        return 0.0, (0.0, 1.0, 0.0)
    return angle, (q[0] / s, q[1] / s, q[2] / s)


def q_axis_angle(axis, angle):
    s = math.sin(angle * 0.5)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(angle * 0.5))


def q_dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def q_slerp(a, b, t):
    dot = q_dot(a, b)
    if dot < 0.0:
        b = tuple(-v for v in b)
        dot = -dot
    if dot > 0.9995:
        return q_normalize(tuple(a[i] + (b[i] - a[i]) * t for i in range(4)))
    theta = math.acos(max(-1.0, min(1.0, dot)))
    sin_theta = math.sin(theta)
    wa = math.sin((1.0 - t) * theta) / sin_theta
    wb = math.sin(t * theta) / sin_theta
    return q_normalize(tuple(a[i] * wa + b[i] * wb for i in range(4)))


def track_of(properties, index):
    prefix = f"tracks/{index}/"
    return {k[len(prefix):]: v for k, v in properties.items() if k.startswith(prefix)}


def tracks_of(properties):
    count = 0
    while f"tracks/{count}/type" in properties:
        count += 1
    rows = []
    for index in range(count):
        track = track_of(properties, index)
        if track.get("type") != "rotation_3d":
            continue
        name = str(track.get("path", "")).split("/")[-1]
        part = PART_OF_TRACK.get(name)
        if part is None:
            print(f"bake_animations: dropped track '{track.get('path')}' -- no body part")
            continue
        packed = track.get("keys", [])
        values = track.get("values")
        if values is None:
            # Godot's newer track storage packs a key as time, a constant 1.0, and the
            # quaternion's four components. The constant is the format's, not the pose's.
            if len(packed) % 6 != 0:
                raise ValueError(f"track '{name}': {len(packed)} packed floats, not 6 a key")
            times = [packed[i] for i in range(0, len(packed), 6)]
            values = []
            for i in range(0, len(packed), 6):
                if abs(packed[i + 1] - 1.0) > 1e-4:
                    raise ValueError(f"track '{name}': packed key at {i} has no 1.0 marker")
                values.extend(packed[i + 2:i + 6])
        else:
            times = packed
        if len(values) != len(times) * 4:
            raise ValueError(f"track '{name}': {len(times)} keys but {len(values)} values")
        samples = []
        for i, at in enumerate(times):
            samples.append((float(at), q_normalize(tuple(values[i * 4:i * 4 + 4]))))
        rows.append({"part": part, "name": name, "times": [t for t, _ in samples],
                     "values": [q for _, q in samples]})
    return rows


def add_rest_tracks(rows):
    """Every part a clip does not name holds the rest pose for the whole clip (identity)."""
    named = {row["part"] for row in rows}
    for part in range(PART_COUNT):
        if part in named or part == 5:
            continue
        rows.append({"part": part, "name": "rest", "times": [0.0],
                     "values": [(0.0, 0.0, 0.0, 1.0)]})
    return rows


def smooth_cycle(row, length):
    base = (0.0, 0.0, 0.0, 1.0)
    if len(row["times"]) < 4 or length <= 0.0:
        return
    # Two passes: the hinge is the axis of the BIGGEST turn, and only once it is known can a key
    # be signed against it. Picking the axis while still reading the keys signed every key before
    # the biggest one against a stale axis, which folded the first half of the swing back the
    # wrong way -- the leg then swung from -13 degrees to 80 instead of -80 to 80.
    biggest = 0.0
    axis = (0.0, 1.0, 0.0)
    for q in row["values"]:
        angle, this_axis = q_angle_axis(q)
        if angle > biggest:
            biggest = angle
            axis = this_axis
    if biggest <= 1e-4:
        return
    angles = []
    for q in row["values"]:
        angle, this_axis = q_angle_axis(q)
        angles.append(angle if sum(this_axis[i] * axis[i] for i in range(3)) >= 0.0 else -angle)
    mean = sum(angles) / len(angles)
    keys = len(row["times"])
    cosine = 0.0
    sine = 0.0
    for at, angle in zip(row["times"], angles):
        phase = 2.0 * math.pi * at / length
        cosine += (angle - mean) * math.cos(phase)
        sine += (angle - mean) * math.sin(phase)
    cosine = 2.0 * cosine / keys
    sine = 2.0 * sine / keys
    fitted = []
    for at in row["times"]:
        phase = 2.0 * math.pi * at / length
        value = mean + cosine * math.cos(phase) + sine * math.sin(phase)
        fitted.append(q_mul(base, q_axis_angle(axis, value)))
    row["values"] = fitted


def scale_stride(row, target):
    peak = 0.0
    for q in row["values"]:
        angle, _ = q_angle_axis(q)
        peak = max(peak, angle)
    if peak <= 0.001:
        return
    scale = target / peak
    row["values"] = [
        q_axis_angle(q_angle_axis(q)[1], q_angle_axis(q)[0] * scale) for q in row["values"]
    ]


def sample(row, phase, length):
    times = row["times"]
    values = row["values"]
    if len(values) == 1 or length <= 0.0:
        return values[0]
    at = (phase % 1.0) * length
    index = 0
    for i in range(len(times)):
        if times[i] <= at:
            index = i
        else:
            break
    next_index = (index + 1) % len(times)
    t0 = times[index]
    t1 = times[next_index]
    if next_index == 0:
        t1 += length
    span = t1 - t0
    frac = 0.0 if span <= 0.0 else (at - t0) / span
    return q_slerp(values[index], values[next_index], frac)


def bake_clip(path, smooth):
    properties = read_resource(path)
    length = float(properties.get("length", 1.0))
    rows = add_rest_tracks(tracks_of(properties))
    if smooth:
        for row in rows:
            smooth_cycle(row, length)
    for row in rows:
        if smooth:
            part = row["part"]
            target = (LEG_TARGET if part in (0, 1) else
                      ARM_TARGET if part in (3, 4) else 0.0)
            if target > 0.0:
                scale_stride(row, target)
    parts = [row for row in rows if row["part"] in (0, 1, 2, 3, 4)]
    samples = [[(0.0, 0.0, 0.0, 1.0) for _ in range(SAMPLES)] for _ in range(PART_COUNT)]
    for row in parts:
        for s in range(SAMPLES):
            samples[row["part"]][s] = sample(row, s / SAMPLES, length)
    print(f"bake_animations: {os.path.basename(path)}: {length:.4f} s, "
          f"{len(parts)} animated part(s), {SAMPLES} samples")
    for row in sorted(parts, key=lambda r: r["part"]):
        peak = max(q_angle_axis(q)[0] for q in row["values"])
        print(f"  part {row['part']} ({PART_NAMES[row['part']]}): {peak * 180.0 / math.pi:.1f} deg")
    return length, samples


def number(value):
    if abs(value) < 1e-9:
        value = 0.0
    text = f"{value:.6f}".rstrip("0").rstrip(".")
    if "." not in text:
        text += ".0"
    return text + "f"


def write_header(run_length, idle_length, run, idle):
    lines = []
    lines.append("#ifndef FARLANDS_RENDER_PLAYER_ANIMATIONS_HPP")
    lines.append("#define FARLANDS_RENDER_PLAYER_ANIMATIONS_HPP")
    lines.append("")
    lines.append("// GENERATED FILE -- do not edit.")
    lines.append("//")
    lines.append("// Written by `py -3 tools/bake_player_animations.py` from `assets/animations/Run.anim`")
    lines.append("// and `Idle.anim`. The run is the game's full swing (1.4 rad of leg, 1.0 of arm, its")
    lines.append("// loop closed with one harmonic); the idle is a DELTA from the rest pose, so the body")
    lines.append("// adds it over the walk. The rest pose itself is the identity: `player.glb` has none.")
    lines.append("//")
    lines.append("// Every sample is a quaternion (x, y, z, w) for one part, at `1 / kSamples` of the")
    lines.append("// clip. The part order is `render/player_model.hpp`'s: left leg, right leg, torso,")
    lines.append("// left arm, right arm, head. The head has no track in either clip.")
    lines.append("")
    lines.append("namespace VoxelEngine {")
    lines.append("namespace player_anim {")
    lines.append("")
    lines.append(f"inline constexpr int kSamples = {SAMPLES};")
    lines.append(f"inline constexpr int kPartCount = {PART_COUNT};")
    lines.append(f"inline constexpr float kRunLength = {number(run_length)[:-1]};")
    lines.append(f"inline constexpr float kIdleLength = {number(idle_length)[:-1]};")
    lines.append("")
    lines.append("struct Sample { float x, y, z, w; };")
    lines.append("")
    lines.append("// One part's turn at each phase: `kRun[part][step]`, the phase at `step / kSamples`.")
    lines.append("inline constexpr Sample kRun[kPartCount][kSamples] = {")
    for part in range(PART_COUNT):
        values = ", ".join(
            "{" + ", ".join(number(v) for v in q) + "}" for q in run[part])
        lines.append(f"    // {PART_NAMES[part]}")
        lines.append(f"    {{{values}}},")
    lines.append("};")
    lines.append("")
    lines.append("// The idle as `rest^-1 * key`: what the game's `AnimationNodeAdd2` adds over the walk.")
    lines.append("inline constexpr Sample kIdleDelta[kPartCount][kSamples] = {")
    for part in range(PART_COUNT):
        values = ", ".join(
            "{" + ", ".join(number(v) for v in q) + "}" for q in idle[part])
        lines.append(f"    // {PART_NAMES[part]}")
        lines.append(f"    {{{values}}},")
    lines.append("};")
    lines.append("")
    lines.append("} // namespace player_anim")
    lines.append("} // namespace VoxelEngine")
    lines.append("")
    lines.append("#endif // FARLANDS_RENDER_PLAYER_ANIMATIONS_HPP")
    lines.append("")
    return "\n".join(lines)


def main():
    try:
        run_length, run = bake_clip(SOURCES["run"], smooth=True)
        idle_length, idle = bake_clip(SOURCES["idle"], smooth=False)
    except (OSError, ValueError) as error:
        print(f"bake_animations: {error}", file=sys.stderr)
        return 1
    text = write_header(run_length, idle_length, run, idle)
    os.makedirs(os.path.dirname(TARGET), exist_ok=True)
    with open(TARGET, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)
    print(f"bake_animations: wrote {os.path.relpath(TARGET, ROOT)} -- {len(text.splitlines())} lines")
    return 0


if __name__ == "__main__":
    sys.exit(main())
