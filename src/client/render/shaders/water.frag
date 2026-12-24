#version 450

// -----------------------------------------------------------------------------
// The water surface: the port of `assets/shaders/voxel_shader_water.gdshader`.
//
// Kept, in the game's order: the texture FLOW (the AO byte of a liquid vertex carries a
// packed direction and strength, and the surface's texel coordinate drifts along it with
// the clock), the liquid's own grain, the sky light with no AO (a liquid has no corners
// to occlude), the shimmer term, the ambient sky add, the sun's glint on water only, the
// whole fog chain shared with the terrain, and the ALPHA that makes it water: the
// game's 0.85 base with a view-angle fade at the shoreline, restored to opaque a few
// blocks out so looking across a lake does not fade it to nothing.
//
// Not kept here: world bend and the horizon curve, which move vertices and so live in the
// vertex shaders (`environment.glslinc`'s `bend_world` and `horizon_world`). The game's water
// shader takes the player's held light and the moving entity lights as well as the terrain
// does, so both are added here too, and the darkness floor with them.
// -----------------------------------------------------------------------------

#include "environment.glslinc"
#include "block_noise.glslinc"
#include "fog.glslinc"

layout(location = 0) in vec4 v_light;
layout(location = 1) in vec4 v_material;
layout(location = 2) in vec2 v_uv;
layout(location = 3) in vec3 v_world;

layout(set = 0, binding = 0) uniform sampler2DArray u_textures;

layout(location = 0) out vec4 out_color;

vec3 decode_normal(float encoded) {
    int code = int(encoded * 255.0 + 0.5);
    if (code == 0) return vec3(0.0, 1.0, 0.0);
    if (code == 1) return vec3(0.0, -1.0, 0.0);
    if (code == 2) return vec3(1.0, 0.0, 0.0);
    if (code == 3) return vec3(-1.0, 0.0, 0.0);
    if (code == 4) return vec3(0.0, 0.0, 1.0);
    return vec3(0.0, 0.0, -1.0);
}

// The game's own water look: `water_color.a` is the 0.85 base alpha, the fade softens
// only the seam at the shore, and lava is opaque where water is translucent.
const float WATER_ALPHA = 0.85;
const float WATER_EDGE_FADE = 0.3;
const float LAVA_ALPHA = 1.0;

