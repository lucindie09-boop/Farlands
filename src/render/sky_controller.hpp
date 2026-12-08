#ifndef FARLANDS_SKY_CONTROLLER_HPP
#define FARLANDS_SKY_CONTROLLER_HPP
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <algorithm>

#include "core/base_types.hpp"
#include "godot_bindings/convert.hpp"
#include "render/sky_math.hpp"

namespace VoxelEngine {

static const char* SKY_SHADER_SRC = R"(
shader_type sky;

uniform float blend = 1.0;
uniform vec3 sun_direction = vec3(0.0, 1.0, 0.0);
uniform vec3 sun_color = vec3(1.0, 0.95, 0.7);
uniform float exposure = 1.0;
uniform vec3 day_horizon_color = vec3(0.1490196, 0.3215686, 0.6509804);
uniform vec3 night_horizon_color = vec3(0.0, 0.0, 0.0);
uniform vec3 zenith_color = vec3(0.06, 0.20, 0.85);
uniform float sky_turbidity = 0.35;
uniform float moon_phase = 0.5;
uniform sampler2D sun_texture : filter_nearest;
uniform sampler2D star_texture;

vec3 aces_tonemap(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float hash2(vec2 p) {
    return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

float hash3(vec3 p) {
    return fract(sin(dot(p, vec3(12.9898, 78.233, 45.543))) * 43758.5453);
}

float value_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    float a = hash2(i);
    float b = hash2(i + vec2(1.0, 0.0));
    float c = hash2(i + vec2(0.0, 1.0));
    float d = hash2(i + vec2(1.0, 1.0));
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

void sky() {
    vec3 dir = normalize(EYEDIR);
    vec3 sun_fwd = normalize(sun_direction);
    float sun_elevation = sun_fwd.y;
    float sun_dot = max(dot(dir, sun_fwd), 0.0);

    // Turbidity widens the sun's glow.
    float haze = clamp(sky_turbidity * 1.4 - 0.2, 0.0, 1.0);
    haze *= smoothstep(0.0, 0.35, blend);

    // Day and night grade from their own live horizon to the zenith. Keeping the
    // two uniforms separate means the day picker cannot tint the night side. The
    // fog and water are handed the same raw pair, so their horizon matches.
    float day_up = smoothstep(0.0, 0.65, max(dir.y, 0.0));
    vec3 day_sky = mix(day_horizon_color, zenith_color, day_up);
    float night = 1.0 - blend;
    float night_up = smoothstep(0.0, 0.65, max(dir.y, 0.0));
    vec3 night_sky = mix(night_horizon_color, zenith_color, night_up);
    vec3 base_sky = mix(day_sky, night_sky, night);

    // Sun glow widens with turbidity
    float sun_glow_w = mix(1.0, 2.2, haze);
    float sun_glow = (pow(sun_dot, 20.0) * 0.04 + pow(sun_dot, 60.0 / sun_glow_w) * 0.08);
    float sun_vis = smoothstep(-0.08, 0.08, sun_elevation);
    // Atmospheric extinction: a low sun is seen through more air, so its disc
    // and glow are dimmed through the band above the horizon. The ramp is long
    // on purpose so the sun brightens with the sky instead of stepping up
    // around 15 degrees.
    float sun_extinction = mix(0.35, 1.0, smoothstep(0.0, 0.85, sun_elevation));
    base_sky += vec3(1.0) * sun_glow * sun_vis * sun_extinction;
    // Sun using texture
    vec3 sun_right = normalize(cross(vec3(0.0, 1.0, 0.0), sun_fwd + vec3(0.001, 0.0, 0.0)));
    vec3 sun_up_vec = cross(sun_fwd, sun_right);
    if (dot(dir, sun_fwd) > 0.0 && sun_vis > 0.0) {
        vec2 suv = vec2(dot(dir, sun_right), dot(dir, sun_up_vec)) / dot(dir, sun_fwd);
        vec2 tex_uv = suv / 0.13 + 0.5;
        float edge = 1.0 - smoothstep(0.0, 0.04, min(min(tex_uv.x, 1.0 - tex_uv.x), min(tex_uv.y, 1.0 - tex_uv.y)));
        float in_range = float(tex_uv.x >= -0.01 && tex_uv.x <= 1.01 && tex_uv.y >= -0.01 && tex_uv.y <= 1.01);
        vec4 texel = texture(sun_texture, tex_uv);
        float alpha = texel.a * (1.0 - edge * 0.4) * in_range;
        vec3 sun_tex_col = texel.rgb * 2.0;
        base_sky += (sun_tex_col * alpha + exp(-length(suv) * 5.0) * 0.04) * sun_vis * sun_extinction;
    }

    // Moon using texture
    vec3 moon_dir = -sun_fwd;
    float moon_dot = max(dot(dir, moon_dir), 0.0);
    float moon_vis = smoothstep(-0.08, 0.08, moon_dir.y);
    float moon_dim = 1.0 - blend * 0.75;
    if (moon_dot > 0.0 && moon_vis > 0.0) {
        vec2 muv = vec2(-dot(dir, sun_right), dot(dir, sun_up_vec)) / dot(dir, moon_dir);
        vec2 tex_uv = muv / 0.13 + 0.5;
        float edge = 1.0 - smoothstep(0.0, 0.04, min(min(tex_uv.x, 1.0 - tex_uv.x), min(tex_uv.y, 1.0 - tex_uv.y)));
        float in_range = float(tex_uv.x >= -0.01 && tex_uv.x <= 1.01 && tex_uv.y >= -0.01 && tex_uv.y <= 1.01);
        vec4 texel = texture(sun_texture, tex_uv);
        float alpha = texel.a * (1.0 - edge * 0.4) * in_range;
        float halo = exp(-length(muv) * 5.0) * 0.02;
        base_sky += (texel.rgb * alpha * 1.5 + halo) * moon_vis * moon_dim;
    }

    // Stars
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
                float ir = float(tev.x >= -0.01 && tev.x <= 1.01 && tev.y >= -0.01 && tev.y <= 1.01);
                vec4 tex = texture(star_texture, tev);
                float a = tex.a * ir;
                if (a > 0.01) {
                    float t = 0.85 + 0.15 * sin(TIME * 2.5 + h * 1000.0);
                    base_sky += tex.rgb * a * t * star_vis * 4.0;
                }
            }
        }
    }
    // North star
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

