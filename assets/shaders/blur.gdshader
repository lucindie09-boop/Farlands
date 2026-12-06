shader_type canvas_item;
render_mode unshaded;

// Screen Blur's upsample half: one level of the dual-Kawase chain, the 8-tap
// kernel written into the frame in full. Registered
// as the `blur` entry and drawn last, so the Shaders page's row switches the
// whole chain and the frame ends on this pass's output.
//
// The kernel is the reference's: the four cardinal neighbours at twice the
// offset, 1 each, and the four diagonals at the offset, 2 each, over 12. Sampling
// the smaller level's picture at those distances is what turns the downsample
// chain's widest level back into a full picture without the staircase a single
// wide pass leaves; the diagonals carry twice the weight because they are the
// two directions the wider level has no pixel between.
//
// `blur_radius` is the reference offset in screen pixels and `blur_scale` is
// this pass's pyramid level (4, 2, 1 from the smallest level back up), so the
// taps span what the half- and quarter-resolution targets would have spanned.
// The chain runs at frame resolution because a CanvasItem screen texture is the
// only copy of the frame a pass can read and it cannot be rendered into a
// half-resolution target; the offsets carry the pyramid instead. The kernels
// and the reach are the reference's, which is what the picture needs.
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

// This pass's pyramid level: 4, 2 or 1 on the way back up.
uniform float blur_scale = 1.0;

// The offset's reach at strength 1: the default 0.2 is half the reference
// offset, and 1 is two and a half times it rather than an unusable smear.
const float STRENGTH_REACH = 2.5;

void fragment() {
	vec2 offset = SCREEN_PIXEL_SIZE * 0.5 * blur_radius * blur_scale * blur_amount * STRENGTH_REACH;
	vec2 cardinal = offset * 2.0;
	// Four cardinals 1 each, four diagonals 2 each, over 12: the reference
	// upsample kernel.
	vec3 soft = texture(screen_texture, SCREEN_UV + vec2(0.0, cardinal.y)).rgb;
	soft += texture(screen_texture, SCREEN_UV - vec2(0.0, cardinal.y)).rgb;
	soft += texture(screen_texture, SCREEN_UV + vec2(cardinal.x, 0.0)).rgb;
	soft += texture(screen_texture, SCREEN_UV - vec2(cardinal.x, 0.0)).rgb;
	soft += texture(screen_texture, SCREEN_UV + offset).rgb * 2.0;
	soft += texture(screen_texture, SCREEN_UV + vec2(-offset.x, offset.y)).rgb * 2.0;
	soft += texture(screen_texture, SCREEN_UV + vec2(offset.x, -offset.y)).rgb * 2.0;
	soft += texture(screen_texture, SCREEN_UV - offset).rgb * 2.0;
	soft /= 12.0;
	COLOR = vec4(soft, 1.0);
}
