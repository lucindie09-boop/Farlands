//
// The numbers a post pass starts with, and Screen Blur's own pair.
//
// Split from vk_post.cpp at the line cap: the pass list is vk_post.cpp's, the pass numbers
// are this file's. `default_params` is `data/shaders.json`'s defaults, one branch a pass;
// `set_blur` is the pair the chain carries on all six of its Screen Blur passes, which a
// screen can borrow at its own numbers.
//

#include "tools/vk/vk_post.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

void PostChain::default_params(const std::string& id, PostParams& params) {
    if (id == "blur_downsample" || id == "blur") {
        // blur_amount 0.2 and blur_radius 1.8 from the registry; the scale is the caller's.
        params.p[0][0] = 1.0f;
        params.p[0][1] = 1.8f;
        params.p[0][2] = 0.2f;
    } else if (id == "crt") {
        params.p[0][0] = 0.0f;   // curvature
        params.p[0][1] = 0.5f;   // corner rounding
        params.p[0][2] = 4.0f;   // picture scale
        params.p[0][3] = 0.55f;  // scanline depth
        params.p[1][0] = 0.5f;   // beam softness
        params.p[1][1] = 0.15f;  // mask strength
        params.p[1][2] = 1.0f;   // mask pitch
        params.p[1][3] = 0.0025f;  // convergence
        params.p[2][0] = 0.7f;   // glow
        params.p[2][1] = 1.0f;   // glow radius
        params.p[2][2] = 0.3f;   // vignette
        params.p[2][3] = 1.05f;  // brightness
        params.p[3][0] = 1.0f;   // contrast
        params.p[3][1] = 1.1f;   // saturation
        params.p[3][2] = 0.04f;  // mains hum
    } else if (id == "grain") {
        params.p[0][0] = 0.15f;  // strength
        params.p[0][1] = 1.0f;   // size, in pixels
        params.p[0][2] = 0.0f;   // animated
    } else if (id == "phosphor") {
        params.p[0][0] = 0.8f;   // retention
        params.p[0][1] = 0.12f;  // burn threshold
        params.p[0][2] = 0.4f;   // glow spread
        params.p[0][3] = 1.0f;   // bright holds longer
    } else if (id == "invert") {
        params.p[0][0] = 1.0f;  // amount, the registry's default
    } else if (id == "sepia") {
        params.p[0][0] = 1.0f;  // amount
    } else if (id == "anime") {
        // The registry's own seven defaults: flat colour 0.8, a 2 px window, 5 steps, full
        // shading, outline 0.55 at 1 px, and a 1.15 colour punch.
        params.p[0][0] = 0.8f;   // flatten
        params.p[0][1] = 2.0f;   // window radius, in pixels
        params.p[0][2] = 5.0f;   // bands
        params.p[0][3] = 1.0f;   // shading
        params.p[1][0] = 0.55f;  // outline
        params.p[1][1] = 1.0f;   // outline width, in pixels
        params.p[1][2] = 1.15f;  // colour punch
    } else if (id == "godrays") {
        params.p[0][0] = 0.5f;   // sun u, from the frame
        params.p[0][1] = 0.5f;   // sun v
        params.p[0][2] = 32.0f;  // taps
        params.p[0][3] = 0.0f;   // visibility
    }
}

void PostChain::set_blur(float amount, float radius) {
    if (amount == blur_amount_ && radius == blur_radius_) {
        return;
    }
    blur_amount_ = amount;
    blur_radius_ = radius;
    // The game pushes the pair to every material of its chain, the registry's own last pass
    // included, so all six move together and the pyramid stays one blur rather than two.
    for (Pass& pass : passes_) {
        if (pass.shader != "blur" && pass.shader != "blur_downsample") {
            continue;
        }
        pass.params.p[0][1] = radius;
        pass.params.p[0][2] = amount;
    }
    std::printf("[v1] blur: strength %.2f, offset %.2f px\n", static_cast<double>(amount),
                static_cast<double>(radius));
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
