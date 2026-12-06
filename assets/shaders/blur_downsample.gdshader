shader_type canvas_item;
render_mode unshaded;

// Screen Blur's downsample half: one level of the dual-Kawase chain, the 5-tap
// kernel written into the frame in full.
//
// Dual Kawase rather than one wide ring of taps because the cross-hatching a
// wide single-pass kernel leaves on a voxel edge is the pyramid it does not
// have: each downsample level here is a centre at 4 and four diagonal taps at 1,
// over 8, reaching twice as far as the level before it, and the upsample levels
// then put the picture back together from the widest one. That pair is the cheap
// gaussian, and the one a voxel edge needs to come out smooth rather than
// stepped.
//
// `blur_radius` is the reference implementation's offset in screen pixels and
// `blur_scale` is the pyramid level (1, 2, 4), so the taps sit at half a pixel
// times the offset on the first level and at twice and four times that on the
// next two - the reach a half- then quarter-resolution target would have given
// the same kernel. The passes run at frame resolution: a CanvasItem screen
// texture is the only copy of the frame a pass can read and it cannot be
// sampled into a half-resolution target, so the pyramid is reproduced in the
// offsets instead of in the render targets. The kernels and the reach are the
// reference's; the look is the reference's.
//
// The chain is a PURE blur: every pass writes its kernel rather than mixing it
// into a sharper frame. Mixing a little at every pass leaves each earlier,
// narrower level visible under the wider ones - faint echoes of the x1, x2 and
// x4 outlines around a high-contrast voxel edge - because the frame each pass
// blends into still holds the sharp picture the last one did not remove. So the
// kernels run at full strength and `blur_amount` is the reach instead: 0 is the
// untouched frame (every tap lands on its own texel), 0.2 is half the reference
// offset, and 1 is two and a half times it.
//
// Linear filtering and no repeat for the reasons every screen pass here has
// them: a nearest tap on a screen buffer is a mosaic, and a wrapped edge pulls
// the sky into the bottom of the frame.

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear;

// The blur's reach: 0 leaves the frame untouched (every tap lands on its own
// texel), 1 is two and a half times the reference offset.
uniform float blur_amount : hint_range(0.0, 1.0) = 0.2;

// The reference offset in screen pixels; the taps are half a pixel times this.
uniform float blur_radius : hint_range(1.0, 4.0) = 1.8;

// This pass's pyramid level: 1, 2 or 4.
uniform float blur_scale = 1.0;

// The offset's reach at strength 1: the default 0.2 is half the reference
// offset, and 1 is two and a half times it rather than an unusable smear.
const float STRENGTH_REACH = 2.5;

void fragment() {
	vec2 offset = SCREEN_PIXEL_SIZE * 0.5 * blur_radius * blur_scale * blur_amount * STRENGTH_REACH;
	// Centre 4, four diagonals 1 each, over 8: the reference downsample kernel.
	vec3 soft = texture(screen_texture, SCREEN_UV).rgb * 4.0;
	soft += texture(screen_texture, SCREEN_UV + vec2(offset.x, offset.y)).rgb;
	soft += texture(screen_texture, SCREEN_UV + vec2(-offset.x, offset.y)).rgb;
	soft += texture(screen_texture, SCREEN_UV + vec2(offset.x, -offset.y)).rgb;
	soft += texture(screen_texture, SCREEN_UV + vec2(-offset.x, -offset.y)).rgb;
	soft /= 8.0;
	COLOR = vec4(soft, 1.0);
}
