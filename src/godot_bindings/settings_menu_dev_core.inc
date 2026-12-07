// Callbacks and state owned by settings_menu.cpp: the shutdown save, and the
// controls table the Controls page and the settings file share.

// The pause menu's action list, in the order the page lists it. One table for the
// page and for the save file, so a rebound action cannot be written under a key
// the page never reads.
static int32_t control_binding_count();
static const char* control_binding_action(int32_t index);
static const char* control_binding_label(int32_t index);

// The frame body, bound for probes: a native `_process` is not callable by name.
void step(double delta) { _process(delta); }
