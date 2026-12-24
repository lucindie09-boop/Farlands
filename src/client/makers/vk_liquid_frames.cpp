// The world's liquid layers, stepped: a 16x16 frame copied into one subresource of the block
// array, so a pond's faces move without a rebuild. The rule, the play order and the reason are
// in the header beside this file; the array itself is `vk_texture.cpp`'s.

#include "src/client/makers/vk_liquid_frames.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_pipeline.hpp"

#include "core/block_types.hpp"
#include "render/liquid_animation.hpp"
#include "render/liquid_texture.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The array's layer size, which is the block art's own (`vk_texture.cpp`'s `kLayerSize`).
constexpr int32_t kLayerSize = 16;
// The game's tick, twenty a second: the animator holds a frame for a count of these.
constexpr double kTickSeconds = 0.05;
// One line a second at most. A step is once a hold time and it is not news.
constexpr double kPrintSeconds = 1.0;
// The layers this file animates, by the game's own liquid names. The block table resolves
// each one to the layer its faces sample.
constexpr int32_t kLiquidCount = 3;
const char* const kLiquidNames[kLiquidCount] = {"water", "lava", "acid"};

struct Layer {
    int32_t layer = -1;
    int32_t frames = 0;
    VoxelEngine::liquid::Strip strip;
    VoxelEngine::liquid::Animator animator;
    // Set when this layer's animator moved since the last copy: only a moved layer is
    // written back, so a still pond does not pay a layer write every tick.
    bool dirty = false;
};

struct State {
    VkImage image = VK_NULL_HANDLE;
    std::vector<Layer> layers;
    double accum = 0.0;
    double printed = -1.0;
    double worst_ms = 0.0;
    int64_t ticks = 0;
    int64_t copies = 0;
};

State g_state;

void reset() {
    g_state.layers.clear();
    g_state.image = VK_NULL_HANDLE;
    g_state.accum = 0.0;
    g_state.ticks = 0;
    g_state.copies = 0;
}

// The layer a liquid block's faces name, or -1. The six faces share one layer for the three
// liquids; the first face that has one answers.
int32_t layer_of_block(const char* name) {
    const VoxelEngine::BlockID id =
        VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(name);
    if (id == 0) return -1;
    const VoxelEngine::BlockType& block =
        VoxelEngine::BlockRegistry::get_instance().get_block(id);
    for (int face = 0; face < 6; ++face) {
        if (block.texture_indices[face] > 0) return block.texture_indices[face];
    }
    return -1;
}

// One layer's new frame, through the array's own layer write: that call encodes the pixels for
// the array's format and rebuilds that layer's mip levels. A raw 16x16 copy -- which is what
// this was -- would leave the chain on the frame the array was built with, and would write the
// wrong bytes entirely once Compression puts the array in BC1 (vk_pipeline.hpp's note).
bool copy_frame(Context& context, TextureArray& array, const Layer& layer) {
    return array.write_layer(context, layer.layer,
                             layer.strip.frame_data(layer.animator.frame()));
}

} // namespace

int32_t liquid_frames_begin(Context& context, const TextureArray& array) {
    const VkImage image = array.image();
    if (image == VK_NULL_HANDLE) return 0;
    if (g_state.image == image && !g_state.layers.empty()) {
        return static_cast<int32_t>(g_state.layers.size());
    }
    reset();
    g_state.image = image;
    // The strip is re-found on a new image, so the vector is sized once: an animator holds a
    // pointer to its own layer's strip, and a reallocation would leave it dangling.
    g_state.layers.reserve(kLiquidCount);
    int32_t found = 0;
    for (int32_t i = 0; i < kLiquidCount; ++i) {
        const char* const name = kLiquidNames[i];
        const int32_t layer = layer_of_block(name);
        if (layer <= 0) continue;
        VoxelEngine::liquid::Style style;
        if (!VoxelEngine::liquid::style_from_name(name, style)) continue;
        const VoxelEngine::liquid::Settings settings =
            VoxelEngine::liquid::style_settings(style, kLayerSize);
        Layer entry;
        entry.layer = layer;
        entry.strip = VoxelEngine::liquid::generate(settings);
        if (entry.strip.width != kLayerSize || entry.strip.frames <= 1) continue;
        entry.frames = entry.strip.frames;
        entry.animator.set_hold_ticks(settings.frame_time);
        std::printf("[v1] liquid: layer %d for '%s' steps %d frames (%d ticks a frame)\n",
                    entry.layer, name, entry.frames, entry.animator.hold_ticks());
        g_state.layers.push_back(std::move(entry));
        // The animator's strip pointer must name the STORED strip: `set_strip` above ran on
        // the local `entry`, and the move leaves it pointing at destroyed stack -- the next
        // iteration's entry takes that slot, so one liquid's animator played another's strip
        // and `frame_data`'s unchecked index read whatever heap followed its pixels.
        Layer& stored = g_state.layers.back();
        stored.animator.set_strip(&stored.strip);
        ++found;
    }
    if (found > 0) {
        std::printf("[v1] liquid: %d layer(s) step in place; %d bytes a copy\n", found,
                    static_cast<int>(kLayerSize * kLayerSize * 4));
    }
    return found;
}

int32_t liquid_frames_step(Context& context, TextureArray& array) {
    if (g_state.layers.empty() || array.image() != g_state.image) return 0;
    const auto now = std::chrono::steady_clock::now();
    static auto last = now;
    double elapsed = std::chrono::duration<double>(now - last).count();
    last = now;
    // A pause in the debugger or a slow frame must not run the strip a second's worth of ticks
    // at once: the clock catches up over the next few frames instead.
    if (elapsed > 0.25) elapsed = 0.25;
    g_state.accum += elapsed;
    if (g_state.accum < kTickSeconds) return 0;
    for (Layer& layer : g_state.layers) layer.dirty = false;
    int32_t stepped = 0;
    while (g_state.accum >= kTickSeconds) {
        g_state.accum -= kTickSeconds;
        ++g_state.ticks;
        for (Layer& layer : g_state.layers) {
            if (layer.animator.tick()) {
                layer.dirty = true;
                ++stepped;
            }
        }
    }
    if (stepped == 0) return 0;
    const auto started = std::chrono::steady_clock::now();
    int32_t copied = 0;
    for (Layer& layer : g_state.layers) {
        if (!layer.dirty || !copy_frame(context, array, layer)) continue;
        ++copied;
        ++g_state.copies;
    }
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    if (ms > g_state.worst_ms) g_state.worst_ms = ms;
    const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
    if (g_state.printed < 0.0 || seconds - g_state.printed >= kPrintSeconds) {
        g_state.printed = seconds;
        for (const Layer& layer : g_state.layers) {
            std::printf("[v1] liquid: layer %d frame %d of %d, %d copy, %.3f ms "
                        "(worst %.3f, %lld copies)\n",
                        layer.layer, layer.animator.frame(), layer.frames, copied, ms,
                        g_state.worst_ms, static_cast<long long>(g_state.copies));
        }
    }
    return copied;
}

void liquid_frames_destroy() {
    // Nothing of this file's own outlives a run: the layer writes go through the array, whose
    // staging is its own. The maps are dropped so a rebuilt array starts its strips again.
    reset();
}

} // namespace detail
} // namespace vk1
