#include "src/client/render/vk_capture.hpp"

#include "core/platform.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_frame_passes.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/render/vk_stream.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// -----------------------------------------------------------------------------
// `--shot`: the presented frame, read back and written as a 32-bit BMP.
//
// A presented swapchain image belongs to the presentation engine, so copying it after
// `end_frame` is a write-after-present the validation layer names. `Context::set_frame_capture`
// arms a copy inside each frame's command buffer, after the render pass and before present,
// while the image is still acquired; the copy goes to a host-visible buffer and lands with
// the frame's fence. This file only turns that buffer into the BMP once the run is idle.
//
// The format is whatever the swapchain was created with and is reported in the shot
// line rather than guessed at: B8G8R8A8 (the usual choice) already matches BMP's
// byte order, R8G8B8A8 needs red and blue swapped, and anything else is refused
// instead of written wrong.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

// The bytes of one pixel, in BMP's order (B, G, R, A) for the two formats a
// swapchain realistically picks.
struct ChannelOrder {
    bool swap_red_blue = false;
    const char* name = nullptr;
};

bool bmp_order(VkFormat format, ChannelOrder& out) {
    const char* name = nullptr;
    bool swap = false;
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM: name = "B8G8R8A8_UNORM"; break;
    case VK_FORMAT_B8G8R8A8_SRGB:  name = "B8G8R8A8_SRGB"; break;
    case VK_FORMAT_R8G8B8A8_UNORM: name = "R8G8B8A8_UNORM"; swap = true; break;
    case VK_FORMAT_R8G8B8A8_SRGB:  name = "R8G8B8A8_SRGB"; swap = true; break;
    default: return false;
    }
    out.swap_red_blue = swap;
    out.name = name;
    return true;
}

// A 14-byte file header and a 40-byte info header, then bottom-up rows. 32 bits per
// pixel with BI_RGB, which is the one 32-bit form every reader accepts; the alpha
// byte is written as opaque because BMP ignores it and some viewers show a
// transparent frame as black.
void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

bool write_bmp(const char* path, const uint8_t* pixels, uint32_t width, uint32_t height,
               bool swap_red_blue) {
    // 32 bits a pixel is already 4-byte aligned, but the size is computed rather than
    // assumed so a future 24-bit capture does not need this code rewritten.
    const uint32_t row_bytes = ((width * 32u + 31u) / 32u) * 4u;
    const uint32_t pixel_bytes = row_bytes * height;
    const uint32_t file_bytes = 14u + 40u + pixel_bytes;

    std::vector<uint8_t> file;
    file.reserve(file_bytes);
    file.push_back('B');
    file.push_back('M');
    put_u32(file, file_bytes);            // size of the whole file
    put_u16(file, 0);                     // reserved
    put_u16(file, 0);                     // reserved
    put_u32(file, 14u + 40u);             // offset of the pixel data

    put_u32(file, 40u);                   // info header size
    put_u32(file, width);                 // width, signed but positive
    put_u32(file, height);                // height, positive = bottom-up
    put_u16(file, 1);                     // planes
    put_u16(file, 32);                    // bits per pixel
    put_u32(file, 0);                     // BI_RGB, no compression
    put_u32(file, pixel_bytes);           // image size (0 is also legal for BI_RGB)
    put_u32(file, 2835);                  // 72 dpi horizontally
    put_u32(file, 2835);                  // 72 dpi vertically
    put_u32(file, 0);                     // colours in the palette
    put_u32(file, 0);                     // every colour is important

    // The image is top-down in memory and BMP wants bottom-up, so the rows are
    // written in reverse: the first pixel row in the file is the frame's last.
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* row = pixels + static_cast<size_t>(height - 1u - y) * width * 4u;
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* p = row + static_cast<size_t>(x) * 4u;
            // BMP order is B, G, R, A. A B8G8R8A8 pixel is already in it; an R8G8B8A8
            // one has its red where the blue belongs. The alpha byte is forced opaque:
            // BI_RGB ignores it, and a viewer that does not can show a 0 as black.
            file.push_back(swap_red_blue ? p[2] : p[0]);
            file.push_back(p[1]);
            file.push_back(swap_red_blue ? p[0] : p[2]);
            file.push_back(255);
        }
        // Re-pad the row. With 32 bits a pixel this never adds anything.
        for (uint32_t written = width * 4u; written < row_bytes; ++written) {
            file.push_back(0);
        }
    }

    std::FILE* handle = std::fopen(path, "wb");
    if (handle == nullptr) {
        std::fprintf(stderr, "vulkan_v1: cannot open %s for the shot\n", path);
        return false;
    }
    const size_t wrote = std::fwrite(file.data(), 1, file.size(), handle);
    std::fclose(handle);
    if (wrote != file.size()) {
        std::fprintf(stderr, "vulkan_v1: short write to %s (%zu of %zu bytes)\n", path, wrote,
                     file.size());
        return false;
    }
    return true;
}

