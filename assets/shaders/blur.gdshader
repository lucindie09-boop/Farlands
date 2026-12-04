shader_type canvas_item;
render_mode unshaded;

// Farlands' screen blur: the picture softened by a Kawase blur, mixed back over
// itself at `blur_amount`.
//
// Kawase rather than a true gaussian because a screen pass is what it has to be
// cheap on: a gaussian wide enough to read needs dozens of taps a pixel, while a
// Kawase kernel gets the same smooth falloff from four taps per ring - the
// diagonals are the samples a separable gaussian would have taken at those radii
// anyway, and over a moving picture the difference is not one the eye finds.
// Three rings (0.5, 1.5 and 2.5 times `blur_radius` texels out) weighted 0.5 /
// 0.3 / 0.2 give the near ring most of the softness and the far one only its
// halo, so a small radius is a haze and a large one is a smear rather than a
// grid of ghosts.
//
// `blur_amount` is the strength rather than the radius, the same way the invert
// and the sepia are mixes: 0 is the untouched picture, 1 is only the blurred
// one, and the useful setting is low. At the default 0.2 the world stays
// readable and only its hard edges go soft - which is what a screen blur is for
// here, and why the mix is the default rather than a slider that starts sharp.
//
// The kernel is measured in screen pixels through `frame_size` (the overlay
// pushes the viewport's own size, see grain.gdshader for the same reason): a
// radius in pixels is the same softness on every monitor, where one defined as a
// fraction of the frame would be a different blur at every window size.
//
// Alpha is forced opaque: a transparent region anywhere in the stack must not
// punch a hole through the blur instead of being blurred.

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear;

// How much of the blurred picture is mixed over the frame: 0 is the picture
// itself, 1 is only the blur.
uniform float blur_amount : hint_range(0.0, 1.0) = 0.2;

// How far out the outermost ring reaches, in screen pixels.
uniform float blur_radius : hint_range(1.0, 8.0) = 2.0;

// The frame's own size in pixels, the one thing this shader cannot read out of
// the texture it samples. The overlay re-pushes it on `size_changed`.
uniform vec2 frame_size = vec2(1920.0, 1080.0);

// One Kawase ring: the four diagonal taps a distance `radius` texels from the
// fragment. The taps are all the same weight, which is what makes a ring a ring
// rather than a cross - the axis neighbours are the ones a box blur would take,
// and four taps on the diagonals give the rounder falloff a screen blur wants.
vec4 kawase_ring(vec2 uv, vec2 texel, float radius) {
	vec2 offset = texel * radius;
	vec4 sum = texture(screen_texture, uv + vec2(offset.x, offset.y));
	sum += texture(screen_texture, uv + vec2(-offset.x, offset.y));
	sum += texture(screen_texture, uv + vec2(offset.x, -offset.y));
	sum += texture(screen_texture, uv + vec2(-offset.x, -offset.y));
	return sum * 0.25;
}

void fragment() {
	vec2 texel = 1.0 / max(frame_size, vec2(1.0));
	vec3 here = texture(screen_texture, SCREEN_UV).rgb;
	// The three rings, weighted to sum to one, so `blur_amount` is the only
	// thing deciding how far the picture has moved toward the blur.
	vec3 soft = kawase_ring(SCREEN_UV, texel, blur_radius * 0.5).rgb * 0.5;
	soft += kawase_ring(SCREEN_UV, texel, blur_radius * 1.5).rgb * 0.3;
	soft += kawase_ring(SCREEN_UV, texel, blur_radius * 2.5).rgb * 0.2;
	COLOR = vec4(mix(here, soft, blur_amount), 1.0);
}
