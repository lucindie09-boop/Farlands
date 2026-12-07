#include "godot_bindings/clip_retarget.hpp"

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

using namespace godot;

namespace {

// Godot's TAU. A local constant rather than `Math_TAU`, because only the two trigonometric series
// below use it and a reader should not have to know which header the engine keeps it in.
constexpr double kTau = 6.283185307179586476925286766559;
// A turn this small is not a hinge: `smooth_cycle` needs an AXIS, and a track whose biggest turn
// away from its rest pose is a fraction of a milliradian has no orientation worth fitting a cosine
// to. The same bound the script used (`biggest <= 0.0001`).
constexpr double kMinTurn = 0.0001;

// One track, moved: same keys, same times, new path, and -- for a position track -- rewritten from
// the destination node's own rest position. Both kinds are carried through `frame`, which is the
// turnaround between the two rigs' axes.
//
// File-local: `retarget` is the only caller, and a second linker-visible copy of a track copier is
// how two translation units come to disagree about the rules inside it.
void copy_track(const Ref<Animation>& source, int32_t t, const Ref<Animation>& out,
                const NodePath& to, const Node3D* node, double unit_scale, const Quaternion& frame,
                Animation::TrackType kind) {
    const int32_t index = out->add_track(kind);
    out->track_set_path(index, to);
    out->track_set_interpolation_type(index, source->track_get_interpolation_type(t));
    out->track_set_interpolation_loop_wrap(index, source->track_get_interpolation_loop_wrap(t));
    out->track_set_enabled(index, source->track_is_enabled(t));
    const int32_t keys = source->track_get_key_count(t);
    if (keys <= 0) {
        return;
    }
    const Quaternion frame_inverse = frame.inverse();
    // The source's own displacement from its first key, which is the part of a position track that
    // is about the animation rather than about the rig.
    const Variant origin = source->track_get_key_value(t, 0);
    for (int32_t k = 0; k < keys; ++k) {
        const Variant value = source->track_get_key_value(t, k);
        Variant moved;
        if (kind == Animation::TYPE_POSITION_3D) {
            const Vector3 delta = static_cast<Vector3>(value) - static_cast<Vector3>(origin);
            // `xform`, not `frame * delta`: godot-cpp's Quaternion has no vector operator, and
            // Godot's own `Quaternion * Vector3` IS xform (rotate the vector by this turn).
            moved = node->get_position() + frame.xform(delta * static_cast<real_t>(unit_scale));
        } else {
            // Conjugation, not composition: the rest pose (identity) has to stay the rest pose, and
            // only the axis of the turn moves with the frame.
            moved = frame * static_cast<Quaternion>(value) * frame_inverse;
        }
        out->track_insert_key(index, source->track_get_key_time(t, k), moved);
    }
}

} // namespace

void ClipRetarget::_bind_methods() {
    ClassDB::bind_static_method(
        "ClipRetarget",
        D_METHOD("retarget", "clip", "mapping", "body", "unit_scale", "frame",
                 "rotation_owned_by_code"),
        &ClipRetarget::retarget, DEFVAL(Quaternion()), DEFVAL(PackedStringArray()));
    ClassDB::bind_static_method(
        "ClipRetarget", D_METHOD("scale_stride", "clip", "rest", "factor", "gains"),
        &ClipRetarget::scale_stride, DEFVAL(Dictionary()));
    ClassDB::bind_static_method(
        "ClipRetarget", D_METHOD("smooth_cycle", "clip", "rest", "harmonics"),
        &ClipRetarget::smooth_cycle, DEFVAL(1));
    ClassDB::bind_static_method("ClipRetarget", D_METHOD("unresolved", "clip", "body"),
                                &ClipRetarget::unresolved);
}

