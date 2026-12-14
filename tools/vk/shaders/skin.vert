#version 450

// The textured body's vertex stage: a world-space triangle or quad, its uv, the colour the
// CPU already lit it with, and which array the fragment stage reads.

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec3 in_colour;
layout(location = 3) in float in_layer;
layout(location = 4) in float in_source;

layout(push_constant) uniform Push {
    mat4 mvp;
} pc;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_colour;
layout(location = 2) out float v_layer;
layout(location = 3) out float v_source;

void main() {
    gl_Position = pc.mvp * vec4(in_pos, 1.0);
    v_uv = in_uv;
    v_colour = in_colour;
    v_layer = in_layer;
    v_source = in_source;
}
