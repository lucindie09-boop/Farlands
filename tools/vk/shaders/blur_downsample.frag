#version 450
// Screen Blur's downsample half: the 5-tap dual-Kawase kernel. Centre 4, four diagonals 1
// each, over 8, with the level's scale carrying the reach the half- and quarter-resolution
// targets would have given the same kernel.
//
// Ported from assets/shaders/blur_downsample.gdshader. p[0] is (scale, radius, amount, 0):
// amount is the reach (0 leaves the frame untouched), radius the reference offset in
// pixels, and scale this pass's level (1, 2 or 4).

#include "post.glslinc"

const float kStrengthReach = 2.5;

void main() {
    const float scale = params.p[0].x;
    const float radius = params.p[0].y;
    const float amount = params.p[0].z;
    const vec2 step_px = params.screen.zw;
    const vec2 offset = step_px * 0.5 * radius * scale * amount * kStrengthReach;

    vec3 soft = texture(scene_texture, uv).rgb * 4.0;
    soft += texture(scene_texture, uv + vec2(offset.x, offset.y)).rgb;
    soft += texture(scene_texture, uv + vec2(-offset.x, offset.y)).rgb;
    soft += texture(scene_texture, uv + vec2(offset.x, -offset.y)).rgb;
    soft += texture(scene_texture, uv + vec2(-offset.x, -offset.y)).rgb;
    out_colour = vec4(soft / 8.0, 1.0);
}
