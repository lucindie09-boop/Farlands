#version 450
// Sun haze: godrays.frag's march with every sample taken as lit, solved exactly, so it
// needs no shadow map and no loop. Derived from the three-good-godrays port there
// (github.com/Ameobea/three-good-godrays, zlib licence).
//
// p[0..3] view-projection; p[4] camera xyz, sun visibility; p[5].xyz direction to the sun.

#include "post.glslinc"

const float kDensity = 1.0 / 128.0;
const float kMaxDensity = 0.5;
const float kRadius = 192.0;  // blocks the haze reaches across the sun's direction
const float kDepth = 768.0;   // and twice what it reaches along it
const vec3 kColour = vec3(1.0, 0.93, 0.78);

void main() {
    const vec3 base = texture(scene_texture, uv).rgb;
    const mat4 inv_vp = inverse(mat4(params.p[0], params.p[1], params.p[2], params.p[3]));
    vec4 world = inv_vp * vec4(uv * 2.0 - 1.0, texture(scene_depth, uv).r, 1.0);
    const vec3 ray = world.xyz / world.w - params.p[4].xyz;
    const float dist = length(ray);
    const float mu = dot(ray / max(dist, 1.0e-4), normalize(params.p[5].xyz));

    const float across = kRadius / sqrt(max(1.0 - mu * mu, 1.0e-6));
    const float along = 0.5 * kDepth / max(abs(mu), 1.0e-4);
    const float t = min(dist, min(across, along));

    // The average of (1 - z)^2 along the ray, z running from a half at the eye.
    const float a = 0.5;
    const float b = clamp(0.5 + mu * t / kDepth, 0.0, 1.0);
    const float illum = (a * a + a * b + b * b) / 3.0 * t * kDensity;

    const float amount = min(1.0 - exp(-illum), kMaxDensity) * params.p[4].w;
    out_colour = vec4(mix(base, kColour, amount), 1.0);
}
