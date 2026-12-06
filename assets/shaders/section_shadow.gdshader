shader_type canvas_item;
render_mode unshaded;

// One menu section's shadow: the inventory screen's drop shadow
// (inventory_shadow.gdshader) behind a block of settings rows instead of behind an
// opaque panel.
//
// What differs is where the rect comes from. The inventory's node is the whole
// viewport, so its panel rect arrives in viewport pixels. A section sits inside a
// scroll, so its rect moves; the node is placed at that rect grown by the halo and
// this shader measures in the node's own pixels: `rect_size` is the node's size,
// and `panel_rect` is the section inside it, inset by `blur_px` (plus `offset_px` of
// extra room at the bottom, so the drop shadow's own offset is not what cuts it).
//
// Nothing opaque is laid over this one, so the interior is on screen: it is the
// section's own surface and the same alpha that makes the halo is what makes it.
// Without that the shadow would read as a dark outline drawn around text rather
// than as a plate the text stands on.
//
// The distance is the rounded box's: the corner radius is taken out of both half
// extents first and added back outside the length (`length(max(q, 0)) +
// min(max(q.x, q.y), 0) - r`), so the fade follows a rounded outline and the
// corners are round at every distance rather than only at the tip. With
// `corner_px` at 0 the expression is the square box's, exactly as the inventory's
// shadow measures it.

uniform vec2 rect_size = vec2(1920.0, 1080.0);

// x, y, width, height of the section in this node's pixels.
uniform vec4 panel_rect = vec4(0.0, 0.0, 0.0, 0.0);

uniform float blur_px = 20.0;
uniform float offset_px = 4.0;
uniform float shadow_alpha = 0.3375;
uniform float corner_px = 0.0;

void fragment() {
	vec2 px = UV * rect_size;
	vec2 center = panel_rect.xy + panel_rect.zw * 0.5 + vec2(0.0, offset_px);
	vec2 q = abs(px - center) - max(panel_rect.zw * 0.5 - vec2(corner_px), vec2(0.0));
	float distance_out = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - corner_px;
	float alpha = shadow_alpha * (1.0 - smoothstep(0.0, blur_px, max(distance_out, 0.0)));
	COLOR = vec4(0.0, 0.0, 0.0, alpha);
}
