#version 450

#include "environment.glslinc"

// -----------------------------------------------------------------------------
// V1's chunk vertex shader: the engine's four streams, straight through.
//
// The layout is `render/render_device.hpp`'s, not this file's invention:
//   location 0  float32x3   position
//   location 1  unorm8x4    light:      r, g, b = block light, a = sky light
//   location 2  unorm8x4    material:   r = texture layer, g = ao,
//                                       b = face direction, a = emissive layer
//   location 3  half2       uv
// The bytes were written by `mesh_streams.hpp`'s `append_vertex`, and the
// channels mean exactly what `assets/shaders/voxel_shader.gdshader` reads out of
// CUSTOM0/CUSTOM1/CUSTOM2 -- the same data through a second renderer is the whole
// point of V1.
//
// `unorm8x4` arrives as a normalized float, not as `uvec4`: the engine declares
// the stream `kUnorm8x4`, so the pipeline's vertex format is
// R8G8B8A8_UNORM and Vulkan converts to [0,1] before the shader sees it.
// Multiplying by 255 in the fragment shader recovers the byte, which is what the
// engine's shader does too.
//
// THIS FILE ADDS ONE THING: the world position. A chunk mesh is built in its own
// space and placed by the drawable's transform, so `in_position` alone cannot tell
// the fragment stage how far a face is from the camera -- which is the whole of the
// fog. The drawable's translation arrives in the push constant as `chunk_origin`,
// and the fragment gets `in_position + origin`.
// -----------------------------------------------------------------------------

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_light;
layout(location = 2) in vec4 in_material;
layout(location = 3) in vec2 in_uv;

// The push constant, shared with the render device and the scene driver: the
// column-major model-view-projection (64 bytes, vertex stage), then the drawable's
// world translation as one vec4 (16 more). 80 bytes, inside Vulkan's guaranteed 128.
layout(push_constant) uniform Push {
    mat4 model_view_projection;
    vec4 chunk_origin;
} pc;

layout(location = 0) out vec4 v_light;
layout(location = 1) out vec4 v_material;
layout(location = 2) out vec2 v_uv;
layout(location = 3) out vec3 v_world;

void main() {
    v_light = in_light;
    v_material = in_material;
    v_uv = in_uv;
    v_world = in_position + pc.chunk_origin.xyz;
    // World Bend: past the bend's radius the ground curves away and lifts. With the amount at
    // zero this is the identity, so a run that never asks for it pays one comparison.
    const vec3 bent = horizon_world(bend_world(v_world, 0.0, 0.0));
    gl_Position = pc.model_view_projection * vec4(bent - pc.chunk_origin.xyz, 1.0);
}
