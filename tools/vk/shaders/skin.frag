#version 450

// The textured body's fragment stage. `source` 0 reads the skin atlas at the vertex's layer,
// 1 reads the world's block array (a held block or an item sprite), 2 is the plain colour a
// face falls back to. Alpha under the game's 0.5 cutout is discarded.

layout(set = 0, binding = 0) uniform sampler2DArray skins;
layout(set = 0, binding = 1) uniform sampler2DArray blocks;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_colour;
layout(location = 2) in float v_layer;
layout(location = 3) in float v_source;

layout(location = 0) out vec4 out_colour;

void main() {
    vec4 texel;
    if (v_source < 0.5) {
        texel = texture(skins, vec3(v_uv, v_layer));
    } else if (v_source < 1.5) {
        texel = texture(blocks, vec3(v_uv, v_layer));
    } else {
        texel = vec4(1.0);
    }
    if (texel.a < 0.5) discard;
    out_colour = vec4(texel.rgb * v_colour, 1.0);
}
