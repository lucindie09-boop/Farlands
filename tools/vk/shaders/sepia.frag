#version 450
// Sepia: the picture graded to the brown of an old photograph.
//
// Ported from assets/shaders/sepia.gdshader. p[0].x is the amount, 0..1. The grade is the
// standard sepia matrix -- three weighted sums, one per output channel -- and then the tone
// is lifted off its own grey along its own hue, because the three rows of that matrix sit
// close together by design and the matrix alone comes out a washed tan rather than a
// photograph. The lift is 1.5, the game's own number.

#include "post.glslinc"

const vec3 kSepiaRed = vec3(0.393, 0.769, 0.189);
const vec3 kSepiaGreen = vec3(0.349, 0.686, 0.168);
const vec3 kSepiaBlue = vec3(0.272, 0.534, 0.131);
const float kToneChroma = 1.5;
// A canvas shader has no luminance() builtin, so the weights are carried here as the game's
// crt and phosphor shaders carry them.
const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);

void main() {
    const vec3 here = texture(scene_texture, uv).rgb;
    vec3 toned = vec3(dot(here, kSepiaRed), dot(here, kSepiaGreen), dot(here, kSepiaBlue));
    const float grey = dot(toned, kLuma);
    toned = max(vec3(grey) + (toned - vec3(grey)) * kToneChroma, vec3(0.0));
    out_colour = vec4(mix(here, toned, clamp(params.p[0].x, 0.0, 1.0)), 1.0);
}