    COLOR = max(base_sky, vec3(0.0));
}
)";

class SkyController {
private:
    farlands::Vec3 compute_zenith_color(float blend) const {
        return render::lerp_rgb(night_zenith_color, day_zenith_color, blend);
    }

public:
    // The horizon the sky, fog and water share: the day/night picker colours at
    // this instant, with no sunset or haze term.
    [[nodiscard]] godot::Vector3 get_raw_horizon_color(float blend) const {
        return convert::to_godot(render::lerp_rgb(night_horizon_color, day_horizon_color, blend));
    }

    [[nodiscard]] godot::Vector3 get_zenith_color(float blend) const {
        return convert::to_godot(compute_zenith_color(blend));
    }

    void set_day_horizon_color(const godot::Color& color) {
        const farlands::Color rgb = convert::to_farlands(color);
        day_horizon_color = farlands::Vec3{rgb.r, rgb.g, rgb.b};
    }

    [[nodiscard]] godot::Color get_day_horizon_color() const {
        return godot::Color(day_horizon_color.x, day_horizon_color.y, day_horizon_color.z, 1.0f);
    }

    void set_night_horizon_color(const godot::Color& color) {
        const farlands::Color rgb = convert::to_farlands(color);
        night_horizon_color = farlands::Vec3{rgb.r, rgb.g, rgb.b};
    }

    [[nodiscard]] godot::Color get_night_horizon_color() const {
        return godot::Color(night_horizon_color.x, night_horizon_color.y, night_horizon_color.z, 1.0f);
    }

    // The zenith is the colour directly overhead; the horizon colours above only
    // grade toward it. These are the live settings behind Sky -> Day/Night Sky Color.
    void set_day_zenith_color(const godot::Color& color) {
        const farlands::Color rgb = convert::to_farlands(color);
        day_zenith_color = farlands::Vec3{rgb.r, rgb.g, rgb.b};
    }

    [[nodiscard]] godot::Color get_day_zenith_color() const {
        return godot::Color(day_zenith_color.x, day_zenith_color.y, day_zenith_color.z, 1.0f);
    }

    void set_night_zenith_color(const godot::Color& color) {
        const farlands::Color rgb = convert::to_farlands(color);
        night_zenith_color = farlands::Vec3{rgb.r, rgb.g, rgb.b};
    }