// The frame's passes, drawn once into a fresh frame and read back. `use_cull` is the whole
// difference between the two pictures the A/B compares.
bool draw_and_capture(Context& context, const detail::FramePasses& passes, bool use_cull,
                      const char* path) {
    FrameTarget frame;
    if (!context.begin_frame(frame)) {
        return false;
    }
    detail::FramePasses one = passes;
    one.cmd = frame.cmd;
    one.extent = frame.extent;
    float view_projection[16];
    const float aspect = frame.extent.height > 0
                             ? static_cast<float>(frame.extent.width) /
                                   static_cast<float>(frame.extent.height)
                             : 1.0f;
    detail::view_projection(view_projection, *one.camera, aspect);
    one.view_projection = view_projection;
    one.device->begin_frame(frame);
    // The same whole frame the loop records: world, chain, composite, HUD. The post chain is
    // the run's own, so a shot is the picture the window would have shown.
    detail::draw_full_frame(context, one, frame, use_cull);
    if (!context.end_frame()) {
        return false;
    }
    context.wait_frame();
    return capture_last_frame(context, path);
}

// Ticks the stream until it has no work left, and until that has held for long enough that a
// queue emptying inside one tick does not count. A tick here costs no frame: the world moves and
// nothing is drawn. The count returned is the ticks taken, or minus the cap when it never idled.
int32_t settle_stream(detail::StreamedWorld& stream, const detail::Camera& camera) {
    constexpr int32_t kSteadyTicks = 60;
    constexpr int32_t kMaxTicks = 20000;
    int32_t steady = 0;
    int32_t resident = -1;
    for (int32_t tick = 0; tick < kMaxTicks; ++tick) {
        stream.tick(camera, 0.0);
        // The ring grows and shrinks while the fill runs, and the fill's own "settled" flag is
        // sticky, so the count is what says the world has stopped arriving.
        const int32_t chunks = stream.totals().resident_chunks;
        if (stream.busy() || chunks != resident) {
            steady = 0;
        } else if (++steady >= kSteadyTicks) {
            return tick + 1;
        }
        resident = chunks;
    }
    return -kMaxTicks;
}

} // namespace

bool capture_last_frame(Context& context, const char* path) {
    if (path == nullptr || *path == '\0') {
        return false;
    }
    VkExtent2D extent{0, 0};
    const uint8_t* pixels = context.captured_frame(extent);
    if (pixels == nullptr || extent.width == 0 || extent.height == 0) {
        std::fprintf(stderr, "vulkan_v1: --shot found no captured frame to read back\n");
        return false;
    }
    ChannelOrder order;
    if (!bmp_order(context.color_format(), order)) {
        std::fprintf(stderr,
                     "vulkan_v1: --shot cannot write swapchain format %d as BMP; "
                     "only the 8-bit BGRA/RGBA family is handled\n",
                     static_cast<int>(context.color_format()));
        return false;
    }
    if (!write_bmp(path, pixels, extent.width, extent.height, order.swap_red_blue)) {
        return false;
    }
    std::printf("[v1] shot: %s %ux%u %s\n", path, extent.width, extent.height, order.name);
    std::fflush(stdout);
    return true;
}

