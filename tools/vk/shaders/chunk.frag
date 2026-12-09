#version 450

// -----------------------------------------------------------------------------
// V1's chunk fragment shader: the same stages as `assets/shaders/voxel_shader
// .gdshader`, cut down to what V1 has.
//
// Kept: the layer decode, the alpha cutout, the AO curve, the face-direction shade,
// the sky-light tint (which is `mix(1, warmth, intensity) * intensity * colour`),
// `max(block_light, sky_light)`, the AO tint, the darkness floor, and -- from
// `--env` on -- the whole FOG chain: the four modes, the height fog below sea
// level, the horizon term, the turbidity haze, the sun's forward scatter, the
// aerial perspective, the desaturation and the colour grade.
//
// Kept from the Shaders menu: the Noisy Blocks grain (block_noise.glslinc).
//
// Not kept yet, with what each needs: emissive (V1's array has no emissive layers),
// world bend and the horizon curve (both are Shaders-menu effects, off in the game's
// defaults), and the player and entity lights (V1 has no held item and no mobs).
// -----------------------------------------------------------------------------

#include "environment.glslinc"
#include "block_noise.glslinc"

layout(location = 0) in vec4 v_light;
layout(location = 1) in vec4 v_material;
layout(location = 2) in vec2 v_uv;
layout(location = 3) in vec3 v_world;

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

// The game's fog chain, in its order. See the header for what is kept; the mode the
// run uses is FogController's default (3, exponential).
vec3 apply_fog(vec3 lit_color, vec3 world_position, vec3 world_normal, vec3 view_direction,
               float fog_distance) {
    const float fog_begin = env.fog_color.w;
    const float fog_end = env.horizon_color.w;
    const float fog_density = env.zenith_color.w;
    const int fog_mode = int(env.daylight.z + 0.5);
    const float sky_intensity = env.sun_direction.w;
    const float sun_elevation = env.daylight.y;
    const vec3 sun_dir_norm = normalize(env.sun_direction.xyz);

    float fog_amount = 0.0;
    float dist_factor = 0.0;
    vec3 final_fog_color = aces_tonemap(env.fog_color.rgb);
    vec3 scatter = vec3(0.0);

    if (fog_mode > 0 && fog_density > 0.001) {
        float dist = max(fog_distance - fog_begin, 0.0);
        float fog_range = max(fog_end - fog_begin, 1.0);

        if (fog_mode == 1) {
            // Edge fog: linear from three quarters of the way out.
            float edge_start = fog_end * 0.75;
            float edge_range = max(fog_end - edge_start, 1.0);
            float edge_dist = max(fog_distance - edge_start, 0.0);
            fog_amount = clamp(edge_dist / edge_range, 0.0, 1.0);
            dist_factor = smoothstep(edge_start, fog_end, fog_distance);
        } else if (fog_mode == 2) {
            float x = clamp(dist / fog_range, 0.0, 1.0);
            fog_amount = x;
            dist_factor = smoothstep(fog_begin, fog_end, fog_distance);
        } else {
            float x = clamp(dist / fog_range, 0.0, 1.0);
            fog_amount = x * sqrt(x);
            fog_amount *= fog_density * 1.5;
            dist_factor = smoothstep(fog_begin, fog_end, fog_distance);
        }
        fog_amount = clamp(fog_amount, 0.0, 1.0);

        // Height fog below sea level, then the horizon band.
        float below_sea = max(env.camera.w - world_position.y, 0.0);
        float hf = below_sea * env.grade.w;
        float height_fog = hf / (1.0 + hf);
        height_fog *= dist_factor;
        fog_amount += height_fog * 0.5;

        float horizon = abs(view_direction.y);
        float h3 = 1.0 - horizon;
        h3 = h3 * h3 * h3;
        fog_amount += h3 * 0.18 * dist_factor;
        fog_amount = clamp(fog_amount, 0.0, 1.0);

        // Turbidity: the Rayleigh/Mie haze a dusty sky has.
        float haze = clamp(env.sky_light_color.w * 1.4 - 0.2, 0.0, 1.0);
        haze *= smoothstep(0.0, 0.35, sky_intensity);

        // The sun's forward scatter, which is what warms the fog at sunrise.
        float sun_dot = max(dot(view_direction, sun_dir_norm), 0.0);
        float sd2 = sun_dot * sun_dot;
        float sd4 = sd2 * sd2;
        float sd8 = sd4 * sd4;
        float sd16 = sd8 * sd8;
        float sd64 = sd16 * sd16;
        sd64 = sd64 * sd64;
        float sun_glow = sd4 * 0.25 + sd16 + sd64 * 0.4;

        scatter = env.sky_warmth.rgb * sun_glow * env.sky_warmth.w * sky_intensity;
        scatter *= dist_factor * (1.0 + haze * 0.4);
        final_fog_color += scatter * (1.0 - fog_amount) * 0.3;
    }

    // Aerial perspective: the fog tints distance before it covers it, so a far
    // hill loses its colour before it loses its shape.
    float aerial = fog_amount * fog_amount * env.grade.z;
    float luma = dot(lit_color, vec3(0.299, 0.587, 0.114));
    float tint_strength = aerial * (1.0 - luma * 0.6);
    float facing_sky = clamp(world_normal.y * 0.5 + 0.5, 0.0, 1.0);
    tint_strength *= mix(1.2, 0.8, facing_sky);
    vec3 scene_color = mix(lit_color, final_fog_color, tint_strength);

    vec3 final_color = mix(scene_color, final_fog_color, fog_amount);
    final_color += scatter * (1.0 - fog_amount) * 0.20;

    float desat = smoothstep(0.0, 1.0, fog_amount) * (1.0 - fog_amount) * 0.12;
    float lum = dot(final_color, vec3(0.299, 0.587, 0.114));
    final_color = mix(final_color, vec3(lum), desat);

    final_color = clamp(final_color, 0.0, 1.0);
    float l = dot(final_color, vec3(0.299, 0.587, 0.114));
    final_color = mix(vec3(l), final_color, env.grade.x);
    final_color = (final_color - 0.5) * env.grade.y + 0.5;
    return clamp(final_color, 0.0, 1.0);
}

