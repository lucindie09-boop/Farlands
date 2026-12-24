#version 450
// Anime: the world's picture drawn as an anime frame -- flattened colours, banded shading,
// and ink along the bands' edges.
//
// Ported from assets/shaders/anime.gdshader, a canvas pass over the finished picture.
//
// The ink has two sources. The first is the picture's own edges, which is all a canvas pass
// has. The second is the scene pass's depth, which V1 keeps (`scene_depth`, binding 3): a
// silhouette is a pixel whose neighbour is further away by a share of the nearer distance, so
// a wall against the sky draws a line even when the two are one flat brightness. The depth
// source was added in P3; before it this file said the frame walk had no depth.
//
// p[0] is (flatten, radius in pixels, bands, shading); p[1] is (outline, outline width in
// pixels, saturation, 0); p[2] is (near plane, far plane, depth edge share, 0), which the
// chain fills from the frame it is drawing.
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

// The distance the depth sample at `at` came from, in blocks. The projection is the one
// `src/client/render/vk_camera.cpp` builds (near 0.1, far the camera's plane), unpicked from the depth
// the pass stored: a cleared pixel -- the sky -- is 1.0 and lands on the far plane.
float distance_at(vec2 at) {
    const float near_plane = max(params.p[2].x, 1.0e-4);
    const float far_plane = max(params.p[2].y, near_plane + 1.0e-3);
    const float d = texture(scene_depth, at).r;
    return (near_plane * far_plane) / max(far_plane - d * (far_plane - near_plane), 1.0e-4);
}

// The depth edge: how much further the furthest neighbour is than the nearest of the five
// samples, as a share of that nearest distance. A share, not a number of blocks: a far
// silhouette inks like a near one, a slope inks neither, and a flat sky inks nothing because a
// change is what counts, not the value.
float depth_edge(vec2 at, vec2 step_px) {
    const float here = distance_at(at);
    const float x1 = distance_at(at + vec2(step_px.x, 0.0));
    const float x2 = distance_at(at - vec2(step_px.x, 0.0));
    const float y1 = distance_at(at + vec2(0.0, step_px.y));
    const float y2 = distance_at(at - vec2(0.0, step_px.y));
    const float nearest = max(min(min(x1, x2), min(y1, y2)), 0.05);
    const float furthest =
        max(max(abs(here - x1), abs(here - x2)), max(abs(here - y1), abs(here - y2)));
    const float threshold = max(params.p[2].z, 0.005);
    return smoothstep(threshold, threshold * 4.0, furthest / nearest);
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
    // The silhouette's line, from the depth, beside the band line the colour edge gives: a
    // texture inside one block still takes its band and a wall against the sky takes both.
    const float silhouette = depth_edge(uv, step_px);
    const float weight = max(smoothstep(kInkFloor, kInkCeil, edge), silhouette) * outline;
    colour *= 1.0 - weight * (1.0 - kInkDarkest);

    // The colour punch last, so the ink is not stretched along with the picture.
    const float grey = dot(colour, kLuma);
    colour = mix(vec3(grey), colour, saturation);

    out_colour = vec4(clamp(colour, 0.0, 1.0), 1.0);
}
