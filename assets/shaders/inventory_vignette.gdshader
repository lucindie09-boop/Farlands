shader_type canvas_item;
render_mode unshaded;

// The inventory screen's edge vignette: a soft radial darkening of the outer
// band of the frame, drawn between the gameplay HUD and the inventory panel.
//
// It needs no screen texture, only its own rect: every pixel writes black at an
// alpha the rect's UV decides, and the canvas blend lays that black over whatever
// is drawn beneath - the blurred world, the dim and the HUD. Drawing the falloff
// as alpha rather than as a sampled colour means there is no BackBufferCopy to
// keep and no pass to read back.
//
// `UV * 2 - 1` is -1..1 across the frame, so the length is 0 at the centre, 1 at
// the middle of each edge and about 1.41 in the corners. The band starts at
// `vignette_start` (0.62, so the darkening has the outer third of the frame to
// grow across) and is full by just past the edge, at a low 30% black: enough to
// settle the corners without a visible ring. Smoothstep, not a ring of steps, is
// what makes it a gradient rather than a frame.
//
// The falloff is elliptical in screen space, so all four edge midpoints reach the
// same opacity whatever the window's aspect; only the corners go further, which
// is what a vignette is for.

// Where the darkening begins, as a fraction of the half-extent.
uniform float vignette_start : hint_range(0.0, 1.0) = 0.62;

// The darkening at the edge, in alpha over the frame.
uniform float vignette_alpha : hint_range(0.0, 1.0) = 0.30;

void fragment() {
	vec2 p = UV * 2.0 - 1.0;
	float edge = smoothstep(vignette_start, 1.05, length(p));
	COLOR = vec4(0.0, 0.0, 0.0, edge * vignette_alpha);
}
