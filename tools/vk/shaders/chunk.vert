#version 450

// The extensions and the pull fetch come first: #extension directives must
// precede every declaration, including the environment block's.
#include "vertex_fetch.glslinc"
#include "environment.glslinc"

// -----------------------------------------------------------------------------
// V1's chunk vertex shader: the engine's four streams, pulled per draw.
//
// The layout is `render/render_device.hpp`'s, not this file's invention:
//   stream 0  float32x3   position
//   stream 1  unorm8x4    light:      r, g, b = block light, a = sky light
//   stream 2  unorm8x4    material:   r = texture layer, g = ao,
//                                     b = face direction, a = emissive layer
//   stream 3  half2       uv
// The bytes were written by `mesh_streams.hpp`'s `append_vertex`, and the
// channels mean exactly what `assets/shaders/voxel_shader.gdshader` reads out of
// CUSTOM0/CUSTOM1/CUSTOM2 -- the same data through a second renderer is the whole
// point of V1. `vertex_fetch.glslinc` decodes them; there is no vertex input
// state because the surface's streams are fetched through device addresses.
//
// `unorm8x4` arrives as a normalized float, not as `uvec4`: the stream format
// is unorm, so `unpackUnorm4x8` in the fetch recovers the same [0,1] the
// pipeline's vertex format used to convert to. Multiplying by 255 in the
// fragment shader recovers the byte, which is what the engine's shader does too.
//
// THIS FILE ADDS ONE THING: the world position. A chunk mesh is built in its own
// space and placed by the drawable's transform, so the position alone cannot
// tell the fragment stage how far a face is from the camera -- which is the whole
// of the fog. The transform's translation arrives in the parameter block as the
// draw's `origin`, and the fragment gets `position + origin`.
// -----------------------------------------------------------------------------

layout(location = 0) out vec4 v_light;
layout(location = 1) out vec4 v_material;
layout(location = 2) out vec2 v_uv;
layout(location = 3) out vec3 v_world;

void main() {
    vec3 in_position;
    vec4 in_light;
    vec4 in_material;
    vec2 in_uv;
    vec3 origin;
    pull_vertex(in_position, in_light, in_material, in_uv, origin);
    v_light = in_light;
    v_material = in_material;
    v_uv = in_uv;
    v_world = in_position + origin;
    // World Bend: past the bend's radius the ground curves away and lifts. With the amount at
    // zero this is the identity, so a run that never asks for it pays one comparison.
    const vec3 bent = horizon_world(bend_world(v_world, 0.0, 0.0));
    gl_Position = env.view_projection * vec4(bent, 1.0);
}
