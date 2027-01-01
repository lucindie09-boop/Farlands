#version 450
// The god rays' sun shadow map: the chunk surfaces again, seen from the sun.

#include "vertex_fetch.glslinc"

layout(push_constant) uniform Push {
    mat4 light_matrix;  // world to the sun's clip space, orthographic
} push;

layout(location = 0) out vec2 v_uv;
layout(location = 1) flat out vec2 v_material;  // texture layer byte, direction byte

void main() {
    vec3 position;
    vec4 light;
    vec4 material;
    vec2 uv;
    vec3 origin;
    pull_vertex(position, light, material, uv, origin);
    v_uv = uv;
    v_material = material.rb;
    gl_Position = push.light_matrix * vec4(position + origin, 1.0);
}
