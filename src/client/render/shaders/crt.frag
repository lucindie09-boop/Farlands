#version 450
// A CRT picture: the frame integrated down to the tube's own raster, painted by a soft beam,
// gapped into scanlines, split by three phosphor stripes, and bent onto a bulging glass.
//
// Ported from assets/shaders/crt.gdshader, in the order the shader describes: the picture is
// averaged down to `picture_scale` screen pixels a dot, each dot drawn as a Gaussian spot
// gathered with its neighbours, the beam gapped between lines (and paid back what the gaps
// cost), the grille painted inside one dot, and the glass dimmed at its corners with a mains
// hum rolling up it.
//
// p rows: [0] = (curvature, corner band, picture scale, scanline depth)
//         [1] = (beam softness, mask strength, mask pitch, convergence)
//         [2] = (glow, glow radius, vignette, brightness)
//         [3] = (contrast, saturation, hum, 0)

#include "post.glslinc"

const float kHumRollsPerSecond = 0.12;
const float kGlowThreshold = 0.45;
const float kBeamEdge = 0.5;
const float kBeamDuty = 0.5;
const float kGrilleOpen = 0.5;
const float kMaskGain = 2.0;
const float kTau = 6.28318530718;
const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);

float luminance(vec3 c) {
    return dot(c, kLuma);
}

// 0 along the tube's midlines, 1 in a corner: the picture only bends and falls off out here.
float corner_weight(vec2 uv, float corner_band) {
    const vec2 rel = abs(uv - vec2(0.5)) * 2.0;
    const vec2 edge = smoothstep(vec2(1.0 - corner_band), vec2(1.0), rel);
    return edge.x * edge.y;
}

vec3 cell_at(vec2 cell, vec2 grid, vec2 offset) {
    return texture(scene_texture, clamp((cell + offset) / grid, vec2(0.0), vec2(1.0))).rgb;
}

// The frame averaged roughly over one cell: four taps a quarter of a cell out.
vec3 cell_signal(vec2 cell, vec2 grid) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        const vec2 quadrant = (vec2(float(i % 2), float(i / 2)) - vec2(0.5)) * 0.5;
        sum += cell_at(cell, grid, quadrant);
    }
    return sum * 0.25;
}

// The frame averaged exactly over one dot: its own whole pixels, one tap each.
vec3 cell_signal_box(vec2 cell, vec2 grid, float scale) {
    vec3 sum = vec3(0.0);
    const int side = int(scale);
    for (int i = 0; i < 64; ++i) {
        if (i >= side * side) {
            break;
        }
        const vec2 pixel = vec2(float(i % side), float(i / side));
        sum += cell_at(cell, grid, (pixel + vec2(0.5) - vec2(scale * 0.5)) / scale);
    }
    return sum / (scale * scale);
}

