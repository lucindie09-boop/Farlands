#version 450

// A UI vertex arrives in pixels with y down; this turns it into clip space for a
// screen the push constant carries. No view matrix, no depth: the UI is over the
// world and behind nothing.

layout(push_constant) uniform Push {
    vec2 screen;   // width, height in pixels
    vec2 pad;
} pc;

layout(location = 0) in vec2 in_position;   // pixels, y down
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_colour;     // unorm8
layout(location = 3) in uvec4 in_extra;     // x = layer, y = mode

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_colour;
layout(location = 2) flat out uvec2 v_extra;
// The pixel position, so a pattern the fragment draws (the transparency checker) is anchored to
// the screen and not to the quad: a quad cut into slices keeps one continuous pattern.
layout(location = 3) out vec2 v_px;

void main() {
    v_uv = in_uv;
    v_colour = in_colour;
    v_extra = in_extra.xy;
    v_px = in_position;
    // Vulkan's clip space has +Y DOWN and the framebuffer is not flipped here, so a
    // pixel y measured downward maps straight through: y = 0 is the top row.
    const vec2 ndc = vec2(in_position.x / pc.screen.x * 2.0 - 1.0,
                          in_position.y / pc.screen.y * 2.0 - 1.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
}
