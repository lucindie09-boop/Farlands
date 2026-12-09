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
// Not kept: the sun, moon and star TEXTURES. Each is a sprite the game loads from
// assets/textures (sun_texture, star_texture); V1 has no PNG decoder and no asset
// pipeline, so the disc is drawn from the sun's own colour and the stars from the
// hash the game uses to place them. The moon is left out for now; it is the same
// disc with the opposite direction and a dimmer tint.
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
