#version 450

// -----------------------------------------------------------------------------
// V1's chunk fragment shader: the same stages as the engine's voxel_shader, cut
// down to what V1 has.
//
// Kept on purpose: the layer decode, the AO curve, the face-direction shade, and
// `max(block_light, sky_light)` -- because those are what make a chunk look like
// the game's chunk, and if the Vulkan path cannot reproduce them the seam is
// missing something.
// Not kept: emissive (the engine samples a second array; V1's array is the
// synthetic checker, so an emissive lookup would add magenta), fog, block noise,
// world bend, the player light and the mipmap bias. Each of those needs data or
// uniforms V1 does not have.
// -----------------------------------------------------------------------------

layout(location = 0) in vec4 v_light;
layout(location = 1) in vec4 v_material;
layout(location = 2) in vec2 v_uv;

// One layer per value a texture index byte can hold (see vk_texture.cpp).
layout(set = 0, binding = 0) uniform sampler2DArray u_textures;

layout(location = 0) out vec4 out_color;

// The material stream's third byte is one of six axis directions, encoded by
// `encode_normal_direction`: 0/1 = +Y/-Y, 2/3 = +X/-X, 4/5 = +Z/-Z.
vec3 decode_normal(float encoded) {
    int code = int(encoded * 255.0 + 0.5);
    if (code == 0) return vec3(0.0, 1.0, 0.0);
    if (code == 1) return vec3(0.0, -1.0, 0.0);
    if (code == 2) return vec3(1.0, 0.0, 0.0);
    if (code == 3) return vec3(-1.0, 0.0, 0.0);
    if (code == 4) return vec3(0.0, 0.0, 1.0);
    return vec3(0.0, 0.0, -1.0);
}

// Static directional darkening, the same numbers as the engine's shader: top 1.0,
// bottom 0.5, east/west 0.6, north/south 0.8.
float face_shade(vec3 normal) {
    if (abs(normal.y) > 0.9) {
        return normal.y > 0.0 ? 1.0 : 0.5;
    }
    return abs(normal.x) > abs(normal.z) ? 0.6 : 0.8;
}

void main() {
    // The texture index, as the byte it was written as.
    float layer = v_material.r * 255.0;
    vec4 texel = texture(u_textures, vec3(v_uv, layer));

    // Alpha cutout: what gives a plant's crossed planes their silhouette, and what
    // keeps a glass frame's holes open. Same threshold as the engine's pass.
    if (texel.a < 0.5) discard;

    // The AO curve, then the face shade, in the engine's order: applying the shade
    // first would double-process the corners.
    float raw_ao = v_material.g;
    float smooth_ao = pow(raw_ao, 1.35);
    float ao = mix(smooth_ao, raw_ao, 0.25) * face_shade(decode_normal(v_material.b));

    // Block light is rgb, sky light is a; the brighter of the two lights the face,
    // which is what stops a cave mouth from going black in daylight.
    vec3 block_light = v_light.rgb;
    vec3 sky_light = vec3(v_light.a);
    vec3 combined = max(block_light, sky_light);

    out_color = vec4(texel.rgb * combined * ao, 1.0);
}