void main() {
    const vec2 frame_size = params.screen.xy;
    const vec2 texel = params.screen.zw;
    const float curvature = params.p[0].x;
    const float corner_band = params.p[0].y;
    const float picture_scale = params.p[0].z;
    const float scanline_depth = params.p[0].w;
    const float beam_softness = params.p[1].x;
    const float mask_strength = params.p[1].y;
    const float mask_pitch = params.p[1].z;
    const float convergence = params.p[1].w;
    const float glow = params.p[2].x;
    const float glow_radius = params.p[2].y;
    const float vignette = params.p[2].z;
    const float brightness = params.p[2].w;
    const float contrast = params.p[3].x;
    const float saturation = params.p[3].y;
    const float hum = params.p[3].z;

    // Geometry: where on the frame this pixel of glass looks, and the case beyond the picture.
    const vec2 off = uv - vec2(0.5);
    const float bend = 1.0 + curvature * corner_weight(uv, corner_band);
    const vec2 sample_uv = vec2(0.5) + off * bend;
    const vec2 outside = max(abs(sample_uv - vec2(0.5)) - vec2(0.5), vec2(0.0));
    const float lost = max(outside.x, outside.y);
    const float glass = 1.0 - smoothstep(0.0, 2.0 * texel.y, lost);

    // The raster: the glass's own grid magnified by a whole number of pixels per dot.
    const float scale = clamp(floor(picture_scale + 0.5), 1.0, 8.0);
    const vec2 grid = frame_size / scale;
    const vec2 video = sample_uv * grid;
    const vec2 cell = floor(video) + 0.5;
    const vec2 rel = video - cell;

    // The beam: this cell's spot and its neighbours' spots, gathered and re-normalised.
    const float softness = max(beam_softness, 0.15);
    const vec2 spot = vec2(softness, softness * 0.8);
    const vec2 inv_spot = 1.0 / (2.0 * spot * spot);
    const float gun = convergence * grid.x;
    const float halo_falloff = 1.0 / (2.0 * max(glow_radius, 0.05) * max(glow_radius, 0.05));
    vec3 picture = vec3(0.0);
    vec3 weight_sum = vec3(0.0);
    vec3 hot = vec3(0.0);
    float hot_weight = 0.0;
    const vec3 middle_signal = cell_signal_box(cell, grid, scale);
    for (int i = 0; i < 9; ++i) {
        const vec2 step = vec2(float(i % 3) - 1.0, float(i / 3) - 1.0);
        const vec3 signal = i != 4 ? cell_signal(cell + step, grid) : middle_signal;
        const vec2 d = rel - step;
        const vec3 dx = vec3(d.x - gun, d.x, d.x + gun);
        const vec3 w = exp(-(dx * dx) * inv_spot.x - (d.y * d.y) * inv_spot.y);
        picture += signal * w;
        weight_sum += w;
        const float spill = exp(-dot(step, step) * halo_falloff);
        hot += signal * max(luminance(signal) - kGlowThreshold, 0.0) * spill;
        hot_weight += spill;
    }
    picture /= max(weight_sum, vec3(0.000001));
    picture += hot / max(hot_weight, 0.000001) * glow;

    // The beam is off between the lines, and the lines are paid back what the gaps cost.
    const float across = abs(rel.y) * 2.0;
    const float off_line = smoothstep(kBeamEdge - 0.2, kBeamEdge + 0.2, across);
    const float beam = (1.0 - scanline_depth * off_line) / (1.0 - scanline_depth * kBeamDuty);

    // The grille: three stripes inside one dot, each showing one gun, never finer than a pixel.
    const float triad = max(mask_pitch, 3.0 / scale);
    const float slot = fract(video.x / triad) * 3.0;
    const float index = floor(slot);
    const float across_stripe = fract(slot);
    const float stripe_lit = 0.5 - 0.5 * cos(kTau * across_stripe);
    const vec3 grille = clamp(vec3(1.0) - abs(vec3(index) - vec3(0.0, 1.0, 2.0)), 0.0, 1.0);
    const vec3 face = mix(vec3(1.0), grille * (stripe_lit / kGrilleOpen) * kMaskGain,
                          mask_strength);

    // The glass: dimmer at its corners, with a mains hum rolling up it.
    const float radius = clamp(length(abs(uv - vec2(0.5)) * 2.0) * 0.72, 0.0, 1.0);
    const float corner_shade = 1.0 - vignette * radius * radius;
    const float roll = 1.0 + hum * sin(kTau * (uv.y - params.time.x * kHumRollsPerSecond));

    // Tone, in the order a tube's controls are wired: about a dark grey, not mid grey.
    vec3 col = max(picture, vec3(0.0)) * beam * face;
    col *= corner_shade * roll * brightness;
    col = (col - vec3(0.2)) * contrast + vec3(0.2);
    col = mix(vec3(luminance(col)) * vec3(1.0), col, saturation);
    out_colour = vec4(max(col, vec3(0.0)) * glass, 1.0);
}
