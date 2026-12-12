#version 450

// One flat colour per vertex, no texture and no light: an outline, a fill and a reticle
// are marks on the world, not surfaces in it. The alpha is the opacity row's.

layout(location = 0) in vec4 v_colour;
layout(location = 0) out vec4 out_colour;

void main() {
    // Picked as screen colours, and the scene view encodes on write.
    vec3 c = v_colour.rgb;
    c = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
    out_colour = vec4(c, v_colour.a);
}
