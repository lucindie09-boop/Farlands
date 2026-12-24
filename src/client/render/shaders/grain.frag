#version 450
// Film grain: one hash per cell of the screen, added grey to all three channels.
//
// Ported from assets/shaders/grain.gdshader. p[0] is (strength, size in pixels, animated, 0).
// The cell is measured in screen pixels, so one screen pixel of grain is one screen pixel on
// every monitor; an animated grain is re-rolled 24 times a second, not once a frame.

#include "post.glslinc"

const float kGrainStepsPerSecond = 24.0;

// The multiply-and-fract mix, not sin(dot(...)): a sine's argument loses its last bits where
// a wide frame needs them and the grain comes back as soft bands.
float grain_hash(vec2 cell) {
    vec3 p = fract(vec3(cell.x, cell.y, cell.x + cell.y) * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

void main() {
    const vec3 here = texture(scene_texture, uv).rgb;
    const float size = max(params.p[0].y, 1.0);
    const float strength = params.p[0].x;
    const bool animated = params.p[0].z > 0.5;
    const vec2 cell = floor(uv * params.screen.xy / size);
    float step = 0.0;
    if (animated) {
        step = floor(params.time.x * kGrainStepsPerSecond);
    }
    const float grain = grain_hash(cell + vec2(step * 71.0, step * 113.0)) - 0.5;
    out_colour = vec4(clamp(here + vec3(grain * 2.0 * strength), 0.0, 1.0), 1.0);
}
