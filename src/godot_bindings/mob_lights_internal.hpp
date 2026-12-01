#ifndef FARLANDS_GODOT_BINDINGS_MOB_LIGHTS_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_MOB_LIGHTS_INTERNAL_HPP

#include <godot_cpp/variant/string_name.hpp>

// The names both halves of MobLights pass across the engine border. Function-local
// statics, built on first use after the extension has initialised, so this header
// can include them without a namespace-scope Godot object.
namespace MobLightsDetail {

inline const godot::StringName& goblin_group() {
    static const godot::StringName name("goblin");
    return name;
}

inline const godot::StringName& set_entity_lights() {
    static const godot::StringName name("set_entity_lights");
    return name;
}

inline const godot::StringName& hand_field_main() {
    static const godot::StringName name("main_hand_item");
    return name;
}

inline const godot::StringName& hand_field_off() {
    static const godot::StringName name("offhand_item");
    return name;
}

inline const godot::StringName& getter_main() {
    static const godot::StringName name("get_main_hand_item");
    return name;
}

inline const godot::StringName& getter_off() {
    static const godot::StringName name("get_offhand_item");
    return name;
}

inline const godot::StringName& at_main() {
    static const godot::StringName name("get_main_hand_position");
    return name;
}

inline const godot::StringName& at_off() {
    static const godot::StringName name("get_offhand_position");
    return name;
}

} // namespace MobLightsDetail

#endif // FARLANDS_GODOT_BINDINGS_MOB_LIGHTS_INTERNAL_HPP
