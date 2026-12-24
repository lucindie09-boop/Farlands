//
// The numbers a post pass starts with, Screen Blur's own pair, and the Shaders page's rows.
//
// Split from vk_post.cpp at the line cap: the pass list is vk_post.cpp's, the pass numbers
// are this file's. `default_params` is `data/shaders.json`'s defaults, one branch a pass;
// `set_blur` is the pair the chain carries on all six of its Screen Blur passes, which a
// screen can borrow at its own numbers.
//

#include "src/client/render/vk_post.hpp"

#include "src/client/render/vk_context.hpp"

#include <algorithm>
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

bool post_param_slot(const std::string& id, const std::string& key, float value,
                     PostParams& params) {
    // The same slots `default_params` fills, one branch a shader, and each line names the row it
    // is: the numbers are the file's, the layout is `post.glslinc`'s.
    if (id == "crt") {
        if (key == "curvature") params.p[0][0] = value;
        else if (key == "corner_band") params.p[0][1] = value;
        else if (key == "picture_scale") params.p[0][2] = value;
        else if (key == "scanline_depth") params.p[0][3] = value;
        else if (key == "beam_softness") params.p[1][0] = value;
        else if (key == "mask_strength") params.p[1][1] = value;
        else if (key == "mask_pitch") params.p[1][2] = value;
        else if (key == "convergence") params.p[1][3] = value;
        else if (key == "glow") params.p[2][0] = value;
        else if (key == "glow_radius") params.p[2][1] = value;
        else if (key == "vignette") params.p[2][2] = value;
        else if (key == "brightness") params.p[2][3] = value;
        else if (key == "contrast") params.p[3][0] = value;
        else if (key == "saturation") params.p[3][1] = value;
        else if (key == "hum") params.p[3][2] = value;
        else return false;
        return true;
    }
    if (id == "grain") {
        if (key == "grain_strength") params.p[0][0] = value;
        else if (key == "grain_size") params.p[0][1] = value;
        else if (key == "grain_animated") params.p[0][2] = value;
        else return false;
        return true;
    }
    if (id == "phosphor") {
        if (key == "phosphor_retention") params.p[0][0] = value;
        else if (key == "phosphor_floor") params.p[0][1] = value;
        else if (key == "phosphor_spread") params.p[0][2] = value;
        else if (key == "phosphor_bright_hold") params.p[0][3] = value;
        else return false;
        return true;
    }
    if (id == "invert") {
        if (key != "invert_amount") return false;
        params.p[0][0] = value;
        return true;
    }
    if (id == "sepia") {
        if (key != "sepia_amount") return false;
        params.p[0][0] = value;
        return true;
    }
    if (id == "anime") {
        if (key == "anime_flatten") params.p[0][0] = value;
        else if (key == "anime_radius") params.p[0][1] = value;
        else if (key == "anime_bands") params.p[0][2] = value;
        else if (key == "anime_shading") params.p[0][3] = value;
        else if (key == "anime_outline") params.p[1][0] = value;
        else if (key == "anime_outline_width") params.p[1][1] = value;
        else if (key == "anime_saturation") params.p[1][2] = value;
        else return false;
        return true;
    }
    if (id == "blur" || id == "blur_downsample") {
        if (key == "blur_amount") params.p[0][2] = value;
        else if (key == "blur_radius") params.p[0][1] = value;
        else return false;
        return true;
    }
    return false;
}

void PostChain::apply_overrides(const std::string& id, PostParams& params) const {
    for (const ParamOverride& override_value : overrides_) {
        if (override_value.id != id) continue;
        (void)post_param_slot(id, override_value.key, override_value.value, params);
    }
}

void PostChain::set_effect_param(const std::string& id, const std::string& key, double number) {
    const float value = static_cast<float>(number);
    if (id == "blur") {
        // Screen Blur's pair is the chain's own, carried on all six of its passes: `set_blur` is
        // the one path, so a rebuild and a slider cannot set two different blurs.
        set_blur(key == "blur_amount" ? value : blur_amount_,
                 key == "blur_radius" ? value : blur_radius_);
        return;
    }
    bool seen = false;
    for (ParamOverride& override_value : overrides_) {
        if (override_value.id != id || override_value.key != key) continue;
        override_value.value = value;
        seen = true;
        break;
    }
    if (!seen) overrides_.push_back(ParamOverride{id, key, value});
    // A pass that is already built moves now; one built later takes the pair from `rebuild`.
    bool known = false;
    for (Pass& pass : passes_) {
        if (pass.shader == id && post_param_slot(id, key, value, pass.params)) known = true;
    }
    std::printf("[v1] shader: %s %s %.2f%s\n", id.c_str(), key.c_str(), static_cast<double>(number),
                known || passes_.empty() ? "" : " (no pass of that shader is on)");
    std::fflush(stdout);
}

void PostChain::set_camera_jitter(float strength, float rate) {
    jitter_strength_ = std::max(0.0f, strength);
    jitter_rate_ = std::max(1.0f, rate);
}

// -----------------------------------------------------------------------------
// The per-slot params buffers themselves. They live here rather than in
// vk_post_setup.cpp because that file is at the line cap; a slot owns kMaxPasses
// of them, created for every slot at `create` and rebuilt for the recording slot
// alone on a resize (`ensure_size` in vk_post.cpp).
// -----------------------------------------------------------------------------

bool PostChain::create_slot_params(uint32_t slot) {
    for (int32_t i = 0; i < kMaxPasses; ++i) {
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = sizeof(PostParams);
        buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo allocation{};
        allocation.usage = VMA_MEMORY_USAGE_AUTO;
        allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                         | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo result{};
        if (vmaCreateBuffer(context_->allocator(), &buffer, &allocation,
                            &params_buffer_[slot][i], &params_allocation_[slot][i],
                            &result) != VK_SUCCESS) {
            return false;
        }
        params_mapped_[slot][i] = result.pMappedData;
    }
    return true;
}

void PostChain::destroy_slot_params(uint32_t slot) {
    for (int32_t i = 0; i < kMaxPasses; ++i) {
        if (params_buffer_[slot][i] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), params_buffer_[slot][i],
                             params_allocation_[slot][i]);
            params_buffer_[slot][i] = VK_NULL_HANDLE;
            params_allocation_[slot][i] = VK_NULL_HANDLE;
            params_mapped_[slot][i] = nullptr;
        }
    }
}

} // namespace detail
} // namespace vk1
