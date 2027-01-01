#version 450
// Depth only, with the terrain's alpha cutout: without it every leaf block is a solid
// cube to the sun and a canopy lets no shafts through. Layer decode as in chunk.frag.

layout(set = 0, binding = 0) uniform sampler2DArray u_textures;
layout(set = 0, binding = 2) uniform sampler2DArray u_model_textures;

layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec2 v_material;

void main() {
    const vec3 at = vec3(v_uv, v_material.x * 255.0);
    const bool model_face = v_material.y * 255.0 >= 127.5;
    const float alpha = model_face ? texture(u_model_textures, at).a : texture(u_textures, at).a;
    if (alpha < 0.5) discard;
}
