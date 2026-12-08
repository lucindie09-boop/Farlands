#pragma once

// The engine-array half of GodotRenderDevice::add_surface.
//
// Split out because it is the one part of the device that is pure translation --
// a SurfaceView's bytes and layout into godot-cpp's Array and the format bitfield
// -- and because the device's own file is at the size cap. It touches no slot
// table, so it is a free function rather than a method.
//
// Two surface layouts go through here and they do not agree on everything:
//
//   * The chunk surface (render::make_chunk_surface) is four streams of already
//     quantised bytes and asks for compressed attributes: custom0/custom1 RGBA8,
//     custom2 two halves, positions float32x3.
//   * The far field's (render::make_lod_surface) is four float streams, a colour
//     that must not be quantised, a second UV set, and no index buffer.
//
// A usage alone does not say which carrier it is in (kUv is two halves for a chunk
// and two floats for a tile), so the FORMAT decides where the two can differ.

#include "render/render_device.hpp"

#include <godot_cpp/variant/array.hpp>

#include <cstdint>

namespace VoxelEngine {

// Fills `arrays` (resized to Mesh::ARRAY_MAX here) and `format` from `surface`.
// Returns false when the surface has no position stream with data and vertices:
// the server accepts that call and draws nothing, which would advance the slot's
// surface count and land every later material on the wrong index. A caller that
// gets false must not add a surface.
[[nodiscard]] bool build_surface_arrays(const render::SurfaceView& surface,
                                        godot::Array& arrays, int64_t& format);

} // namespace VoxelEngine
