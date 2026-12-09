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

// Copies the image the last frame presented into `path`, bottom-up rows as BMP
// requires, and prints one `[v1] shot: <path> <w>x<h> <format>` line so a script
// can find what it got. Returns false and says why on stderr when the frame cannot
// be read back or the swapchain's format has no BMP byte order.
//
// Call it after the frame's submit has completed (the driver calls it after
// `Context::wait_idle()`): the image it reads is the one still sitting in the
// swapchain, and a capture written while a frame is in flight would read whatever
// the GPU had finished writing at the moment the copy landed.
bool capture_last_frame(Context& context, const char* path);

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
