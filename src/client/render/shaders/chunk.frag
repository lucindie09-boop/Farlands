#version 450

// -----------------------------------------------------------------------------
// V1's chunk fragment shader: the terrain's shading stages.
//
// Drawn: the layer decode, the alpha cutout, the AO curve, the face-direction shade,
// the sky-light tint (which is `mix(1, warmth, intensity) * intensity * colour`),
// `max(block_light, sky_light)`, the AO tint, the darkness floor, and -- from
// `--env` on -- the whole FOG chain: the four modes, the height fog below sea
// level, the horizon term, the turbidity haze, the sun's forward scatter, the
// aerial perspective, the desaturation and the colour grade.
//
// Drawn as well: the Noisy Blocks grain (block_noise.glslinc).
//
// Drawn as well: the moving entity lights (`entity_light` in environment.glslinc), which a
// torch in a body's offhand feeds.
//
// Drawn as well: the held item's glow on the world (`held_item_glow`), which joins the block
// and sky terms the way a carried light joins them.
//
// Not here: world bend and the horizon curve, which move vertices and so live in the
// vertex shaders (`environment.glslinc`'s `bend_world` and `horizon_world`).
// -----------------------------------------------------------------------------

#include "environment.glslinc"
#include "block_noise.glslinc"
#include "fog.glslinc"

layout(location = 0) in vec4 v_light;
layout(location = 1) in vec4 v_material;
layout(location = 2) in vec2 v_uv;
layout(location = 3) in vec3 v_world;

// One layer per value a texture index byte can hold (see vk_texture.cpp). Binding 1 is
// the emissive array, layer 0 black: what the block glows with, not what it looks like.
// Binding 2 is the baked-model array (data/block_models.json): a vertex whose
// material byte's high bit is set samples it instead -- the flag mesh_streams.hpp
// packs from Vertex::normal_pad, and the six direction codes live below it.
layout(set = 0, binding = 0) uniform sampler2DArray u_textures;
layout(set = 0, binding = 1) uniform sampler2DArray u_emissive;
layout(set = 0, binding = 2) uniform sampler2DArray u_model_textures;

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

// The material byte's two halves: the low seven bits are the normal's direction
// code, the high bit marks a baked-model vertex (the campfire's), whose texture
// byte indexes the 64 px model array rather than the 16 px block one.
vec3 decode_material_normal(float encoded, out bool model_face) {
    float raw = encoded * 255.0;
    model_face = raw >= 128.0;
    return decode_normal(model_face ? (raw - 128.0) / 255.0 : encoded);
}

// Static directional darkening: top 1.0,
// bottom 0.5, east/west 0.6, north/south 0.8.
float face_shade(vec3 normal) {
    if (abs(normal.y) > 0.9) {
        return normal.y > 0.0 ? 1.0 : 0.5;
    }
    return abs(normal.x) > abs(normal.z) ? 0.6 : 0.8;
}

void main() {
    // The texture index, as the byte it was written as -- and the material byte's
    // high bit, decoded once here because it picks WHICH array the index names.
    float layer = v_material.r * 255.0;
    bool model_face = false;
    vec3 world_normal = decode_material_normal(v_material.b, model_face);
    // Textures off is the generator's magenta-and-black checker, the fallback:
    // four cells across a tile, so the picture still shows where the block is.
    vec4 texel;
    if (env.effects.w < 0.5) {
        vec2 cell = floor(v_uv * 4.0);
        texel = mod(cell.x + cell.y, 2.0) < 0.5 ? vec4(1.0, 0.0, 1.0, 1.0)
                                                : vec4(0.0, 0.0, 0.0, 1.0);
    } else {
        texel = model_face ? texture(u_model_textures, vec3(v_uv, layer))
                           : texture(u_textures, vec3(v_uv, layer));
    }

    // Alpha cutout: what gives a plant's crossed planes their silhouette, and what
    // keeps a glass frame's holes open. Same threshold the terrain's other passes use.
    if (texel.a < 0.5) discard;

    // Noisy Blocks, added before any light touches the texel, so the grain is lit with
    // the block instead of glowing over it.
    texel.rgb += block_noise_delta(v_uv, layer);

    // The AO curve, then the face shade, in the lighting order: applying the shade
    // first would double-process the corners.
    float raw_ao = v_material.g;
    float smooth_ao = pow(raw_ao, 1.35);
    float ao = mix(smooth_ao, raw_ao, 0.25);
    ao *= face_shade(world_normal);

    // The AO tint: a fully occluded face darkens toward the AO colour instead of
    // toward black. Its default is black, which is the same darkening. Both numbers are
    // the Advanced Rendering page's rows, so a run reads them from the frame's block.
    vec3 ao_color = env.ao.rgb;
    float ao_strength = env.ao.w;
    float ao_amount = clamp((1.0 - ao) * ao_strength, 0.0, 1.0);
    vec3 ao_tint = mix(ao_color, vec3(1.0), 1.0 - ao_amount);

    // Block light is rgb, sky light is a. The sky term is
    // `mix(1, warmth, intensity) * intensity * colour`, which is 1 at full day --
    // so a fully lit face shows its own texel and nothing above it.
    vec3 block_light = v_light.rgb;
    float sky_brightness = v_light.a * env.sun_direction.w;
    vec3 sky_temp = mix(vec3(1.0), env.sky_warmth.rgb, env.sun_direction.w);
    vec3 sky_contribution = sky_temp * sky_brightness * env.sky_light_color.rgb;
    // The moving lights join the block and sky terms the same way: a
    // torch's pool is a light like any other, so the brightest of the three wins.
    vec3 combined_light = max(max(block_light, sky_contribution), entity_light(v_world));
    // The held item's own light: a torch in the player's hand lights the ground it is carried over.
    combined_light = max(combined_light, held_item_glow(v_world));
    // And the glow that follows the player.
    combined_light = max(combined_light, player_light_glow(v_world));

    vec3 lit_color = texel.rgb * combined_light * ao_tint;

    // The darkness floor: where no light reaches, the texel is tinted by the
    // darkness colour rather than going to nothing. Default black, so no change.
    vec3 darkness_color = env.darkness.rgb;
    float light_amount = clamp(max(max(combined_light.r, combined_light.g),
                                   combined_light.b), 0.0, 1.0);
    lit_color += texel.rgb * darkness_color * (1.0 - light_amount);

    vec3 eye = env.camera.xyz;
    vec3 view_direction = v_world - eye;
    float fog_distance = length(view_direction);
    view_direction = fog_distance > 1.0e-4 ? view_direction / fog_distance : vec3(0.0, 0.0, 1.0);

    // The glow: the material stream's last byte is the emissive layer, sampled at the
    // same uv as the block's own art. It is added whole, unlit and unfogged.
    const float emissive_layer = v_material.a * 255.0;
    vec3 emissive = texture(u_emissive, vec3(v_uv, emissive_layer)).rgb;

    out_color = vec4(apply_fog(lit_color, v_world, world_normal, view_direction, fog_distance,
                               emissive),
                     1.0);
}