Ref<Animation> ClipRetarget::retarget(const Ref<Animation>& clip, const Dictionary& mapping,
                                      Node* body, double unit_scale, const Quaternion& frame,
                                      const PackedStringArray& rotation_owned_by_code) {
    Ref<Animation> out = Ref<Animation>(memnew(Animation));
    // The script would fault on either; a missing clip is a caller bug, and an empty animation is
    // the answer that cannot cascade into one.
    if (clip.is_null() || body == nullptr) {
        return out;
    }
    // `resource_name` is Resource's `name` on the C++ side; length, step and loop mode are
    // Animation's own, and all four come from the source unchanged.
    out->set_name(clip->get_name());
    out->set_length(clip->get_length());
    out->set_step(clip->get_step());
    out->set_loop_mode(clip->get_loop_mode());

    const String body_name = body->get_name();
    const int32_t count = clip->get_track_count();
    int32_t kept = 0;
    for (int32_t t = 0; t < count; ++t) {
        const String from = String(clip->track_get_path(t));
        if (!mapping.has(from)) {
            UtilityFunctions::print(String("clip_retarget: dropped track '") + from +
                                    "' -- no limb in " + body_name + " is named that");
            continue;
        }
        const NodePath to = static_cast<NodePath>(mapping[from]);
        Node3D* node = Object::cast_to<Node3D>(body->get_node_or_null(to));
        if (node == nullptr) {
            UtilityFunctions::print(String("clip_retarget: dropped track '") + from + "' -- " +
                                    body_name + " has no node '" + String(to) + "'");
            continue;
        }
        const Animation::TrackType kind = clip->track_get_type(t);
        if (kind == Animation::TYPE_ROTATION_3D && rotation_owned_by_code.has(String(to))) {
            UtilityFunctions::print(String("clip_retarget: dropped track '") + String(to) +
                                    "' rotation -- the code drives it");
            continue;
        }
        if (kind != Animation::TYPE_ROTATION_3D && kind != Animation::TYPE_POSITION_3D) {
            UtilityFunctions::print(String("clip_retarget: dropped track '") + from +
                                    "' -- track type " + String::num_int64(kind) +
                                    " is not a transform");
            continue;
        }
        copy_track(clip, t, out, to, node, unit_scale, frame, kind);
        ++kept;
    }
    String summary = String("clip_retarget: ") + String(clip->get_name()) + " -> " + body_name +
                     ", " + String::num_int64(kept) + " of " + String::num_int64(count) +
                     " track(s) kept";
    // `Quaternion()` is the identity here (godot-cpp has no `Quaternion.IDENTITY`), and the frame is
    // only worth naming in the line when it actually turned the clip.
    if (!frame.is_equal_approx(Quaternion())) {
        const String frame_text = Variant(frame);
        summary += String(", turned through ") + frame_text;
    }
    UtilityFunctions::print(summary);
    return out;
}

void ClipRetarget::scale_stride(const Ref<Animation>& clip, const Dictionary& rest, double factor,
                                const Dictionary& gains) {
    if (clip.is_null()) {
        return;
    }
    // Nothing to do, and the caller's own "has this changed" question: a batch that asked for 1.0
    // with no per-part gains must not walk every key of every clip to multiply them by one.
    if (Math::is_equal_approx(factor, 1.0) && gains.is_empty()) {
        return;
    }
    const int32_t count = clip->get_track_count();
    for (int32_t t = 0; t < count; ++t) {
        if (clip->track_get_type(t) != Animation::TYPE_ROTATION_3D) {
            continue;
        }
        const String path = String(clip->track_get_path(t));
        if (!rest.has(path)) {
            continue;
        }
        const double part_scale = factor * static_cast<double>(gains.get(path, 1.0));
        if (Math::is_equal_approx(part_scale, 1.0)) {
            continue;
        }
        const Quaternion base = static_cast<Quaternion>(rest[path]);
        const Quaternion inverse = base.inverse();
        const int32_t keys = clip->track_get_key_count(t);
        for (int32_t k = 0; k < keys; ++k) {
            const Quaternion key = static_cast<Quaternion>(clip->track_get_key_value(t, k));
            clip->track_set_key_value(
                t, k,
                base * Quaternion().slerp(inverse * key, static_cast<real_t>(part_scale)));
        }
    }
}

