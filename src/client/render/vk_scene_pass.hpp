#ifndef FARLANDS_VK_SCENE_PASS_HPP
#define FARLANDS_VK_SCENE_PASS_HPP

// -----------------------------------------------------------------------------
// The stamp a scene pipeline carries: which scene pass it was built against, and that
// pass's generation.
//
// A render pass names its attachments' formats and sample count, never their size, so
// `Context::create_scene_resources` keeps the pass across a resize (and says why). The
// only thing that rebuilds a pass is an MSAA change, and when it does the generation
// moves. A pipeline that was built against the previous pass is invalid through
// `vkCreateGraphicsPipelines`' own rule -- the driver is free to fault reading it, which
// is exactly what the 11-12 December dumps were -- so every pipeline built against the
// scene pass carries this stamp and rebuilds when it no longer matches.
//
// The header exists because six classes share the rule: the chunk, water and far-field
// pipelines, the sky, the clouds and the overlay. Copying the three fields and the
// comparison into each of them is how the seventh one gets it wrong.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_context.hpp"

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

struct ScenePassStamp {
    VkRenderPass pass = VK_NULL_HANDLE;
    uint64_t generation = 0;

    // What the pipeline was built against, recorded after the pipeline was created: a failed
    // build leaves the stamp empty, so the next frame tries again instead of drawing nothing
    // for the rest of the run.
    void set(VkRenderPass built_pass, uint64_t built_generation) noexcept {
        pass = built_pass;
        generation = built_generation;
    }

    [[nodiscard]] bool matches(VkRenderPass current, uint64_t current_generation) const noexcept {
        return pass != VK_NULL_HANDLE && pass == current && generation == current_generation;
    }
};

// One line per pass per change, and only when the pass really changed. It is a rare line: a
// resize does not move the pass, only an MSAA change does.
inline void report_scene_pass_rebuild(const char* name) {
    std::printf("[v1] pass: rebuilt after the scene pass changed (%s)\n", name);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_PASS_HPP