    [[nodiscard]] godot::Color get_night_zenith_color() const {
        return godot::Color(night_zenith_color.x, night_zenith_color.y, night_zenith_color.z, 1.0f);
    }

    void ensure_sky(godot::Environment* env) {
        godot::Ref<godot::Sky> sky_res = env->get_sky();
        if (!sky_res.is_valid()) {
            sky_res.instantiate();
            env->set_sky(sky_res);
        }
        if (!cached_mat.is_valid()) {
            godot::Ref<godot::Material> base_mat = sky_res->get_material();
            if (base_mat.is_valid()) {
                cached_mat = base_mat;
            }
        }
        if (!cached_mat.is_valid()) {
            cached_mat.instantiate();
            godot::Ref<godot::Shader> shader;
            shader.instantiate();
            shader->set_code(SKY_SHADER_SRC);
            cached_mat->set_shader(shader);
            sky_res->set_material(cached_mat);
        }
        if (!sun_texture_loaded) {
            godot::Ref<godot::Texture2D> tex = godot::ResourceLoader::get_singleton()->load("res://assets/textures/atmosphere/sun.png");
            if (tex.is_valid()) {
                cached_mat->set_shader_parameter("sun_texture", tex);
            }
            sun_texture_loaded = true;
        }
        if (!star_texture_loaded) {
            godot::Ref<godot::Texture2D> tex = godot::ResourceLoader::get_singleton()->load("res://assets/textures/atmosphere/north_star.png");
            if (tex.is_valid()) {
                cached_mat->set_shader_parameter("star_texture", tex);
            }
            star_texture_loaded = true;
        }
    }

    void update(godot::Environment* env, float blend, float time, const godot::Color& sun_color, const godot::Vector3& sun_dir, float moon_phase, float exposure, float sky_turbidity = 0.35f, float aurora_intensity = 1.0f, float fog_scatter = 0.0f) {
        if (!env) return;
        if (!sky_ready) {
            ensure_sky(env);
            env->set_background(godot::Environment::BG_SKY);
            sky_ready = true;
        }
        if (!cached_mat.is_valid()) return;

        cached_mat->set_shader_parameter(p_blend, blend);
        cached_mat->set_shader_parameter(p_sun_dir, sun_dir);
        cached_mat->set_shader_parameter(p_sun_color, godot::Vector3(sun_color.r, sun_color.g, sun_color.b));
        cached_mat->set_shader_parameter(p_exposure, exposure);
        cached_mat->set_shader_parameter(p_moon_phase, moon_phase);

        cached_mat->set_shader_parameter(p_day_horizon_color, convert::to_godot(day_horizon_color));
        cached_mat->set_shader_parameter(p_night_horizon_color,
                                         convert::to_godot(night_horizon_color));
        cached_mat->set_shader_parameter(p_zenith_color,
                                         convert::to_godot(compute_zenith_color(blend)));
        cached_mat->set_shader_parameter("sky_turbidity", sky_turbidity);
    }

private:
    bool sky_ready = false;
    bool sun_texture_loaded = false;
    bool star_texture_loaded = false;
    godot::Ref<godot::ShaderMaterial> cached_mat;
    // The default day horizon is #2652a6; the zenith keeps the sky's blue. The
    // palette and the ramps live in render/sky_math.hpp, so these hold no Godot
    // type and the defaults have one definition.
    farlands::Vec3 day_horizon_color = render::kDefaultDayHorizon;
    farlands::Vec3 night_horizon_color = render::kDefaultNightHorizon;
    farlands::Vec3 day_zenith_color = render::kDefaultDayZenith;
    farlands::Vec3 night_zenith_color = render::kDefaultNightZenith;
    godot::StringName p_blend = godot::StringName("blend");
    godot::StringName p_sun_dir = godot::StringName("sun_direction");
    godot::StringName p_sun_color = godot::StringName("sun_color");
    godot::StringName p_exposure = godot::StringName("exposure");
    godot::StringName p_moon_phase = godot::StringName("moon_phase");
    godot::StringName p_day_horizon_color = godot::StringName("day_horizon_color");
    godot::StringName p_night_horizon_color = godot::StringName("night_horizon_color");
    godot::StringName p_zenith_color = godot::StringName("zenith_color");
};

} // namespace VoxelEngine

#endif // FARLANDS_SKY_CONTROLLER_HPP