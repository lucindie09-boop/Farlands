#version 450
// God rays: for every pixel, a straight march toward the sun's screen position, collecting
// light from the open sky around the sun as it goes and decaying. Anything drawn in front
// gives off none, which cuts the light into shafts, and the sky behind it is shaded to make
// them stand out. The sky always gives off the same amount, so the strength does not follow
// the colour around the sun.
//
// p[0] is (sun u, sun v, taps, visibility); p[1].x is 1 when the scene depth can be sampled;
// p[2..4].xyz turn a screen position into a view direction; p[5].xyz is the direction to the
// sun. The disc is found by direction, as `sky.frag` draws it, so it stretches with the
// drawn sun toward the edges of the screen.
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
const float kExposure = 0.16;       // brightness of the light with depth
const float kShade = 0.28;          // how far a shaft's shadow darkens the sky
const float kDisc = 0.6;            // the sun disc's extra light beside the sky's 1.0
const float kHaloInner = 1.2;       // the lit sky's reach, in disc half-widths
const float kHaloOuter = 10.8;
const float kRim = 0.7;             // share of the light kept on the disc's edge
const float kSunHalfSize = 0.065;   // half of the 0.13 quad `sky.frag` draws the sun on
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

// The sun texture's shape: 12 texels square with six cut from each corner. `q` runs from
// -1 to 1 across it.
float sun_disc(vec2 q) {
    const vec2 texel = floor((q * 0.5 + 0.5) * 12.0);
    const vec2 inward = min(texel, 11.0 - texel);
    return step(0.0, min(inward.x, inward.y)) * step(3.0, inward.x + inward.y);
}

// Where a screen position falls on the sun, in disc half-widths from its centre.
vec2 sun_coords(vec2 at) {
    const vec2 ndc = at * 2.0 - 1.0;
    const vec3 dir = params.p[2].xyz + ndc.x * params.p[3].xyz + ndc.y * params.p[4].xyz;
    const vec3 sun = normalize(params.p[5].xyz);
    const float ahead = dot(dir, sun);
    if (ahead <= 0.0) {
        return vec2(1000.0);
    }
    const vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), sun + vec3(0.001, 0.0, 0.0)));
    const vec3 up = cross(sun, right);
    return vec2(dot(dir, right), dot(dir, up)) / (ahead * kSunHalfSize);
}

void main() {
    const vec3 base_colour = texture(scene_texture, uv).rgb;
    const float visibility = params.p[0].w;
    const vec2 light_uv = params.p[0].xy;
    vec3 accum = vec3(0.0);
    float open_light = 0.0;  // what reaches this pixel, and what would with nothing in front
    float all_light = 0.0;
    float shade = 0.0;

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
                const vec2 on_sun = sun_coords(sample_uv);
                const float disc = sun_disc(on_sun);
                const float halo = 1.0 - smoothstep(kHaloInner, kHaloOuter, length(on_sun));
                const float light = weight * (halo + kDisc * disc);
                open_light += sky * light;
                all_light += light;
            } else {
                const vec3 samp = texture(scene_texture, sample_uv).rgb;
                const float bright = max(luminance(samp) - kThreshold, 0.0) / (1.0 - kThreshold);
                accum += samp * bright * weight
                         * (1.0 - smoothstep(kSourceRadius * 0.35, kSourceRadius, from_sun));
            }
            illumination_decay *= kDecay;
        }
        if (has_depth) {
            // Less light on the disc's edge, so its shape survives a bright sky.
            const float from_disc = length(sun_coords(uv));
            accum = vec3(open_light * kExposure / float(taps) * visibility
                         * mix(kRim, 1.0, smoothstep(0.9, 2.6, from_disc)));
            // Only the sky is shaded: ground under the sun is blocked everywhere and
            // would just darken.
            const float blocked = 1.0 - open_light / max(all_light, 1.0e-4);
            shade = kShade * blocked * (1.0 - smoothstep(3.0, 12.0, from_disc)) * visibility
                    * step(1.0, texture(scene_depth, uv).r);
        } else {
            accum *= kColourExposure / float(taps) * visibility;
        }
        accum *= kColour;
    }
    out_colour = vec4(base_colour * (1.0 - shade) + accum, 1.0);
}
