#ifndef FARLANDS_VK_CAPTURE_HPP
#define FARLANDS_VK_CAPTURE_HPP

// -----------------------------------------------------------------------------
// `--shot`: the frame V1 just presented, written to a file.
//
// Culling, the far field's edge and the horizon water have all been argued about
// from counters, because nobody can see V1's window. This is the missing piece: one
// presented swapchain image copied back and written as a 32-bit BMP, which every
// image viewer, `cmp` and a pixel diff can read without a dependency.
//
// BMP rather than PNG on purpose: the format needs no compressor, and the tool
// links nothing it does not already have. The cost is a file 3x the frame's size,
// which for a 1152x648 capture is 3 MB.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {

class Context;
class VulkanRenderDevice;
struct FrameTarget;

namespace detail {
class StreamedWorld;
struct Camera;
struct FramePasses;
}

// Copies the frame V1 last completed into `path`, bottom-up rows as BMP requires, and prints
// one `[v1] shot: <path> <w>x<h> <format>` line so a script can find what it got. Returns false
// and says why on stderr when no frame was captured or the swapchain's format has no BMP byte
// order.
//
// Call it after the run has gone idle: the pixels were copied into a host-visible buffer
// inside the frame's command buffer, BEFORE `end_frame` presented the image, while the
// application still owned it. A copy after presentation is a write-after-present -- the
// presentation engine owns a presented image until the next acquire.
bool capture_last_frame(Context& context, const char* path);

// FARLANDS_SHOT_BURST=<prefix>: a diagnostic for artifacts that only exist for a
// few frames mid-run -- the end-of-run shot cannot see them. Every 20th presented
// frame is written as <prefix>_NNNN.bmp, at most 240 shots.
// shot_burst_enabled() says whether the frame loop must copy frames at all;
// shot_burst_frame() is the per-presented-frame call that does the capturing.
[[nodiscard]] bool shot_burst_enabled();
void shot_burst_frame(Context& context, uint32_t presented_frames);

// The run's two shots, taken after the loop has gone idle: `shot` is the last frame it
// presented, and `shot_alt` is that same frame drawn a second time in this process with the
// cull test removed -- the A/B a pixel diff can trust, because two runs stream two different
// worlds. Both go through `detail::draw_frame_passes`, the loop's own pass list, so the alt
// picture has the sky, the clouds, the marks, the mobs and the HUD the normal frame has; the
// cull flag is the only difference. Nothing here touches the world or the camera.
// `stream` and `clock_pinned` decide where the pictures come from. Unpinned (the default) the
// shot is the frame the run ended on, as it always was. Pinned, the stream is first ticked until
// it has no work left and both pictures are drawn from that one world, so the pair is the same
// frame with only the cull test changed -- which is the only thing that makes the pair evidence.
void write_run_shots(Context& context, const detail::FramePasses& passes,
                     uint32_t presented_frames, const char* shot, const char* shot_alt,
                     const char* shot_control, detail::StreamedWorld* stream, bool clock_pinned);

} // namespace vk1

#endif // FARLANDS_VK_CAPTURE_HPP