void ClipRetarget::smooth_cycle(const Ref<Animation>& clip, const Dictionary& rest,
                               int64_t harmonics) {
    if (clip.is_null()) {
        return;
    }
    const double length = clip->get_length();
    if (length <= 0.0) {
        return;
    }
    // A negative count is no harmonics, not an enormous allocation.
    const int64_t fitted = harmonics > 0 ? harmonics : 0;
    const int32_t count = clip->get_track_count();
    for (int32_t t = 0; t < count; ++t) {
        if (clip->track_get_type(t) != Animation::TYPE_ROTATION_3D) {
            continue;
        }
        const String path = String(clip->track_get_path(t));
        if (!rest.has(path)) {
            continue;
        }
        const int32_t keys = clip->track_get_key_count(t);
        if (keys < 4) {
            continue;
        }
        const Quaternion base = static_cast<Quaternion>(rest[path]);
        // The one axis every key of this track turns about, taken from its biggest turn: a walk
        // cycle is a single hinge, and the fit needs to be a scalar one.
        Vector3 axis;
        double biggest = 0.0;
        for (int32_t k = 0; k < keys; ++k) {
            const Quaternion relative =
                base.inverse() * static_cast<Quaternion>(clip->track_get_key_value(t, k));
            if (relative.get_angle() > biggest) {
                biggest = relative.get_angle();
                axis = relative.get_axis();
            }
        }
        if (biggest <= kMinTurn || axis.length_squared() <= 0.0) {
            continue;
        }
        std::vector<double> times(static_cast<std::size_t>(keys));
        std::vector<double> angles(static_cast<std::size_t>(keys));
        double mean = 0.0;
        for (int32_t k = 0; k < keys; ++k) {
            const std::size_t slot = static_cast<std::size_t>(k);
            times[slot] = clip->track_get_key_time(t, k);
            const Quaternion relative =
                base.inverse() * static_cast<Quaternion>(clip->track_get_key_value(t, k));
            const double angle = relative.get_angle();
            // Signed against the track's own hinge, so one limb does not average its own swing away.
            angles[slot] = relative.get_axis().dot(axis) >= 0.0 ? angle : -angle;
            mean += angles[slot];
        }
        mean /= static_cast<double>(keys);
        std::vector<double> cosines(static_cast<std::size_t>(fitted));
        std::vector<double> sines(static_cast<std::size_t>(fitted));
        for (int64_t h = 1; h <= fitted; ++h) {
            const std::size_t slot = static_cast<std::size_t>(h - 1);
            double cosine_sum = 0.0;
            double sine_sum = 0.0;
            for (int32_t k = 0; k < keys; ++k) {
                const std::size_t key = static_cast<std::size_t>(k);
                const double phase =
                    kTau * static_cast<double>(h) * times[key] / length;
                const double centred = angles[key] - mean;
                cosine_sum += centred * std::cos(phase);
                sine_sum += centred * std::sin(phase);
            }
            cosines[slot] = 2.0 * cosine_sum / static_cast<double>(keys);
            sines[slot] = 2.0 * sine_sum / static_cast<double>(keys);
        }
        for (int32_t k = 0; k < keys; ++k) {
            const std::size_t key = static_cast<std::size_t>(k);
            double value = mean;
            for (int64_t h = 1; h <= fitted; ++h) {
                const std::size_t slot = static_cast<std::size_t>(h - 1);
                const double phase = kTau * static_cast<double>(h) * times[key] / length;
                value += cosines[slot] * std::cos(phase) + sines[slot] * std::sin(phase);
            }
            clip->track_set_key_value(
                t, k, base * Quaternion(axis, static_cast<real_t>(value)));
        }
    }
}

PackedStringArray ClipRetarget::unresolved(const Ref<Animation>& clip, Node* body) {
    PackedStringArray missing;
    if (clip.is_null() || body == nullptr) {
        return missing;
    }
    // First-seen order over UNIQUE paths: a clip whose two tracks name one absent limb is one
    // missing limb, not two.
    std::vector<String> seen;
    const int32_t count = clip->get_track_count();
    for (int32_t t = 0; t < count; ++t) {
        const NodePath path = clip->track_get_path(t);
        const String text = String(path);
        if (std::find(seen.begin(), seen.end(), text) != seen.end()) {
            continue;
        }
        seen.push_back(text);
        if (body->get_node_or_null(path) == nullptr) {
            missing.push_back(text);
        }
    }
    return missing;
}
