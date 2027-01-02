#version 450

// -----------------------------------------------------------------------------
// The sky.
//
// Every block below is in the sky's order and with its numbers: the
// horizon-to-zenith grade for the day and the night side separately (so the day picker cannot
// tint the night), the turbidity haze, the sun's two glow lobes widened by that haze, the
// atmospheric extinction that dims a low sun, the TEXTURED sun, the TEXTURED moon opposite it,
// the textured stars, and the north star.
//
// The two textures are `assets/textures/atmosphere/sun.png` (the sun, and the moon again)
// and `north_star.png` (every star, and the north star itself). They
// arrive in set 0, binding 0 and 1: the sun is
// `filter_nearest`, the stars take the default.
//
// The sky's uniforms map onto the environment buffer one for one:
//   blend           -> env.daylight.x        exposure        -> env.daylight.w
//   sun_direction   -> env.sun_direction.xyz day_horizon     -> env.day_horizon_color.rgb
//   night_horizon   -> env.night_horizon_color.rgb, zenith    -> env.zenith_color.rgb
//   sky_turbidity   -> env.sky_light_color.w TIME            -> env.effects.z (frame seconds)
//   moon_phase      -> env.sky_extra.z (declared and carried but never read, so neither does
//                      this shader)
//
// The dawn/dusk band reads three more: the sun's elevation off daylight.y, its
// warm colour off sun_warmth.rgb, and the sun's own direction off sun_direction.
// -----------------------------------------------------------------------------

#include "environment.glslinc"

layout(location = 0) in vec2 v_ndc;

layout(push_constant) uniform Push {
    vec4 forward;     // xyz forward, w tan(fov_y / 2)
    vec4 view_right;  // xyz right * tan * aspect
    vec4 view_up;     // xyz up * tan
} pc;

// Set 0: the sky's own two images. Binding 0 is the sun's, sampled nearest, and binding 1 the
// stars', which take the default filter.
layout(set = 0, binding = 0) uniform sampler2D sun_texture;
layout(set = 0, binding = 1) uniform sampler2D star_texture;

layout(location = 0) out vec4 out_color;

float hash3(vec3 p) {
    return fract(sin(dot(p, vec3(12.9898, 78.233, 45.543))) * 43758.5453);
}