void main() {
    const float layer = v_material.r * 255.0;
    const vec3 world_normal = decode_normal(v_material.b);

    // Texture flow. The AO byte on a liquid vertex carries a packed flow direction
    // instead of occlusion: high nibble = direction (1..8 across the top face,
    // clockwise from north; 9 = down a side face; 0 = still), low nibble = strength.
    float flow_packed = floor(v_material.g * 255.0 + 0.5);
    float flow_dir = floor(flow_packed / 16.0);
    float flow_strength = fract(flow_packed / 16.0) * 16.0 / 15.0;
    vec2 flow_vec = vec2(0.0);
    if (flow_dir > 0.5 && flow_dir < 8.5) {
        // The offset shifts the SAMPLING point, so the texture drifts the other way;
        // top-face UVs run u = +X and v = -Z, which is why the signs are asymmetric.
        float a = (flow_dir - 1.0) * 1.5707963 / 2.0;
        flow_vec = vec2(-sin(a), -cos(a));
    } else if (flow_dir > 8.5) {
        flow_vec = vec2(0.0, -1.0);  // down a side face (UV v runs down the wall)
    }
    const float time = env.effects.z;
    vec2 water_uv = v_uv + flow_vec * time * 0.12 * flow_strength;
    vec4 texel = texture(u_textures, vec3(water_uv, layer));

    // The liquid's own grain travels with its flow: the grain is part of the texture.
    texel.rgb += block_noise_delta(water_uv, layer);

    // No AO: a liquid is always drawn unoccluded, which is the game's own note.
    vec3 lit_color = texel.rgb;

    // The sky term, as on the terrain.
    float sky_brightness = v_light.a * env.sun_direction.w;
    vec3 sky_temp = mix(vec3(1.0), env.sky_warmth.rgb, env.sun_direction.w);
    vec3 sky_contribution = sky_temp * sky_brightness * env.sky_light_color.rgb;
    vec3 combined_light = max(v_light.rgb, sky_contribution);

    // The held item's glow and the moving entity lights: the game's water material was once left
    // out of the player-light push and liquids rendered black beside lit ground, so a light the
    // terrain gets is a light the water gets (`voxel_shader_water.gdshader`'s own note).
    combined_light = max(combined_light, held_item_glow(v_world));
    combined_light = max(combined_light, entity_light(v_world));
    combined_light = max(combined_light, player_light_glow(v_world));

    lit_color *= combined_light;

    // 1 = water, 2 = lava, 3 = acid. Only water is shiny: lava and acid are matte, so
    // the shimmer and the glint skip them entirely.
    float fluid_kind = floor(v_material.a * 255.0 + 0.5);
    float is_water_kind = step(0.5, fluid_kind) * step(fluid_kind, 1.5);

    // The surface's shimmer: two sine bands crossing, ridden on the light.
    float shimmer = sin(v_world.x * 12.0 + v_world.z * 8.0) * 0.5 + 0.5;
    shimmer *= sin(v_world.x * 7.0 - v_world.z * 11.0 + 1.5) * 0.5 + 0.5;
    lit_color *= 1.0 + shimmer * 0.10 * is_water_kind;

    // The ambient sky add, gated by THIS surface's sky light so buried water stays dark.
    lit_color += env.sky_light_color.rgb * sky_brightness * 0.06;

    // The sun's glint: the tight mirror hotspot, not the broad lobe the game removed
    // because it put a milky sheen over almost every angle.
    vec3 eye = env.camera.xyz;
    vec3 view_direction = v_world - eye;
    float fog_distance = length(view_direction);
    view_direction = fog_distance > 1.0e-4 ? view_direction / fog_distance : vec3(0.0, 0.0, 1.0);
    vec3 reflect_dir = reflect(normalize(view_direction), world_normal);
    float spec_angle = max(dot(reflect_dir, normalize(env.sun_direction.xyz)), 0.0);
    float glint = pow(spec_angle, 90.0) * 0.9 + pow(spec_angle, 20.0) * 0.08;
    glint *= max(sky_brightness, 0.05) * is_water_kind;
    lit_color += vec3(1.0) * glint;

    // The darkness floor, as on the terrain: a face the light cannot reach falls to this tint
    // instead of to black, and the game's water material has the same term.
    float light_amount = clamp(max(max(combined_light.r, combined_light.g), combined_light.b),
                               0.0, 1.0);
    lit_color += texel.rgb * env.darkness.rgb * (1.0 - light_amount);

    // No emissive term: the game's water material does not sample the emissive array. The fog
    // scatter is consumed inside `apply_fog` (`env.sky_warmth.w`, the game's `fog_scatter`), so
    // the water is warmed by the same sun the terrain is.
    vec3 final_color = apply_fog(lit_color, v_world, world_normal, view_direction, fog_distance,
                                 vec3(0.0));

    // The alpha: the view-angle fade softens the seam at the shoreline, and past a few
    // blocks the water is opaque again so open water does not fade to nothing.
    float view_angle = abs(dot(view_direction, world_normal));
    float near_edge_fade = smoothstep(0.0, WATER_EDGE_FADE, view_angle);
    float distance_restore = smoothstep(1.0, 6.0, fog_distance);
    float edge_fade = mix(near_edge_fade, 1.0, distance_restore);
    float alpha = WATER_ALPHA * edge_fade;
    alpha = mix(alpha, LAVA_ALPHA, step(1.5, fluid_kind) * step(fluid_kind, 2.5));
    // Full fog hides the surface, so its alpha has nothing left to soften.
    float fog_amount = 0.0;
    if (env.zenith_color.w > 0.001) {
        float range = max(env.horizon_color.w - env.fog_color.w, 1.0);
        float x = clamp((fog_distance - env.fog_color.w) / range, 0.0, 1.0);
        fog_amount = int(env.daylight.z + 0.5) == 3 ? clamp(x * sqrt(x) * env.zenith_color.w * 1.5,
                                                          0.0, 1.0)
                                                    : x;
    }
    out_color = vec4(final_color, mix(alpha, 1.0, fog_amount));
}
