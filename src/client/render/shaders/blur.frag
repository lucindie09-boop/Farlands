#version 450
// Screen Blur's upsample half: the 8-tap dual-Kawase kernel. Four cardinals at twice the
// offset, 1 each, four diagonals at the offset, 2 each, over 12.
//
// The dual-Kawase upsample half of Screen Blur. p[0] is (scale, radius, amount, 0).

#include "post.glslinc"

const float kStrengthReach = 2.5;

void main() {
    const float scale = params.p[0].x;
    const float radius = params.p[0].y;
    const float amount = params.p[0].z;
    const vec2 step_px = params.screen.zw;
    const vec2 offset = step_px * 0.5 * radius * scale * amount * kStrengthReach;
    const vec2 cardinal = offset * 2.0;

    vec3 soft = texture(scene_texture, uv + vec2(0.0, cardinal.y)).rgb;
    soft += texture(scene_texture, uv - vec2(0.0, cardinal.y)).rgb;
    soft += texture(scene_texture, uv + vec2(cardinal.x, 0.0)).rgb;
    soft += texture(scene_texture, uv - vec2(cardinal.x, 0.0)).rgb;
    soft += texture(scene_texture, uv + offset).rgb * 2.0;
    soft += texture(scene_texture, uv + vec2(-offset.x, offset.y)).rgb * 2.0;
    soft += texture(scene_texture, uv + vec2(offset.x, -offset.y)).rgb * 2.0;
    soft += texture(scene_texture, uv - offset).rgb * 2.0;
    out_colour = vec4(soft / 12.0, 1.0);
}