void main() {
    // The texture index, as the byte it was written as.
    float layer = v_material.r * 255.0;
    vec4 texel = texture(u_textures, vec3(v_uv, layer));

    // Alpha cutout: what gives a plant's crossed planes their silhouette, and what
    // keeps a glass frame's holes open. Same threshold as the engine's pass.
    if (texel.a < 0.5) discard;

    // Noisy Blocks, added before any light touches the texel, so the grain is lit with
    // the block instead of glowing over it.
    texel.rgb += block_noise_delta(v_uv, layer);

    vec3 world_normal = decode_normal(v_material.b);

    // The AO curve, then the face shade, in the engine's order: applying the shade
    // first would double-process the corners.
    float raw_ao = v_material.g;
    float smooth_ao = pow(raw_ao, 1.35);
    float ao = mix(smooth_ao, raw_ao, 0.25);
    ao *= face_shade(world_normal);

    // The AO tint: a fully occluded face darkens toward the AO colour instead of
    // toward black. Its default is black, which is the same darkening.
    const vec3 ao_color = vec3(0.0);
    const float ao_strength = 1.0;
    float ao_amount = clamp((1.0 - ao) * ao_strength, 0.0, 1.0);
    vec3 ao_tint = mix(ao_color, vec3(1.0), 1.0 - ao_amount);

    // Block light is rgb, sky light is a. The sky term is the game's
    // `mix(1, warmth, intensity) * intensity * colour`, which is 1 at full day --
    // so a fully lit face shows its own texel and nothing above it.
    vec3 block_light = v_light.rgb;
    float sky_brightness = v_light.a * env.sun_direction.w;
    vec3 sky_temp = mix(vec3(1.0), env.sky_warmth.rgb, env.sun_direction.w);
    vec3 sky_contribution = sky_temp * sky_brightness * env.sky_light_color.rgb;
    vec3 combined_light = max(block_light, sky_contribution);

    vec3 lit_color = texel.rgb * combined_light * ao_tint;

    // The darkness floor: where no light reaches, the texel is tinted by the
    // darkness colour rather than going to nothing. Default black, so no change.
    const vec3 darkness_color = vec3(0.0);
    float light_amount = clamp(max(max(combined_light.r, combined_light.g),
                                   combined_light.b), 0.0, 1.0);
    lit_color += texel.rgb * darkness_color * (1.0 - light_amount);

    vec3 eye = env.camera.xyz;
    vec3 view_direction = v_world - eye;
    float fog_distance = length(view_direction);
    view_direction = fog_distance > 1.0e-4 ? view_direction / fog_distance : vec3(0.0, 0.0, 1.0);

    out_color = vec4(apply_fog(lit_color, v_world, world_normal, view_direction, fog_distance), 1.0);
}
