#version 450
// God rays: for every pixel, a straight march toward the sun's screen position, counting the
// open sky it crosses and decaying as it goes. Every open-sky tap near the sun gives off the
// same light and anything drawn in front gives none, so the strength does not follow the
// colour of the sky around the sun.
//
// p[0] is (sun u, sun v, taps, visibility); p[1].x is 1 when the scene depth can be sampled.
// `uv` and `visibility` are the driver's, which fades the source behind the camera and once
// the sun has set. The march is bounded and rejects off-frame taps, so a sun just outside
// the frame cannot repeat an edge texel down every ray.
//
// Without depth (MSAA on) there is no telling sky from ground, so that case alone reads the
// source from the frame's bright colours, and its strength does follow them.

#include "post.glslinc"

const float kDensity = 0.85;
const float kDecay = 0.975;
const float kWeight = 0.85;
const float kExposure = 0.48;       // ray strength with depth
const float kSourceInner = 0.05;    // the emitter around the sun, in screen heights
const float kSourceOuter = 0.5;
const float kColourExposure = 0.55; // the no-depth fallback's own numbers
const float kThreshold = 0.18;
const float kMaxRayLength = 0.5;
const float kSourceRadius = 0.7;
const int kMaxTaps = 96;
// The Godot original's `sun_ray_color`: the accumulated shafts are tinted warm once,
// after the march, rather than left the raw (blue) sky colour the taps sample.
const vec3 kColour = vec3(1.0, 0.92, 0.72);

float luminance(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

void main() {
    const vec3 base_colour = texture(scene_texture, uv).rgb;
    const float visibility = params.p[0].w;
    const vec2 light_uv = params.p[0].xy;
    vec3 accum = vec3(0.0);

    const int taps = clamp(int(params.p[0].z), 4, kMaxTaps);
    const vec2 to_light = light_uv - uv;
    const float light_dist = length(to_light);
    // Screen uvs are normalised per axis; the mask around the light is measured in screen
    // heights so it stays round on any window shape.
    const vec2 aspect = vec2(params.screen.w / params.screen.z, 1.0);
    const vec2 pixel = uv * params.screen.xy;
    const bool has_depth = params.p[1].x > 0.5;
    const float jitter = fract(sin(dot(pixel, vec2(12.9898, 78.233))) * 43758.5453);

    if (visibility > 0.02 && light_dist > 0.0001) {
        const vec2 direction = to_light / light_dist;
        const float march_length = min(light_dist * kDensity, kMaxRayLength);
        const float step_length = march_length / float(taps);
        float illumination_decay = 1.0;
        for (int i = 0; i < taps; ++i) {
            const vec2 sample_uv = uv + direction * (step_length * (float(i) + jitter));
            // step(edge, x) is 1 when x >= edge, so a tap off the frame contributes nothing.
            const float inside = step(0.0, sample_uv.x) * step(sample_uv.x, 1.0)
                               * step(0.0, sample_uv.y) * step(sample_uv.y, 1.0);
            const float from_sun = length((sample_uv - light_uv) * aspect);
            const float weight = inside * illumination_decay * kWeight;
            if (has_depth) {
                // The sky writes no depth, so it alone is left at the cleared 1.0.
                const float sky = step(1.0, texture(scene_depth, sample_uv).r);
                accum += vec3(sky * weight
                              * (1.0 - smoothstep(kSourceInner, kSourceOuter, from_sun)));
            } else {
                const vec3 samp = texture(scene_texture, sample_uv).rgb;
                const float bright = max(luminance(samp) - kThreshold, 0.0) / (1.0 - kThreshold);
                accum += samp * bright * weight
                         * (1.0 - smoothstep(kSourceRadius * 0.35, kSourceRadius, from_sun));
            }
            illumination_decay *= kDecay;
        }
        accum *= (has_depth ? kExposure : kColourExposure) / float(taps);
        accum *= visibility;
        accum *= kColour;
    }
    out_colour = vec4(base_colour + accum, 1.0);
}
