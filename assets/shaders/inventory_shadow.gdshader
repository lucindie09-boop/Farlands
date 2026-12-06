shader_type canvas_item;
render_mode unshaded;

// The inventory panel's drop shadow: a soft black halo behind the box, so the
// art's hard black border is separated from the smooth blurred background and the
// panel reads as sitting in front of it rather than pasted on.
//
// The rect this shader draws is the whole screen (its UV is the viewport), so the
// shadow needs no node moving with the panel: the panel's own pixel rect arrives
// as `panel_rect`, and the distance from it decides the alpha. Inside and at the
// edge the black is at `shadow_alpha`; outside it falls off over `blur_px` to
// nothing. `offset_px` shifts the rect down, which puts more shadow under the
// box than over it and is what makes it a drop shadow rather than an outline.
//
// The distance is Euclidean outside the rect (`length(max(d, 0))`), not the
// Chebyshev max, so the corners round off with the blur instead of carrying a
// squared corner out into the halo.

uniform vec2 viewport_size = vec2(1920.0, 1080.0);

// x, y, width, height of the panel in viewport pixels.
uniform vec4 panel_rect = vec4(0.0, 0.0, 0.0, 0.0);

uniform float blur_px = 20.0;
uniform float offset_px = 4.0;
uniform float shadow_alpha = 0.3375;

void fragment() {
	vec2 px = UV * viewport_size;
	vec2 center = panel_rect.xy + panel_rect.zw * 0.5 + vec2(0.0, offset_px);
	vec2 d = abs(px - center) - panel_rect.zw * 0.5;
	float outside = length(max(d, vec2(0.0)));
	float alpha = shadow_alpha * (1.0 - smoothstep(0.0, blur_px, outside));
	COLOR = vec4(0.0, 0.0, 0.0, alpha);
}
