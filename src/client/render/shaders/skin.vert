#version 450

// The textured body's vertex stage: a world-space triangle or quad, its uv, the colour the
// CPU already shaded it with, which array the fragment stage reads, and the cell's light --
// the item's `item_light`, rgb the block channels and a the sky channel through
// `kBlockBrightness`, computed on the CPU from the cell the primitive's middle is in.

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec3 in_colour;
layout(location = 3) in float in_layer;
layout(location = 4) in float in_source;
layout(location = 5) in vec4 in_light;

layout(push_constant) uniform Push {
    mat4 mvp;
} pc;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_colour;
layout(location = 2) out float v_layer;
layout(location = 3) out float v_source;
layout(location = 4) out vec4 v_light;
layout(location = 5) out vec3 v_world;
// The streamed path has no per-body record, so its primitives carry no flash: the
// CPU tints them instead (`mob_shade::hit_tint`). Always 0 here.
layout(location = 6) out float v_flash;

void main() {
    gl_Position = pc.mvp * vec4(in_pos, 1.0);
    v_uv = in_uv;
    v_colour = in_colour;
    v_layer = in_layer;
    v_source = in_source;
    v_light = in_light;
    v_world = in_pos;
    v_flash = 0.0;
}
