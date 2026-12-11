#ifndef FARLANDS_VK_SEAM_PROBE_HPP
#define FARLANDS_VK_SEAM_PROBE_HPP

// -----------------------------------------------------------------------------
// `--seam-probe`: build one chunk's surface twice and compare what came out.
//
// The game's seam probe (`src/godot_bindings/render_seam_probe.cpp`) builds one surface through
// two paths and compares what the renderer holds. V1's version does the same on the CPU side of
// its own seam: the game's mesher (`src/mesh/mesh_builder.hpp`) builds one chunk twice through
// the greedy path, and once through the per-face fallback, and the three results are compared by
// vertex count, index count and `mesh_content_hash` -- the same hash the upload path uses to
// decide whether a mesh changed.
//
// What it does NOT compare: the GPU's buffers. Reading those back needs a window and a frame, so
// a headless run cannot, and the printed line says which comparison it made.
//
// Headless: no window, no GPU, no world.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

// 0 when the two builds of the same path are identical, 1 when they are not (which is the
// failure this exists to catch), 2 when the block table could not be read.
int run_seam_probe();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SEAM_PROBE_HPP
