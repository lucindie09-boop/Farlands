#version 450

// The first-person hand's vertex stage: the vertices are already in view space, so the
// only transform is the projection the caller pushed.

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in float in_face;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 light;
    vec4 flags;
    vec4 finish;  // read by the fragment stage only; kept here so both blocks agree
} pc;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out float v_face;
layout(location = 2) out vec3 v_normal;

void main() {
    gl_Position = pc.mvp * vec4(in_pos, 1.0);
    v_uv = in_uv;
    v_face = in_face;
    v_normal = in_normal;
}
