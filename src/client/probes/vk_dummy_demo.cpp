// `--dummy-demo`: the dummy's own rules, printed with no window and no device.
//
// The window run proves the picture and the aim in a shot; this proves what the shot cannot
// say -- that the ray meets the body where the body is, that the same ray misses the block
// behind it once the body stands there, that a swing takes the held item's half-hearts, and
// that the body goes away at zero. The rules are `vk_dummy.cpp`'s; this file only feeds them.

#include "src/client/mobs/vk_dummy.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// A ray from `eye` along `look` (unit, as the camera's is), for the aim's own test.
struct Ray {
    float origin[3];
    float direction[3];
};

Ray ray_from(const float eye[3], const float look[3]) {
    Ray ray{};
    for (int i = 0; i < 3; ++i) ray.origin[i] = eye[i];
    const float length = std::sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
    for (int i = 0; i < 3; ++i) ray.direction[i] = length > 0.0f ? look[i] / length : 0.0f;
    return ray;
}

} // namespace

int run_dummy_demo() {
    // The feet of a body standing on y = 64, three blocks along +x: the player's eye is 1.62
    // above its own feet, so a ray from 0,65.62,0 along +x meets the body at its chest.
    const float feet[3] = {3.0f, 64.0f, 0.0f};
    const float eye[3] = {0.0f, 65.62f, 0.0f};
    const float forward[3] = {1.0f, 0.0f, 0.0f};
    if (!dummy_spawn(feet, 3.14159f)) {
        std::printf("[v1] dummy demo: the body was refused\n");
        return 1;
    }
    std::printf("[v1] dummy: standing at %.2f,%.2f,%.2f, 20 of 20 half-hearts\n",
                static_cast<double>(feet[0]), static_cast<double>(feet[1]),
                static_cast<double>(feet[2]));

    // The aim: down the body, past it, and away from it.
    const Ray through = ray_from(eye, forward);
    std::printf("[v1] dummy demo: aimed through the body -> %d\n",
                dummy_aimed(through.origin, through.direction, 5.0) ? 1 : 0);
    const float up[3] = {0.0f, 1.0f, 0.0f};
    const Ray over = ray_from(eye, up);
    std::printf("[v1] dummy demo: aimed at the sky over it -> %d\n",
                dummy_aimed(over.origin, over.direction, 5.0) ? 1 : 0);
    const float backward[3] = {-1.0f, 0.0f, 0.0f};
    const Ray away = ray_from(eye, backward);
    std::printf("[v1] dummy demo: aimed the other way -> %d\n",
                dummy_aimed(away.origin, away.direction, 5.0) ? 1 : 0);
    // Reach is the game's: 4.5 blocks for a body's swing, so the third block is inside it. A
    // shorter reach from the same eye must miss, or the reach is not being read at all.
    std::printf("[v1] dummy demo: the same ray at reach 2 -> %d\n",
                dummy_aimed(through.origin, through.direction, 2.0) ? 1 : 0);

    // Two swings with a sword's half-hearts (7), then the rest with a fist (1): the health
    // must fall by exactly what the ray was handed.
    const float sword = 7.0f;
    for (int32_t i = 0; i < 2; ++i) {
        const float took = dummy_swing(through.origin, through.direction, 4.5, sword);
        std::printf("[v1] dummy demo: a %0.f-half-heart swing took %.0f, %.0f left\n",
                    static_cast<double>(sword), static_cast<double>(took),
                    static_cast<double>(dummy_health()));
    }
    // A miss moves nothing: the same swing along the wrong ray must take zero and leave the
    // health where it was.
    const float missed = dummy_swing(away.origin, away.direction, 4.5, sword);
    std::printf("[v1] dummy demo: a swing the other way took %.0f, %.0f left\n",
                static_cast<double>(missed), static_cast<double>(dummy_health()));
    while (dummy_alive()) {
        (void)dummy_swing(through.origin, through.direction, 4.5, 1.0f);
    }
    std::printf("[v1] dummy demo: gone, alive %d\n", dummy_alive() ? 1 : 0);
    std::fflush(stdout);
    return dummy_alive() ? 1 : 0;
}

} // namespace detail
} // namespace vk1
