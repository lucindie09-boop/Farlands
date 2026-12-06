extends ShaderOverlay
## N toggles the Screen Blur pass (`blur` in data/shaders.json) on and off, and
## installs the dual-Kawase chain that entry is the end of.
##
## The overlay owns the switch, so the key presses the switch rather than owning
## a blur of its own: it calls the same `set_enabled` the Shaders page's row
## calls, which keeps the menu row and the saved `blur_enabled` in step with what
## is on screen. There is no second path and nothing to keep in sync.
##
## The chain itself is `scripts/blur_chain.gd`, a child node this script adds
## once the overlay is ready: the native class's `_ready` builds the registry's
## passes, and one of them is the chain's last pass. The child is added deferred
## from `_enter_tree` for that reason, and it is a node of its own because the
## native class already owns `_process`, `set_enabled` and `set_value` - a script
## here cannot override a bound native method without the engine's own warning
## turning it into a parse error, and overriding `_ready` would replace the
## native one that builds the stack.
##
## Gameplay only, like the other overlay keys: with the mouse released (a menu,
## the inventory, the chat) the keyboard belongs to whatever is open. The press
## is also swallowed once the blur has been toggled, so a key that reached this
## node cannot then be read as something else.

const BLUR_ID := "blur"
const CHAIN_SCRIPT := preload("res://scripts/blur_chain.gd")


func _enter_tree() -> void:
	# After the native `_ready`: the registry's blur pass has to exist before the
	# chain can be inserted in front of it.
	call_deferred("_install_chain")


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


func _install_chain() -> void:
	if get_node_or_null(NodePath("BlurChain")) != null:
		return
	var chain := CHAIN_SCRIPT.new() as Node
	if chain == null:
		return
	chain.name = "BlurChain"
	add_child(chain)
