#version 450

// -----------------------------------------------------------------------------
// The sky: the port of the game's own sky shader
// (`src/render/sky_controller.hpp`, `SKY_SHADER_SRC`).
//
// Kept, in the game's order: the horizon-to-zenith grade for the day and the night
// side separately (so the day picker cannot tint the night), the turbidity haze, the
// sun's two glow lobes widened by that haze, the atmospheric extinction that dims a
// low sun, the sun's DISC, and the stars.
//
// Kept as well: the MOON, opposite the sun, with its phase's terminator and its halo, dimmed
// by the day the way the game's `moon_dim` is (`src/render/sky_controller.hpp:108-120`).
//
// Not kept: the sun's, the moon's and the stars' TEXTURES. Each is a sprite the game loads
// from `assets/textures/atmosphere` (sun.png, north_star.png, and sun.png again for the moon);
// V1 draws the two discs from the sun's own colour and the stars from the game's placement
// hash. Binding those images needs the sky pass's own descriptor set, which is `vk_sky.cpp`'s
// and not this file's.
// -----------------------------------------------------------------------------

#include "environment.glslinc"

layout(location = 0) in vec2 v_ndc;

layout(push_constant) uniform Push {
    vec4 forward;     // xyz forward, w tan(fov_y / 2)
    vec4 view_right;  // xyz right * tan * aspect
    vec4 view_up;     // xyz up * tan
} pc;

layout(location = 0) out vec4 out_color;

// The game's star placement hash.
float hash3(vec3 p) {
    return fract(sin(dot(p, vec3(12.9898, 78.233, 45.543))) * 43758.5453);
}

void main() {
    // NDC y is DOWN in Vulkan, so the top of the frame is -1 and the world's up is
    // the negative of it. Getting this backwards is a sky with its horizon at the
    // top, which is why it is written out.
    vec3 dir = normalize(pc.forward.xyz + v_ndc.x * pc.view_right.xyz
                         - v_ndc.y * pc.view_up.xyz);

    const vec3 sun_fwd = normalize(env.sun_direction.xyz);
    const float sun_elevation = sun_fwd.y;
    const float sun_dot = max(dot(dir, sun_fwd), 0.0);
    const float blend = env.daylight.x;
    const float turbidity = env.sky_light_color.w;

    // Turbidity widens the sun's glow.
    float haze = clamp(turbidity * 1.4 - 0.2, 0.0, 1.0);
    haze *= smoothstep(0.0, 0.35, blend);

    // Day and night grade from their own live horizon to the same zenith.
    float day_up = smoothstep(0.0, 0.65, max(dir.y, 0.0));
    vec3 day_sky = mix(env.horizon_color.rgb, env.zenith_color.rgb, day_up);
    float night = 1.0 - blend;
    vec3 night_horizon = vec3(0.0);
    vec3 night_sky = mix(night_horizon, env.zenith_color.rgb, day_up);
    vec3 base_sky = mix(day_sky, night_sky, night);

    // The sun's glow, widened by the haze, then dimmed by the air it shines through.
    float sun_glow_w = mix(1.0, 2.2, haze);
    float sun_glow = pow(sun_dot, 20.0) * 0.04 + pow(sun_dot, 60.0 / sun_glow_w) * 0.08;
    float sun_vis = smoothstep(-0.08, 0.08, sun_elevation);
    float sun_extinction = mix(0.35, 1.0, smoothstep(0.0, 0.85, sun_elevation));
    base_sky += vec3(1.0) * sun_glow * sun_vis * sun_extinction;

    // The disc. The game's is a textured quad 0.13 across in its own tangent basis;
    // this one is the same angular size, soft at the edge, in the sun's own warm
    // colour. `get_sun_color()` warms from cream at the zenith to orange at the
    // horizon, so the low sun is the orange one.
    {
        const vec3 warm_sun = vec3(1.0, 0.60, 0.18);
        const vec3 zenith_sun = vec3(1.0, 0.85, 0.60);
        float horizon_factor = clamp(1.0 - abs(sun_elevation) * 2.0, 0.0, 1.0);
        vec3 sun_color = mix(zenith_sun, warm_sun, horizon_factor * horizon_factor);
        float disc = smoothstep(0.99993, 0.99997, sun_dot);
        base_sky += sun_color * disc * 2.0 * sun_vis * sun_extinction;
    }

    // The moon: the same disc as the sun's, at the opposite direction, with its phase's
    // terminator and the game's halo. Its lit fraction is 0.5 * (1 - cos(2*pi*phase)), so 0 and
    // 1 are a new moon and 0.5 is full; the terminator is drawn as a straight edge across the
    // orb, which at this size reads as the crescent the texture would show.
    {
        const vec3 moon_fwd = -sun_fwd;
        const float moon_dot = dot(dir, moon_fwd);
        const float moon_vis = smoothstep(-0.08, 0.08, moon_fwd.y);
        if (moon_dot > 0.0 && moon_vis > 0.0) {
            const vec3 up_ref = abs(moon_fwd.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
            const vec3 moon_right = normalize(cross(moon_fwd, up_ref));
            const vec3 moon_up = cross(moon_right, moon_fwd);
            // The orb is 0.13 across in its own tangent basis, the game's angular size.
            const vec2 orb = vec2(dot(dir, moon_right), dot(dir, moon_up)) / moon_dot / 0.13 + 0.5;
            const float radius = length(orb - 0.5);
            const float disc = 1.0 - smoothstep(0.46, 0.5, radius);
            const float phase = clamp(env.sky_extra.z, 0.0, 1.0);
            const float fraction = 0.5 * (1.0 - cos(6.28318530718 * phase));
            const float edge = 0.5 - fraction;
            const float lit = smoothstep(edge - 0.04, edge + 0.04, orb.x);
            // The day washes it out; the game's own moon_dim is 1 - blend * 0.75.
            const float moon_dim = 1.0 - blend * 0.75;
            const vec3 moon_tint = vec3(0.92, 0.93, 0.88);
            const float halo = exp(-radius * 5.0) * 0.02;
            base_sky += (moon_tint * (disc * lit * 1.5) + vec3(halo)) * moon_vis * moon_dim;
        }
    }

    // Stars: the game's hash puts them on a 100-cell grid of directions and fades
    // them in as the night does. Without the star texture each is a soft white dot.
    float star_vis = 1.0 - smoothstep(0.3, 0.8, blend);
    if (star_vis > 0.001 && dir.y > -0.05) {
        vec3 cell = floor(dir * 100.0);
        float h = hash3(cell);
        if (h > 0.997) {
            vec3 offset = vec3(
                fract(sin(dot(cell + vec3(1.0, 0.0, 0.0), vec3(12.9898, 78.233, 45.543))) * 43758.5453),
                fract(sin(dot(cell + vec3(0.0, 1.0, 0.0), vec3(43.123, 21.789, 98.765))) * 43758.5453),
                fract(sin(dot(cell + vec3(0.0, 0.0, 1.0), vec3(65.432, 34.567, 12.345))) * 43758.5453)
            ) - 0.5;
            vec3 star_dir = normalize(cell + offset);
            float size = 0.002 + h * 0.003;
            if (length(dir - star_dir) < size) {
                base_sky += vec3(0.95) * star_vis * 2.0;
            }
        }
    }

    base_sky = aces_tonemap(base_sky * env.daylight.w);
    out_color = vec4(max(base_sky, vec3(0.0)), 1.0);
}
