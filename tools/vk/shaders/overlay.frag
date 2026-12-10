#version 450

// One flat colour per vertex, no texture and no light: an outline, a fill and a reticle
// are marks on the world, not surfaces in it. The alpha is the opacity row's.

layout(location = 0) in vec4 v_colour;
layout(location = 0) out vec4 out_colour;

void main() {
    out_colour = v_colour;
}
