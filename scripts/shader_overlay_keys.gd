extends ShaderOverlay
## N toggles the Screen Blur pass (`blur` in data/shaders.json) on and off.
##
## The overlay owns the switch, so the key presses the switch rather than owning
## a blur of its own: it calls the same `set_enabled` the Shaders page's row
## calls, which keeps the menu row and the saved `blur_enabled` in step with what
## is on screen. There is no second path and nothing to keep in sync.
##
## Gameplay only, like the other overlay keys: with the mouse released (a menu,
## the inventory, the chat) the keyboard belongs to whatever is open. The press
## is also swallowed once the blur has been toggled, so a key that reached this
## node cannot then be read as something else.

const BLUR_ID := "blur"


func _unhandled_input(event: InputEvent) -> void:
	var key := event as InputEventKey
	if key == null or not key.pressed or key.is_echo():
		return
	# The physical key first, so N stays under the same finger on a layout that
	# moves the letter; the printed key is the fallback for layouts that do not
	# report a physical position.
	if key.physical_keycode != KEY_N and key.keycode != KEY_N:
		return
	if Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
		return
	set_enabled(BLUR_ID, not is_enabled(BLUR_ID))
	get_viewport().set_input_as_handled()
