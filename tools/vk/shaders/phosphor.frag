#version 450
// Phosphor trail: the screen as a tube that keeps glowing after the beam has moved on.
//
// Ported from assets/shaders/phosphor.gdshader. p[0] is (retention, burn threshold, spread,
// bright holds longer). The picture is the brighter of this frame and the aged previous one,
// and not a blend: light adds, so a still scene is bit-for-bit itself and two passes in a row
// cannot accumulate.

#include "post.glslinc"

const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);
const float kSpreadPixels = 2.5;
const float kHoldBand = 0.5;

vec3 aged_picture(vec2 at) {
    const float retention = params.p[0].x;
    const float floor_value = params.p[0].y;
    const float spread = params.p[0].z;
    const bool bright_hold = params.p[0].w > 0.5;

    vec3 sum = texture(previous_texture, at).rgb;
    float taps = 1.0;
    if (spread > 0.0) {
        const vec2 offset = vec2(kSpreadPixels * spread) / max(params.screen.xy, vec2(1.0));
        sum += texture(previous_texture, at + vec2(offset.x, 0.0)).rgb;
        sum += texture(previous_texture, at - vec2(offset.x, 0.0)).rgb;
        sum += texture(previous_texture, at + vec2(0.0, offset.y)).rgb;
        sum += texture(previous_texture, at - vec2(0.0, offset.y)).rgb;
        taps = 5.0;
    }
    const vec3 colour = sum / taps;
    const float light = dot(colour, kLuma);
    const float hold = bright_hold ? 1.0 - kHoldBand * light : 1.0;
    const float gate = floor_value > 0.0 ? smoothstep(0.0, floor_value, light) : 1.0;
    return colour * pow(retention, hold) * gate;
}

void main() {
    const vec3 here = texture(scene_texture, uv).rgb;
    out_colour = vec4(max(here, aged_picture(uv)), 1.0);
}