namespace {
// The env var, read once: nullptr when the burst is off.
const char* shot_burst_prefix() {
    static const std::string prefix = []() {
        std::string value;
        if (!farlands::active_platform().environment("FARLANDS_SHOT_BURST", value)) {
            return std::string();
        }
        return value;
    }();
    return prefix.empty() ? nullptr : prefix.c_str();
}
} // namespace

bool shot_burst_enabled() {
    return shot_burst_prefix() != nullptr;
}

void shot_burst_frame(Context& context, uint32_t presented_frames) {
    const char* prefix = shot_burst_prefix();
    if (prefix == nullptr || presented_frames % 20u != 0u) {
        return;
    }
    const uint32_t shot = presented_frames / 20u;
    if (shot > 240u) {
        return;
    }
    char path[260];
    std::snprintf(path, sizeof path, "%s_%04u.bmp", prefix, shot);
    capture_last_frame(context, path);
}

void write_run_shots(Context& context, const detail::FramePasses& passes,
                     uint32_t presented_frames, const char* shot, const char* shot_alt,
                     const char* shot_control, detail::StreamedWorld* stream,
                     bool clock_pinned) {
    // Unpinned, the picture is the frame the run ended on -- the caller's idle wait makes the
    // swapchain image safe to read, which is what it always did. Pinned, it is drawn here, after
    // the stream has stopped changing, so two processes with one --clock are one world.
    const bool fresh = clock_pinned && stream != nullptr &&
                       (shot != nullptr || shot_alt != nullptr || shot_control != nullptr);
    if (fresh) {
        const int32_t ticks = settle_stream(*stream, *passes.camera);
        if (ticks > 0) {
            std::printf("[v1] settle: stream idle after %d ticks, %u surfaces resident, camera"
                        " %.3f %.3f %.3f\n",
                        ticks, passes.device->drawn_surfaces(), passes.camera->x,
                        passes.camera->y, passes.camera->z);
        } else {
            std::fprintf(stderr,
                         "vulkan_v1: --clock's stream still had work after %d ticks; the "
                         "shots are of a world that may still be filling\n", -ticks);
        }
        std::fflush(stdout);
    }
    if (shot != nullptr) {
        if (presented_frames == 0) {
            std::fprintf(stderr, "vulkan_v1: --shot asked for a frame that never presented\n");
        } else if (fresh) {
            draw_and_capture(context, passes, true, shot);
        } else {
            capture_last_frame(context, shot);
        }
    }
    if (shot_control != nullptr) {
        // The control: the same bundle drawn once more with the test ON. It must match `shot`
        // pixel for pixel, or the pair differs for some reason other than culling.
        if (draw_and_capture(context, passes, true, shot_control)) {
            std::printf("[v1] shot-control: %s drawn %u surfaces, cull test on\n", shot_control,
                        passes.device->drawn_surfaces());
            std::fflush(stdout);
        }
    }
    if (shot_alt == nullptr) {
        return;
    }
    if (presented_frames == 0) {
        std::fprintf(stderr, "vulkan_v1: --shot-alt asked for a frame that never presented\n");
        return;
    }
    // The same frame, the same pass list, the same camera, the same clock: the command buffer,
    // the extent and the view-projection are this frame's, and `false` is the cull test off.
    if (draw_and_capture(context, passes, false, shot_alt)) {
        std::printf("[v1] shot-alt: %s drawn %u surfaces, no cull test\n", shot_alt,
                    passes.device->drawn_surfaces());
        std::fflush(stdout);
    }
}

} // namespace vk1
