#include "src/client/render/vk_post.hpp"

#include "render/screen_effects.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

// -----------------------------------------------------------------------------
// The pass list: which effects a run asked for, and the `passes_`/`pass_ids_`
// rebuild that turns the list into recorded passes. Split from vk_post.cpp at
// the file-size cap; the frame walk is vk_post.cpp's, the lifecycle is
// vk_post_lifecycle.cpp's.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

namespace effects = farlands::render::effects;

void PostChain::set_effects(const std::vector<std::string>& ids) {
    base_ids_ = ids;
    // A run that names the god rays on its command line starts with them on; after this, only
    // the two Sky rows move them.
    if (!effects_started_) {
        effects_started_ = true;
        godrays_on_ = std::find(ids.begin(), ids.end(), "godrays") != ids.end();
        haze_on_ = std::find(ids.begin(), ids.end(), "haze") != ids.end();
    }
    rebuild();
}

void PostChain::set_effect_on(const std::string& id, bool on) {
    const auto at = std::find(base_ids_.begin(), base_ids_.end(), id);
    const bool listed = at != base_ids_.end();
    if (on == listed) {
        // Already where the switch wants it: the chain is right, and a rebuild would print a
        // list the run did not change.
        return;
    }
    if (on) base_ids_.push_back(id);
    if (!on) base_ids_.erase(at);
    // The god rays' pass is added and removed by the Sky rows, but a run that names them here is
    // the same request: the flag follows the list so the two cannot disagree.
    if (id == "godrays") godrays_on_ = on;
    if (id == "haze") haze_on_ = on;
    rebuild();
}

void PostChain::set_godrays(bool on) {
    godrays_on_ = on;
    rebuild();
}

void PostChain::set_sun_haze(bool on) {
    haze_on_ = on;
    rebuild();
}

void PostChain::set_godrays_quality(int percent) {
    godrays_quality_ = std::clamp(percent, 1, 1000);
    // The pass prints its tap count once; a new quality is a new count worth printing.
    godrays_reported_ = false;
}

void PostChain::set_godrays_style(int style) {
    godrays_style_ = std::clamp(style, 0, 1);
    // A different shader is a different pass: the list has to be rebuilt for it.
    godrays_reported_ = false;
    rebuild();
}

void PostChain::rebuild() {
    passes_.clear();
    pass_ids_.clear();
    if (base_ids_.empty() && !godrays_on_ && !haze_on_) {
        std::printf("[v1] post: no effect, the picture goes straight to the window\n");
        std::fflush(stdout);
        return;
    }
    effects::Registry registry;
    std::string error;
    if (!registry.load_file("data/shaders.json", &error)) {
        std::fprintf(stderr, "post: cannot read data/shaders.json: %s\n", error.c_str());
        return;
    }
    const auto requested = [this](const std::string& id) {
        return std::find(base_ids_.begin(), base_ids_.end(), id) != base_ids_.end();
    };
    for (const effects::Effect& effect : registry.effects()) {
        if (!requested(effect.id)) {
            continue;
        }
        // A camera effect draws nothing: the driver writes its offset into the camera, and a
        // pass for it would look for a shader the registry never names.
        if (!effects::kind_draws(effect.kind)) {
            continue;
        }
        if (effect.id == "blur") {
            // The blur chain: three downsamples at 1, 2 and 4, two upsamples at 4 and 2, then
            // the registry's own pass at 1. Every one is a full-frame pass, which is how the
            // chain reproduces a half-resolution pyramid without half-resolution targets.
            for (const float scale : {1.0f, 2.0f, 4.0f}) {
                Pass pass{"blur_downsample", {}, false};
                default_params("blur_downsample", pass.params);
                pass.params.p[0][0] = scale;
                pass.params.p[0][1] = blur_radius_;
                pass.params.p[0][2] = blur_amount_;
                passes_.push_back(pass);
                pass_ids_.push_back("blur_downsample@" + std::to_string(static_cast<int>(scale)));
            }
            for (const float scale : {4.0f, 2.0f}) {
                Pass pass{"blur", {}, false};
                default_params("blur", pass.params);
                pass.params.p[0][0] = scale;
                pass.params.p[0][1] = blur_radius_;
                pass.params.p[0][2] = blur_amount_;
                passes_.push_back(pass);
                pass_ids_.push_back("blur@" + std::to_string(static_cast<int>(scale)));
            }
            Pass last{"blur", {}, false};
            default_params("blur", last.params);
            apply_overrides("blur", last.params);
            last.params.p[0][0] = 1.0f;
            last.params.p[0][1] = blur_radius_;
            last.params.p[0][2] = blur_amount_;
            passes_.push_back(last);
            pass_ids_.push_back("blur");
            continue;
        }
        Pass pass{effect.id, {}, effect.id == "phosphor"};
        default_params(effect.id, pass.params);
        // The page's own numbers on top of the file's: a slider set before this rebuild keeps
        // its value, and the switch only decides whether the pass runs.
        apply_overrides(effect.id, pass.params);
        passes_.push_back(pass);
        pass_ids_.push_back(effect.id);
    }
    // Like the god rays below, the haze is not a registry entry.
    if (haze_on_ || requested("haze")) {
        passes_.push_back(Pass{"haze", {}, false});
        pass_ids_.push_back("haze");
    }
    // The god rays' driver is not a registry entry, so a run may ask for it by
    // name and get the pass anyway. Which shader it gets is the Sky page's style
    // row: the shadow-map march or the older screen-space smear.
    if ((godrays_on_ || requested("godrays")) &&
        std::find(pass_ids_.begin(), pass_ids_.end(), "godrays") == pass_ids_.end() &&
        std::find(pass_ids_.begin(), pass_ids_.end(), "godrays_blur") == pass_ids_.end()) {
        const std::string shader = godrays_style_ == 1 ? "godrays_blur" : "godrays";
        Pass pass{shader, {}, false};
        default_params(shader, pass.params);
        passes_.push_back(pass);
        pass_ids_.push_back(shader);
    }
    if (passes_.size() > static_cast<size_t>(kMaxPasses)) {
        std::fprintf(stderr, "post: %zu passes is more than the %d the chain holds\n",
                     passes_.size(), kMaxPasses);
        passes_.resize(static_cast<size_t>(kMaxPasses));
        pass_ids_.resize(static_cast<size_t>(kMaxPasses));
    }
    std::printf("[v1] post: %zu passes --", passes_.size());
    for (const std::string& id : pass_ids_) {
        std::printf(" %s", id.c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
