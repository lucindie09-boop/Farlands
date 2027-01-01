#version 450
// God rays, ported from three-good-godrays (github.com/Ameobea/three-good-godrays,
// Copyright 2022 Casey Primozic, adapted from github.com/n8python/goodGodRays; zlib
// licence). This is an altered version: Vulkan GLSL, a box-clipped orthographic sun
// map, and no separate blur or upsample pass.
//
// Each pixel's sightline is marched through the sun's shadow map over a short range, and
// the lit fraction is raised to a power, so a small stretch of shadow shows as a dark
// shaft in a glow that gathers around the sun. Open air away from the sun gets little.
//
// p[0..3] view-projection; p[4] camera xyz, sun visibility;
// p[5..7] the three rows of the world-to-sun-clip matrix.

#include "post.glslinc"

const float kMarch = 48.0;      // blocks marched; shorter makes each shadow count for more
const float kContrast = 12.0;   // higher gives darker shafts
const float kStrength = 0.65;   // brightness looking straight at the sun
const float kShade = 0.35;      // how far a shaft darkens the picture behind it
const float kAmbient = 0.15;    // share of the effect left when looking away from the sun
const float kFocus = 2.0;       // higher pulls it in tighter around the sun
const int kSteps = 60;
const float kBias = 0.0005;
const vec3 kColour = vec3(1.0, 0.93, 0.78);

// The share of the four nearest texels that leave this point lit, weighted by distance, so
// a shadow edge fades across a texel instead of jumping from one to the next.
float lit_at(vec3 s) {
    const vec2 at = s.xy * 0.5 + 0.5;
    const vec2 f = fract(at * vec2(textureSize(sun_shadow_texture, 0)) - 0.5);
    const vec4 l = step(vec4(s.z - kBias), textureGather(sun_shadow_texture, at));
    return mix(mix(l.w, l.z, f.x), mix(l.x, l.y, f.x), f.y);
}

vec3 to_sun(vec4 v) {
    return vec3(dot(params.p[5], v), dot(params.p[6], v), dot(params.p[7], v));
}

void main() {
    const vec3 base = texture(scene_texture, uv).rgb;
    const float visibility = params.p[4].w;
    const mat4 inv_vp = inverse(mat4(params.p[0], params.p[1], params.p[2], params.p[3]));
    const float depth = texture(scene_depth, uv).r;
    vec4 world = inv_vp * vec4(uv * 2.0 - 1.0, depth, 1.0);
    world /= world.w;
    const vec3 eye = params.p[4].xyz;
    const float distance_to_point = length(world.xyz - eye);
    const vec3 dir = (world.xyz - eye) / max(distance_to_point, 1.0e-4);

    // Keep the march inside the box the shadow map covers (slab test in sun space).
    const vec3 o = to_sun(vec4(eye, 1.0));
    vec3 d = to_sun(vec4(dir, 0.0));
    d = mix(d, vec3(1.0e-9), lessThan(abs(d), vec3(1.0e-9)));
    const vec3 t0 = (vec3(-1.0, -1.0, 0.0) - o) / d;
    const vec3 t1 = (vec3(1.0, 1.0, 1.0) - o) / d;
    const vec3 near_t = min(t0, t1);
    const vec3 far_t = max(t0, t1);
    const float t_in = max(max(near_t.x, near_t.y), max(near_t.z, 0.0));
    const float t_out = min(min(far_t.x, far_t.y), min(far_t.z, min(distance_to_point, kMarch)));
    if (t_out <= t_in) {
        out_colour = vec4(base, 1.0);
        return;
    }

    const float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    const float length_in = t_out - t_in;
    float lit = 0.0;
    for (int i = 0; i < kSteps; ++i) {
        const float t = t_in + length_in * (float(i) + noise) / float(kSteps);
        const vec3 s = o + d * t;
        lit += lit_at(s);
    }
    lit /= float(kSteps);

    // The matrix's z row points away from the sun.
    const vec3 sun = -normalize(params.p[7].xyz);
    const float phase = mix(kAmbient, 1.0, pow(max(dot(dir, sun), 0.0), kFocus));
    const float reach = clamp(length_in / kMarch, 0.0, 1.0) * phase * visibility;
    const float shaft = pow(lit, kContrast);
    // Darken what is shadowed, then screen the light on: a bright sky has little room
    // to get brighter, so most of the contrast has to come from the dark side.
    const vec3 shaded = base * (1.0 - kShade * (1.0 - shaft) * reach);
    out_colour = vec4(shaded + kColour * kStrength * shaft * reach * (1.0 - shaded), 1.0);
}