void main() {
    // NDC y is DOWN in Vulkan, so the top of the frame is -1 and the world's up is
    // the negative of it. Getting this backwards is a sky with its horizon at the
    // top, which is why it is written out.
    const vec3 dir = normalize(pc.forward.xyz + v_ndc.x * pc.view_right.xyz
                               - v_ndc.y * pc.view_up.xyz);

    const float blend = env.daylight.x;
    const float exposure = env.daylight.w;
    const vec3 sun_fwd = normalize(env.sun_direction.xyz);
    const float sun_elevation = sun_fwd.y;
    const float sun_dot = max(dot(dir, sun_fwd), 0.0);
    const float sky_turbidity = env.sky_light_color.w;

    // Turbidity widens the sun's glow.
    float haze = clamp(sky_turbidity * 1.4 - 0.2, 0.0, 1.0);
    haze *= smoothstep(0.0, 0.35, blend);

    // Day and night grade from their own live horizon to the zenith. Keeping the two uniforms
    // separate means the day picker cannot tint the night side.
    float day_up = smoothstep(0.0, 0.65, max(dir.y, 0.0));
    vec3 day_sky = mix(env.day_horizon_color.rgb, env.zenith_color.rgb, day_up);
    float night = 1.0 - blend;
    float night_up = smoothstep(0.0, 0.65, max(dir.y, 0.0));
    vec3 night_sky = mix(env.night_horizon_color.rgb, env.zenith_color.rgb, night_up);
    vec3 base_sky = mix(day_sky, night_sky, night);

    // Dawn/dusk band: a warm glow hugging the horizon around the sun's
    // azimuth, strongest while the sun sits near the horizon. The fog tints
    // toward the same colour with the same function, so the horizon cannot
    // show an orange sky over a neutral fog.
    const float band = dawn_dusk_band(dir);
    if (band > 0.0) {
        base_sky = mix(base_sky, env.sun_warmth.rgb * 1.2, clamp(band * 0.55, 0.0, 0.85));
    }

    // Sun glow widens with turbidity.
    float sun_glow_w = mix(1.0, 2.2, haze);
    float sun_glow = pow(sun_dot, 20.0) * 0.04 + pow(sun_dot, 60.0 / sun_glow_w) * 0.08;
    float sun_vis = smoothstep(-0.08, 0.08, sun_elevation);
    // Atmospheric extinction: a low sun is seen through more air, so its disc and glow are
    // dimmed through the band above the horizon.
    float sun_extinction = mix(0.35, 1.0, smoothstep(0.0, 0.85, sun_elevation));
    base_sky += vec3(1.0) * sun_glow * sun_vis * sun_extinction;

    // The sky's own tangent basis for both bodies: right off the world's up and a nudge, then
    // up off that.
    vec3 sun_right = normalize(cross(vec3(0.0, 1.0, 0.0), sun_fwd + vec3(0.001, 0.0, 0.0)));
    vec3 sun_up_vec = cross(sun_fwd, sun_right);

    // Sun, from its texture: a quad 0.13 across in that basis.
    if (dot(dir, sun_fwd) > 0.0 && sun_vis > 0.0) {
        vec2 suv = vec2(dot(dir, sun_right), dot(dir, sun_up_vec)) / dot(dir, sun_fwd);
        vec2 tex_uv = suv / 0.13 + 0.5;
        float edge = 1.0 - smoothstep(0.0, 0.04, min(min(tex_uv.x, 1.0 - tex_uv.x),
                                                     min(tex_uv.y, 1.0 - tex_uv.y)));
        float in_range = float(tex_uv.x >= -0.01 && tex_uv.x <= 1.01 && tex_uv.y >= -0.01
                               && tex_uv.y <= 1.01);
        vec4 texel = texture(sun_texture, tex_uv);
        float alpha = texel.a * (1.0 - edge * 0.4) * in_range;
        vec3 sun_tex_col = texel.rgb * 2.0;
        base_sky += (sun_tex_col * alpha + exp(-length(suv) * 5.0) * 0.04) * sun_vis
                    * sun_extinction;
    }

    // Moon, from the same texture, mirrored across the basis and at the sun's opposite.
    vec3 moon_dir = -sun_fwd;
    float moon_dot = max(dot(dir, moon_dir), 0.0);
    float moon_vis = smoothstep(-0.08, 0.08, moon_dir.y);
    float moon_dim = 1.0 - blend * 0.75;
    if (moon_dot > 0.0 && moon_vis > 0.0) {
        vec2 muv = vec2(-dot(dir, sun_right), dot(dir, sun_up_vec)) / dot(dir, moon_dir);
        vec2 tex_uv = muv / 0.13 + 0.5;
        float edge = 1.0 - smoothstep(0.0, 0.04, min(min(tex_uv.x, 1.0 - tex_uv.x),
                                                     min(tex_uv.y, 1.0 - tex_uv.y)));
        float in_range = float(tex_uv.x >= -0.01 && tex_uv.x <= 1.01 && tex_uv.y >= -0.01
                               && tex_uv.y <= 1.01);
        vec4 texel = texture(sun_texture, tex_uv);
        float alpha = texel.a * (1.0 - edge * 0.4) * in_range;
        float halo = exp(-length(muv) * 5.0) * 0.02;
        base_sky += (texel.rgb * alpha * 1.5 + halo) * moon_vis * moon_dim;
    }

    // Stars: the hash puts them on a 100-cell grid of directions, each a star sprite in
    // its own little basis, twinkling on the frame clock.
    float star_vis = 1.0 - smoothstep(0.3, 0.8, blend);
    if (star_vis > 0.001 && dir.y > -0.05) {
        vec3 cell = floor(dir * 100.0);
        float h = hash3(cell);
        if (h > 0.997) {
            vec3 sr = vec3(
                fract(sin(dot(cell + vec3(1.0, 0.0, 0.0), vec3(12.9898, 78.233, 45.543))) * 43758.5453),
                fract(sin(dot(cell + vec3(0.0, 1.0, 0.0), vec3(43.123, 21.789, 98.765))) * 43758.5453),
                fract(sin(dot(cell + vec3(0.0, 0.0, 1.0), vec3(65.432, 34.567, 12.345))) * 43758.5453)
            ) - 0.5;
            vec3 sw = normalize(cell + sr);
            float ss = 0.002 + h * 0.003;
            if (length(dir - sw) < ss) {
                vec3 up_ref = abs(sw.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
                vec3 sri = normalize(cross(sw, up_ref));
                vec3 sup = cross(sri, sw);
                vec2 tev = vec2(dot(dir, sri), dot(dir, sup)) / ss + 0.5;
                float ir = float(tev.x >= -0.01 && tev.x <= 1.01 && tev.y >= -0.01
                                 && tev.y <= 1.01);
                vec4 tex = texture(star_texture, tev);
                float a = tex.a * ir;
                if (a > 0.01) {
                    float t = 0.85 + 0.15 * sin(env.effects.z * 2.5 + h * 1000.0);
                    base_sky += tex.rgb * a * t * star_vis * 4.0;
                }
            }
        }
    }

    // The north star: one fixed direction, eight times as bright.
    if (star_vis > 0.001 && dir.y > -0.05) {
        vec3 ns = normalize(vec3(0.0, 0.6, -0.8));
        float sd = length(dir - ns);
        if (sd < 0.011) {
            vec3 up_ref = abs(ns.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
            vec3 sri = normalize(cross(ns, up_ref));
            vec3 sup = cross(sri, ns);
            vec2 tev = vec2(dot(dir, sri), dot(dir, sup)) / 0.011 + 0.5;
            float ir = float(tev.x >= -0.01 && tev.x <= 1.01 && tev.y >= -0.01 && tev.y <= 1.01);
            vec4 tex = texture(star_texture, tev);
            float a = tex.a * ir;
            if (a > 0.01) {
                base_sky += tex.rgb * a * star_vis * 8.0;
            }
        }
    }

    base_sky = aces_tonemap(base_sky * exposure);
    out_color = vec4(max(base_sky, vec3(0.0)), 1.0);
}
