#version 450
// Anime: the world's picture drawn as an anime frame -- flattened colours, banded shading,
// and ink along the bands' edges.
//
// Ported from assets/shaders/anime.gdshader, which is a canvas pass over the finished
// picture. V1's frame walk has no depth buffer to compare neighbours in, and neither does
// Godot's canvas, so the ink is the picture's own edges and not the world's geometry: a wall
// and a sky of one brightness are one flat region here.
//
// p[0] is (flatten, radius in pixels, bands, shading); p[1] is (outline, outline width in
// pixels, saturation, 0).
//
// The flatten is Kuwahara's: four windows around the pixel, one per quadrant, and the
// flattest one's mean colour wins. The game averages every pixel of each window; this walks
// a 3x3 grid of samples across each window instead, so a radius of 3 costs 36 reads rather
// than 169. The pick is the same one, and the surfaces either side of an edge come out flat
// while the edge itself comes out sharper than it went in.

#include "post.glslinc"

const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);
// The ink's ramp, in bands of the shading: a line starts at 0.35 of a band and is full at
// 1.6. The darkest it goes is 0.12, because a line that reaches black loses the colour of
// the shadowed side it is drawn along.
const float kInkFloor = 0.35;
const float kInkCeil = 1.6;
const float kInkDarkest = 0.12;

// One quadrant's mean colour and its spread, over a 3x3 grid of samples.
void window(vec2 centre, vec2 offset, float radius, out vec3 mean, out float spread) {
    const vec2 step_px = params.screen.zw * max(radius, 1.0);
    vec3 sum = vec3(0.0);
    vec3 sum_sq = vec3(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec3 sample_colour =
                texture(scene_texture, centre + offset * step_px + vec2(x, y) * step_px).rgb;
            sum += sample_colour;
            sum_sq += sample_colour * sample_colour;
        }
    }
    mean = sum / 9.0;
    const vec3 variance = max(sum_sq / 9.0 - mean * mean, vec3(0.0));
    spread = variance.r + variance.g + variance.b;
}

// The stepped brightness: the frame's own shading banded into `bands` flats, softened over a
// third of a band so a gradient does not read as banding.
float shaded(float brightness, float bands, float shading) {
    const float scaled = clamp(brightness, 0.0, 1.0) * bands;
    const float lower = floor(scaled);
    const float fraction = scaled - lower;
    const float soft = fraction < (1.0 / 3.0) ? 0.0 : min((fraction - 1.0 / 3.0) * 1.5, 1.0);
    const float stepped = (lower + soft) / bands;
    return mix(brightness, stepped, clamp(shading, 0.0, 1.0));
}

// The banded brightness at a uv, for the ink's Sobel.
float band_at(vec2 at, float bands, float shading) {
    return shaded(dot(texture(scene_texture, at).rgb, kLuma), bands, shading);
}

void main() {
    const float flatten = clamp(params.p[0].x, 0.0, 1.0);
    const float radius = max(params.p[0].y, 1.0);
    const float bands = max(floor(params.p[0].z + 0.5), 2.0);
    const float shading = clamp(params.p[0].w, 0.0, 1.0);
    const float outline = clamp(params.p[1].x, 0.0, 1.0);
    const float width = max(params.p[1].y, 1.0);
    const float saturation = params.p[1].z;

    const vec3 here = texture(scene_texture, uv).rgb;

    // The flattest quadrant of the four, and its mean colour.
    vec3 means[4];
    float spreads[4];
    window(uv, vec2(-1.0, -1.0), radius, means[0], spreads[0]);
    window(uv, vec2(1.0, -1.0), radius, means[1], spreads[1]);
    window(uv, vec2(-1.0, 1.0), radius, means[2], spreads[2]);
    window(uv, vec2(1.0, 1.0), radius, means[3], spreads[3]);
    int flattest = 0;
    for (int i = 1; i < 4; ++i) {
        if (spreads[i] < spreads[flattest]) flattest = i;
    }
    vec3 colour = mix(here, means[flattest], flatten);

    // The shading, banded, then the ink over the banded brightness: the step map is what
    // draws the line, so texture that stays inside a flat draws none.
    const float brightness = dot(colour, kLuma);
    const float flat_brightness = shaded(brightness, bands, shading);
    colour *= brightness > 1.0e-4 ? flat_brightness / brightness : 1.0;

    const vec2 step_px = params.screen.zw * width;
    const float left = band_at(uv - vec2(step_px.x, 0.0), bands, shading);
    const float right = band_at(uv + vec2(step_px.x, 0.0), bands, shading);
    const float down = band_at(uv - vec2(0.0, step_px.y), bands, shading);
    const float up = band_at(uv + vec2(0.0, step_px.y), bands, shading);
    // In bands, not in brightness: a jump of a whole flat is one, and the ramp above turns
    // that into ink.
    const float edge = (abs(right - left) + abs(up - down)) * bands;
    const float weight = smoothstep(kInkFloor, kInkCeil, edge) * outline;
    colour *= 1.0 - weight * (1.0 - kInkDarkest);

    // The colour punch last, so the ink is not stretched along with the picture.
    const float grey = dot(colour, kLuma);
    colour = mix(vec3(grey), colour, saturation);

    out_colour = vec4(clamp(colour, 0.0, 1.0), 1.0);
}
