// The liquid strip's playback rule and the bucket's pairing. Both are counts over plain
// values, so no window and no GPU: a strip can have no pixels at all here.

#include "doctest.h"

#include "core/bucket_fill.hpp"
#include "render/liquid_animation.hpp"
#include "render/liquid_texture.hpp"

namespace {

VoxelEngine::liquid::Strip shaped(int frames, bool looped) {
    VoxelEngine::liquid::Strip strip;
    strip.width = 4;
    strip.frame_size = 4;
    strip.frames = frames;
    strip.height = 4 * frames;
    strip.looped = looped;
    strip.pixels.assign(static_cast<std::size_t>(4) * 4 * 4 * frames, 0);
    return strip;
}

} // namespace

TEST_CASE("a strip's frame is held for its own number of ticks") {
    const VoxelEngine::liquid::Strip strip = shaped(4, false);
    VoxelEngine::liquid::Animator animator;
    animator.set_strip(&strip);
    animator.set_hold_ticks(3);
    CHECK(animator.frame() == 0);
    CHECK_FALSE(animator.tick());
    CHECK_FALSE(animator.tick());
    CHECK(animator.tick());
    CHECK(animator.frame() == 1);
    // A hold below one tick is one tick, not zero and not a divide.
    animator.set_hold_ticks(0);
    CHECK(animator.hold_ticks() == 1);
}

TEST_CASE("a looping strip steps the seam to index 1") {
    const VoxelEngine::liquid::Strip strip = shaped(4, true);
    VoxelEngine::liquid::Animator animator;
    animator.set_strip(&strip);
    animator.set_hold_ticks(1);
    CHECK(animator.frame() == 0);
    CHECK(animator.tick());
    CHECK(animator.frame() == 1);
    CHECK(animator.tick());
    CHECK(animator.frame() == 2);
    CHECK(animator.tick());
    CHECK(animator.frame() == 3);
    // The last frame's image IS frame 0's, so the next step is 1, not 0.
    CHECK(animator.tick());
    CHECK(animator.frame() == 1);
}

TEST_CASE("a strip that does not loop wraps to index 0") {
    const VoxelEngine::liquid::Strip strip = shaped(3, false);
    VoxelEngine::liquid::Animator animator;
    animator.set_strip(&strip);
    animator.set_hold_ticks(1);
    CHECK(animator.tick());
    CHECK(animator.tick());
    CHECK(animator.frame() == 2);
    CHECK(animator.tick());
    CHECK(animator.frame() == 0);
}

TEST_CASE("a one-frame strip never changes") {
    const VoxelEngine::liquid::Strip strip = shaped(1, true);
    VoxelEngine::liquid::Animator animator;
    animator.set_strip(&strip);
    CHECK_FALSE(animator.tick());
    CHECK(animator.frame() == 0);
}

TEST_CASE("a bucket names the liquid it fills and holds") {
    CHECK(std::string(farlands::bucket::fill_item_for("water")) == "water_bucket");
    CHECK(std::string(farlands::bucket::fill_item_for("lava")) == "lava_bucket");
    CHECK(std::string(farlands::bucket::fill_item_for("acid")) == "acid_bucket");
    CHECK(farlands::bucket::fill_item_for("stone") == nullptr);
    CHECK(farlands::bucket::fill_item_for(nullptr) == nullptr);
    CHECK(std::string(farlands::bucket::liquid_of("water_bucket")) == "water");
    CHECK(farlands::bucket::liquid_of("bucket") == nullptr);
}
