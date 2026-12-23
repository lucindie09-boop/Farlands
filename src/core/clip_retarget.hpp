#ifndef FARLANDS_CORE_CLIP_RETARGET_HPP
#define FARLANDS_CORE_CLIP_RETARGET_HPP

// -----------------------------------------------------------------------------
// Clip retargeting: a track authored for one body, played on another.
//
// `assets/animations/Run.anim` turns its legs 80 degrees and its arms 57, and it was made
// for a body one block tall at the hip. The player's body in V1 has legs 0.75 of that, and
// the crowd's bodies are shorter still: played unchanged, a clip makes a small body's stride
// too long and its feet slide. Retargeting is the scale that keeps the *step* the same: an
// angle over a shorter limb turns by the ratio of the two limbs, because the foot's travel
// is the angle times the length.
//
// Names differ between rigs -- `LeftUpLeg`, `leg_l`, `mixamorig:LeftUpLeg` -- so a track is
// matched to a part by its own name's role, and a track whose role the body does not have is
// dropped rather than played on the wrong limb.
// -----------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace farlands {
namespace retarget {

enum class Part : std::uint8_t {
    kRoot = 0,
    kLegLeft,
    kLegRight,
    kArmLeft,
    kArmRight,
    kHead,
    kCount,
};

// The role a track's name names, or `kCount` for a name that matches nothing.
[[nodiscard]] inline Part part_from_name(std::string_view name) noexcept {
    const auto has = [name](std::string_view needle) {
        return name.find(needle) != std::string_view::npos;
    };
    if (name.empty()) return Part::kCount;
    if (has("head") || has("Head")) return Part::kHead;
    if (has("root") || has("Root") || has("hips") || has("Hips")) return Part::kRoot;
    // The side comes before the limb: "LeftUpLeg" and "leg_l" both name a leg and a side.
    const bool left = has("Left") || has("left") || has("_l") || has("L_");
    const bool right = has("Right") || has("right") || has("_r") || has("R_");
    if (has("leg") || has("Leg")) return left ? Part::kLegLeft : (right ? Part::kLegRight : Part::kCount);
    if (has("arm") || has("Arm")) return left ? Part::kArmLeft : (right ? Part::kArmRight : Part::kCount);
    return Part::kCount;
}

// The scale one part's angles take: the clip's rest length over the body's, since the same
// foot travel over a shorter limb is a larger angle. A length of zero keeps the angle as it
// was, which is what a part with no bone does.
[[nodiscard]] inline float retarget_scale(float clip_rest_length, float body_rest_length) noexcept {
    if (!(clip_rest_length > 0.0f) || !(body_rest_length > 0.0f)) return 1.0f;
    return clip_rest_length / body_rest_length;
}

// One track of a clip, after retargeting: the part it plays on and the scale its samples
// take -- not the samples themselves, which a caller keeps in whatever form it loaded.
struct RetargetedTrack {
    Part part = Part::kCount;
    float scale = 1.0f;
    std::string_view source;  // the name the clip gave it
};

// Every track the body can play, in the clip's own order. A track whose name names no part,
// or whose part the body has no length for, is dropped: playing a leg's angles on the root
// is worse than not playing them.
[[nodiscard]] inline std::vector<RetargetedTrack> retarget(
    const std::vector<std::string_view>& names, float clip_rest_length,
    const std::array<float, static_cast<std::size_t>(Part::kCount)>& body_lengths) {
    std::vector<RetargetedTrack> out;
    out.reserve(names.size());
    for (std::string_view name : names) {
        const Part part = part_from_name(name);
        if (part == Part::kCount) continue;
        const float length = body_lengths[static_cast<std::size_t>(part)];
        if (!(length > 0.0f)) continue;
        out.push_back(RetargetedTrack{part, retarget_scale(clip_rest_length, length), name});
    }
    return out;
}

} // namespace retarget
} // namespace farlands

#endif // FARLANDS_CORE_CLIP_RETARGET_HPP
