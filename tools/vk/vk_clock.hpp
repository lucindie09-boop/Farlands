#ifndef FARLANDS_VK_CLOCK_HPP
#define FARLANDS_VK_CLOCK_HPP

// -----------------------------------------------------------------------------
// The run's clock: the wall clock, or one pinned value.
//
// Everything a frame draws that moves on its own -- the hour and the sun, the water's flow,
// the cloud sheet's drift, a pile's fade, a mob's walk -- is driven from the frame's timestep
// or from `window->now()`. Two runs of the same pose therefore draw two different frames, and
// a pixel diff between them measures the clock, not the thing under test.
//
// `--clock <seconds>` pins it: `now` is that value for the whole run and `dt` is zero, so
// every accumulator that adds `dt` stays where it started and every absolute read sees the
// same number. A pinned run draws the same frame twice. Without the flag this is the wall
// clock and the capped step the loop has always used, so nothing changes.
//
// The step is capped at 0.1 s because a resize or a drag can stall for far longer than a
// frame, and an uncapped step teleports the camera when it resumes.
// -----------------------------------------------------------------------------

#include <algorithm>

namespace vk1 {
namespace detail {

class RunClock {
public:
    // `--clock <seconds>`: pinned, and the value is the one every read returns.
    void pin(double seconds) {
        pinned_ = true;
        pinned_seconds_ = seconds;
    }
    [[nodiscard]] bool pinned() const { return pinned_; }
    [[nodiscard]] double pinned_seconds() const { return pinned_seconds_; }

    // The first frame has no previous one to measure, so the caller starts it here.
    void start(double wall) { last_wall_ = wall; }

    // What the frame should believe the time is.
    [[nodiscard]] double now(double wall) const { return pinned_ ? pinned_seconds_ : wall; }

    // The step since the last call, capped. Zero while pinned: a frozen clock has no step, and
    // a step would move the very accumulators the pin exists to hold still.
    [[nodiscard]] double dt(double wall) {
        if (pinned_) {
            return 0.0;
        }
        const double step = std::min(wall - last_wall_, 0.1);
        last_wall_ = wall;
        return step;
    }

private:
    bool pinned_ = false;
    double pinned_seconds_ = 0.0;
    double last_wall_ = 0.0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_CLOCK_HPP
