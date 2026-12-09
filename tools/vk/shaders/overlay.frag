#version 450

// One flat colour per vertex, no texture and no light: an outline and a reticle are
// marks on the world, not surfaces in it.

layout(location = 0) in vec3 v_colour;
layout(location = 0) out vec4 out_colour;

void main() {
    out_colour = vec4(v_colour, 1.0);
}
