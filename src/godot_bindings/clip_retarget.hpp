#ifndef FARLANDS_GODOT_BINDINGS_CLIP_RETARGET_HPP
#define FARLANDS_GODOT_BINDINGS_CLIP_RETARGET_HPP

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/quaternion.hpp>

#include <cstdint>

// Re-homes one clip onto another rig, by name.
//
//     const Ref<Animation> clip = ClipRetarget::retarget(source, track_map, body, 16.0, frame,
//                                                       ["head"]);
//
// A clip is not portable as it stands. Its tracks name NODES, and two exporters of the same
// character disagree about those names -- this body's parts are `head`/`arm`/`arm2`/`leg`/`leg2`,
// while the pack its clips came from calls them `Node/Head2`/`Node/RightArm`/... -- and the numbers
// inside the tracks are in the rig's own units, measured from the rig's own pivots. So each track
// is re-homed:
//
//   * the path is looked up in the caller's mapping. A track whose limb the mapping does not name
//     is DROPPED AND REPORTED: leaving its path as it came would leave a track that plays
//     perfectly and turns nothing;
//   * a ROTATION track copies verbatim -- a joint's rotation is joint-relative, so it means the
//     same thing on any rig that hangs that limb off that joint;
//   * a POSITION track does not. Its keys are where the SOURCE rig's pivot sits, in the SOURCE
//     rig's units, so writing them here would teleport the limb. The track is rewritten as the
//     destination node's own rest position plus the source's own movement away from its first key,
//     scaled: what carries is the bob, not the pivot;
//   * a limb whose rotation the code drives itself loses its rotation track and keeps its position
//     one. Two writers of one quaternion is a race settled by node order, not a feature (see
//     `rotation_owned_by_code`).
//
// **The two rigs need not face the same way, and `frame` is the turnaround.** A clip's numbers are
// expressed in ITS rig's axes, so a faithful copy plays the same motion in the destination's axes
// -- which, if the destination faces the other way, is that motion seen from behind: a walk whose
// feet lead backwards and slide. `frame` is the rotation that takes the clip rig's axes onto this
// rig's, applied to EVERY track: a rotation is conjugated (`frame * q * frame.inverse()` -- a
// rotation composed onto itself, so the rest pose stays the rest pose) and a position delta is
// rotated (`frame * delta`, because a bob is a direction). Identity is the default, and it is wrong
// for two rigs that face opposite ways -- measure, do not assume: see the callers for how the
// facing of each rig is read off its own skin (the 64x64 head's face texels).
//
// A track's key times are kept as they are, so a clip that starts late still starts late, and
// length/loop/step come from the source clip unchanged.
//
// Ported from scripts/clip_retarget.gd, and the API is that script's: it was a bag of static
// functions reached through a loaded Script (`ClipRetarget.retarget(...)` in GDScript,
// `script->call("retarget", ...)` in the extension), so every entry point stays a static with the
// same name, the same arguments and the same defaults, bound to ClassDB besides. The one thing a
// script had that a class does not is `Quaternion.IDENTITY`: godot-cpp has no such constant, and a
// default-constructed `Quaternion` IS the identity (its components default to `{0, 0, 0, 1}`), so
// that is what the frame's default is here.
class ClipRetarget : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(ClipRetarget, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    ClipRetarget() = default;
    ~ClipRetarget() override = default;

    static void _bind_methods();

    // Re-home `clip` onto the nodes of `body`.
    //
    // `mapping` takes the source track's path (as a String) to the destination node's path under
    // `body`. `unit_scale` is how many of this rig's units one of the source rig's is (the two rigs
    // measure time the same way -- seconds -- and limbs in their own units, so only movement needs
    // it). `frame` is the rotation from the clip rig's axes onto this rig's (see above; identity
    // assumes the two face the same way). `rotation_owned_by_code` names destination paths whose
    // rotation the caller writes itself every frame.
    static godot::Ref<godot::Animation> retarget(const godot::Ref<godot::Animation>& clip,
                                                 const godot::Dictionary& mapping,
                                                 godot::Node* body, double unit_scale,
                                                 const godot::Quaternion& frame = godot::Quaternion(),
                                                 const godot::PackedStringArray& rotation_owned_by_code =
                                                     godot::PackedStringArray());

    // Play a clip's motion SMALLER OR LARGER without touching a single key time: every rotation
    // key's angle away from its part's rest rotation is multiplied by `factor`, about the same
    // axis.
    //
    // A key is `rest * axis-turn(angle)`, so scaling is the turn measured from rest, shortened, and
    // put back: `rest * IDENTITY.slerp(rest.inverse() * key, factor)`. The times stay where they
    // were, so a scaled clip is the same cycle at the same phase taking a shorter (or longer) step
    // -- which is what lets one walk cycle serve a shuffle and a sprint. `rest` maps a track's path
    // (as a String) to that part's rest quaternion; a track with no entry is left alone, so a
    // clip's own one-key rest tracks are not touched.
    //
    // `gains` scales parts DIFFERENTLY: one multiplier per track path, on top of `factor`, for a
    // clip whose limbs are not on the amplitude the caller wants (vanilla swings a leg 1.4 rad and
    // an arm 1.0, so a clip authored at one amplitude for both needs 4.8x here and 3.4x there). A
    // path with no entry keeps `factor` alone.
    //
    // Applied IN PLACE and MULTIPLICATIVELY, so a caller that eases its factor calls this with
    // `new / old` rather than re-deriving every key from the clip file. The mixer caches what it
    // read out of an Animation, so a caller that is already playing this clip has to clear those
    // caches afterwards.
    static void scale_stride(const godot::Ref<godot::Animation>& clip, const godot::Dictionary& rest,
                             double factor, const godot::Dictionary& gains = godot::Dictionary());

    // Close a cycle: rebuild every rotation track from a few harmonics of the motion it already
    // has, so the curve is periodic in VALUE and in SLOPE.
    //
    // A hand-authored clip is not, in general, a closed curve. Every key carries the easing it was
    // authored with (Blockbench bakes bezier easing into each one), and the easing on the FIRST and
    // LAST keys has no neighbour to average against, so a cycle can pass through one value slowly
    // at its seam and the same value quickly in the middle -- `Run.anim` crosses zero at 31 deg/s at
    // the loop point and at 103 deg/s half a cycle later. A body that slows to a crawl for a tenth
    // of a second every wrap is a hitch you can see, and amplitude makes it worse: at 17 degrees it
    // vanished, at vanilla's 80 it is a stutter.
    //
    // Keeping harmonics 1..`harmonics` of the cycle and evaluating that series at the clip's OWN key
    // times gives a curve with no seam at all -- t=0 and t=length are the same point of a periodic
    // function -- while the peaks, phases and opposition of the source stay where they were. The
    // keys, their times and the clip's length do not move; only their values do. `rest` maps a
    // track's path to its part's rest quaternion, and a track with no entry, or with fewer than four
    // keys, is left alone.
    //
    // **One harmonic is the default, and it is the point**: one cosine is exactly what the motion
    // should be -- a walk is the phase's own cosine scaled by the amount, so it IS a fundamental,
    // and its two crossings are both at the maximum slope. More harmonics keep more of the source's
    // own skew, and the skew is the easing: a 3-harmonic fit of `Run.anim` reproduced its easing so
    // faithfully that the seam stayed 4.6x slower than the crossing half a cycle later, which is the
    // hitch this exists to remove. Amplitude and phase still come from the source, and the amplitude
    // is renormalised afterwards (`PlayerModel::prepare_run_clip`).
    static void smooth_cycle(const godot::Ref<godot::Animation>& clip, const godot::Dictionary& rest,
                             int64_t harmonics = 1);

    // The destination paths a clip would have to name to be playable on `body`: every track of
    // `clip` whose path resolves under `body`. Returns the paths that do NOT -- the list a caller
    // should see as empty before it plays anything.
    static godot::PackedStringArray unresolved(const godot::Ref<godot::Animation>& clip,
                                               godot::Node* body);
};

#endif // FARLANDS_GODOT_BINDINGS_CLIP_RETARGET_HPP
