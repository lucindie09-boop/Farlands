#ifndef FARLANDS_RENDER_LIQUID_ANIMATION_HPP
#define FARLANDS_RENDER_LIQUID_ANIMATION_HPP

// -----------------------------------------------------------------------------
// Playing a liquid strip back: one stored frame every few game ticks.
//
// The strip (`liquid_texture.hpp`) is a column of frames and knows how it wants to be
// played: `frame_time` is the hold in game ticks, and `looped` says whether the last
// frame already IS the first frame's image. That last fact is the one a naive player gets
// wrong: at the seam it steps from the last frame to index 0, which repeats an image for
// two frame times, and the loop visibly stutters once a second. On a looping strip the
// step is to index 1 instead.
//
// Nothing here draws or loads anything: it is the count, so it can be tested with a strip
// that has no pixels at all.
// -----------------------------------------------------------------------------

#include "render/liquid_texture.hpp"

#include <cstdint>

namespace VoxelEngine::liquid {

class Animator {
public:
    // The strip to play, or null for "nothing". Resets to the first frame.
    void set_strip(const Strip* strip) noexcept {
        strip_ = strip;
        frame_ = 0;
        ticks_ = 0;
    }
    // Game ticks a frame is held: one is the fastest, and anything below one is one.
    void set_hold_ticks(int32_t ticks) noexcept { hold_ = ticks < 1 ? 1 : ticks; }

    [[nodiscard]] const Strip* strip() const noexcept { return strip_; }
    [[nodiscard]] int32_t frame() const noexcept { return frame_; }
    [[nodiscard]] int32_t hold_ticks() const noexcept { return hold_; }
    [[nodiscard]] int32_t ticks_held() const noexcept { return ticks_; }

    // One game tick (20 a second). True when the frame changed.
    bool tick() noexcept {
        if (strip_ == nullptr || strip_->frames <= 1) {
            return false;
        }
        if (++ticks_ < hold_) {
            return false;
        }
        ticks_ = 0;
        const int32_t last = strip_->frames - 1;
        if (frame_ >= last) {
            // A looping strip's index 0 is the image this frame already shows.
            frame_ = strip_->looped ? 1 : 0;
        } else {
            ++frame_;
        }
        return true;
    }

private:
    const Strip* strip_ = nullptr;
    int32_t frame_ = 0;
    int32_t hold_ = 3;
    int32_t ticks_ = 0;
};

} // namespace VoxelEngine::liquid

#endif // FARLANDS_RENDER_LIQUID_ANIMATION_HPP
