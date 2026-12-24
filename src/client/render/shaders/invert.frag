#version 450
// Invert: every channel taken from its opposite, mixed by an amount.
//
// Ported from assets/shaders/invert.gdshader. p[0].x is the amount, 0..1: at zero the
// picture is itself, at one its exact negative, and between them a washed grade rather than
// a half-negative. The frame's own alpha is not read back -- a filter grades the whole
// picture, and a transparent region in the stack must not punch a hole in it.

#include "post.glslinc"

void main() {
    const vec3 here = texture(scene_texture, uv).rgb;
    const float amount = clamp(params.p[0].x, 0.0, 1.0);
    out_colour = vec4(mix(here, vec3(1.0) - here, amount), 1.0);
}
