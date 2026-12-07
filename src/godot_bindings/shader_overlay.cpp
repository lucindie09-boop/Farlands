// The native ShaderOverlay node (scripts/shader_overlay.gd): the bindings and the
// registry, the public API the settings menu calls, and the walk that hands a vertex
// effect's knobs to the engine. The layer builders are in shader_overlay_layers.cpp
// and the frame body -- histories, camera effects, frame size -- in
// shader_overlay_process.cpp.

#include "godot_bindings/shader_overlay.hpp"

#include "godot_bindings/cached_node.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <string>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace {

constexpr const char* kDefinitionsPath = "res://data/shaders.json";

// The knobs each vertex effect hands the engine, in the order the effect's own
// method takes them. This is the culling arithmetic's list, not the menu's: the
// water's ripple moves the surface sideways and the boxes already carry more slack
// than its whole slider.
const std::unordered_map<std::string, std::vector<std::string>>& engine_knobs() {
    static const std::unordered_map<std::string, std::vector<std::string>> knobs = {
        {"bend", {"world_bend", "world_bend_radius", "world_bend_rise"}},
        {"horizon", {"world_horizon_radius"}},
    };
    return knobs;
}

const std::vector<std::string>& knobs_for(const String& id) {
    const auto& all = engine_knobs();
    const auto it = all.find(id.utf8().get_data());
    static const std::vector<std::string> none;
    return it == all.end() ? none : it->second;
}

}  // namespace

void ShaderOverlay::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_definitions"), &ShaderOverlay::get_definitions);
    ClassDB::bind_method(D_METHOD("get_shader_ids"), &ShaderOverlay::get_shader_ids);
    ClassDB::bind_method(D_METHOD("get_kinds"), &ShaderOverlay::get_kinds);
    ClassDB::bind_method(D_METHOD("get_shader_name", "id"), &ShaderOverlay::get_shader_name);
    ClassDB::bind_method(D_METHOD("is_enabled", "id"), &ShaderOverlay::is_enabled);
    ClassDB::bind_method(D_METHOD("set_enabled", "id", "enabled"), &ShaderOverlay::set_enabled);
    ClassDB::bind_method(D_METHOD("get_value", "id", "key"), &ShaderOverlay::get_value);
    ClassDB::bind_method(D_METHOD("set_value", "id", "key", "value"),
                         &ShaderOverlay::set_value);
    // The frame body, bound for the probes: a native `_process` is a virtual and
    // cannot be called from GDScript.
    ClassDB::bind_method(D_METHOD("step", "delta"), &ShaderOverlay::step);
    ClassDB::bind_method(D_METHOD("install_blur_chain"), &ShaderOverlay::install_blur_chain);
    ClassDB::bind_method(D_METHOD("handle_input", "event"), &ShaderOverlay::handle_input);
}

void ShaderOverlay::_ready() {
    // The layers are decoration: the pointer belongs to whatever HUD art is under
    // them, exactly like the god-rays overlay.
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    // Corner anchors, not the scene's full-rect ones: this node's parent is a
    // CanvasLayer, not a Control, and a full-rect preset on it has been seen to leave
    // the node at zero size -- a stack of zero-sized rects with no error.
    set_anchors_preset(Control::PRESET_TOP_LEFT);
    set_size(get_viewport()->get_visible_rect().size);
    load_definitions();
    for (int i = 0; i < definitions_.size(); ++i) {
        const Dictionary definition = definitions_[i];
        build_layer(definition);
    }
    push_frame_size();
    // The patterns a shader measures are counted in frame pixels, so a resized window
    // has to tell them how many there are now.
    get_viewport()->connect("size_changed",
                            callable_mp(this, &ShaderOverlay::push_frame_size));
    // Deferred, because a sibling's `_ready` may not have run yet and the engine is a
    // sibling. Pushed once even though nothing has changed: the engine starts with the
    // vertex effects off and has to be told that they exist at all.
    callable_mp(this, &ShaderOverlay::push_vertex_effects).call_deferred();
    // The Screen Blur key and the chain it feeds. The node takes the press itself
    // because it belongs to gameplay: with the mouse released the keyboard belongs to
    // whatever is open.
    set_process_unhandled_input(true);
    // Deferred for the registry's sake: the blur pass has to exist before the chain can
    // be inserted in front of it.
    callable_mp(this, &ShaderOverlay::install_blur_chain).call_deferred();
}

void ShaderOverlay::_unhandled_input(const Ref<InputEvent>& event) {
    if (handle_input(event)) {
        get_viewport()->set_input_as_handled();
    }
}

bool ShaderOverlay::handle_input(const Ref<InputEvent>& event) {
    const Ref<InputEventKey> key = event;
    if (!key.is_valid() || !key->is_pressed() || key->is_echo()) {
        return false;
    }
    // The physical key first, so N stays under the same finger on a layout that moves
    // the letter; the printed key is the fallback for layouts that do not report one.
    if (key->get_physical_keycode() != Key::KEY_N && key->get_keycode() != Key::KEY_N) {
        return false;
    }
    if (Input::get_singleton()->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED) {
        return false;
    }
    // Presses the same switch the Shaders page's row calls, so what is on screen and
    // what the menu shows cannot disagree.
    set_enabled("blur", !is_enabled("blur"));
    return true;
}

void ShaderOverlay::install_blur_chain() {
    if (get_node_or_null("BlurChain") != nullptr) {
        return;
    }
    const Ref<Resource> loaded =
        ResourceLoader::get_singleton()->load("res://scripts/blur_chain.gd");
    const Ref<Script> script = loaded;
    if (!script.is_valid()) {
        return;
    }
    Node* chain = Object::cast_to<Node>(script->call("new"));
    if (chain == nullptr) {
        return;
    }
    chain->set_name("BlurChain");
    add_child(chain);
}

Array ShaderOverlay::get_definitions() const { return definitions_; }

Array ShaderOverlay::get_shader_ids() const {
    Array ids;
    for (int i = 0; i < definitions_.size(); ++i) {
        const Dictionary definition = definitions_[i];
        ids.push_back(String(definition.get("id", String())));
    }
    return ids;
}

Array ShaderOverlay::get_kinds() const { return kinds_; }

String ShaderOverlay::get_shader_name(const String& id) const {
    for (int i = 0; i < definitions_.size(); ++i) {
        const Dictionary definition = definitions_[i];
        if (String(definition.get("id", String())) == id) {
            return String(definition.get("name", id));
        }
    }
    return id;
}

bool ShaderOverlay::is_enabled(const String& id) const {
    return bool(enabled_.get(id, false));
}

void ShaderOverlay::set_enabled(const String& id, bool enabled) {
    LayerState* found = layer_for(id);
    if (found == nullptr) {
        return;
    }
    enabled_[id] = enabled;
    LayerState& layer = *found;
    if (layer.rect != nullptr) {
        layer.rect->set_visible(enabled);
        if (layer.history.active) {
            // Switched on, the pass spends one frame with nothing behind it, so the
            // trail starts at the frame it was switched on in; switched off, what it
            // was fed is blanked. Both happen in the history walk.
            layer.history.priming = enabled ? 1 : 0;
            if (!enabled) {
                set_previous_frame(layer, blank_frame());
            }
        }
        // An off pass makes no copy, so it costs nothing and does not stand between
        // an on pass and the one before it.
        if (layer.copy != nullptr) {
            layer.copy->set_visible(enabled);
            layer.copy->set_copy_mode(enabled ? BackBufferCopy::COPY_MODE_VIEWPORT
                                              : BackBufferCopy::COPY_MODE_DISABLED);
        }
    } else {
        // A material effect is not something that can be hidden: the switch is the
        // effect's own strength multiplied by nothing. A camera effect is the same in
        // kind -- the switch is state its driver reads.
        push(layer, layer.enable_key, enabled ? 1.0 : 0.0);
        if (layer.kind == "camera" && !enabled) {
            // Off, the write of the frame before is undone now rather than waiting
            // for a `_process` that will not reach it again.
            camera_restore(layer);
        }
        // Only a material or camera effect changes what the engine is told: a pass is
        // hidden or shown and the chunks are exactly where they were. Deferring from
        // both branches walked every resident chunk for a CRT toggle, which is work
        // the script never did.
        callable_mp(this, &ShaderOverlay::push_vertex_effects).call_deferred();
    }
}

Variant ShaderOverlay::get_value(const String& id, const String& key) const {
    const Dictionary values = values_.get(id, Dictionary());
    return values.get(key, Variant());
}

void ShaderOverlay::set_value(const String& id, const String& key, const Variant& value) {
    if (!values_.has(id)) {
        return;
    }
    // The Dictionary is shared: this mutates the stored one, there is no copy to
    // assign back.
    Dictionary values = values_[id];
    values[key] = value;
    if (LayerState* layer = layer_for(id)) {
        push(*layer, key, value);
    }
    callable_mp(this, &ShaderOverlay::push_vertex_effects).call_deferred();
}

void ShaderOverlay::load_definitions() {
    const Ref<FileAccess> file = FileAccess::open(kDefinitionsPath, FileAccess::READ);
    if (file.is_null()) {
        UtilityFunctions::push_error("Failed to load shaders.json");
        return;
    }
    const String json_text = file->get_as_text();
    file->close();

    Ref<JSON> json;
    json.instantiate();
    const Error parse_err = json->parse(json_text);
    if (parse_err != OK) {
        UtilityFunctions::push_error(String("Failed to parse shaders.json: ") +
                                     json->get_error_message());
        return;
    }
    const Variant data = json->get_data();
    // Written unconditionally, as the script's `... if ... else []` was: a malformed
    // root leaves empty arrays rather than whatever a second load found before.
    definitions_ = Array();
    kinds_ = Array();
    if (data.get_type() == Variant::DICTIONARY) {
        const Dictionary dictionary = data;
        definitions_ = dictionary.get("shaders", Array());
        kinds_ = dictionary.get("kinds", Array());
    }
}

void ShaderOverlay::build_layer(const Dictionary& definition) {
    const String id = definition.get("id", String());
    if (id.is_empty()) {
        UtilityFunctions::push_error("shaders.json: an effect has no id");
        return;
    }
    if (layer_index_.find(id.utf8().get_data()) != layer_index_.end()) {
        // The script's id -> layer Dictionary kept the newest layer and left the
        // older nodes alive, so a duplicate id was two live stacks and one switch.
        // One id owns one layer here, and the registry is data that can be edited.
        UtilityFunctions::push_error(String("shaders.json: duplicate id ") + id);
        return;
    }
    const String kind = definition.get("kind", String("screen"));
    LayerState layer;
    layer.id = id;
    layer.kind = kind;
    bool built = false;
    if (kind == "vertex" || kind == "texture") {
        built = build_material_effect(definition, layer);
    } else if (kind == "camera") {
        build_camera_effect(layer);
        built = true;
    } else {
        built = build_pass(definition, kind, id, layer);
    }
    if (!built) {
        return;
    }

    enabled_[id] = bool(definition.get("enabled", false));
    Dictionary values;
    const Array params = definition.get("params", Array());
    for (int i = 0; i < params.size(); ++i) {
        const Dictionary param = params[i];
        const String key = param.get("key", String());
        if (key.is_empty()) {
            continue;
        }
        if (!layer.uniforms.has(key)) {
            UtilityFunctions::push_warning("shaders.json: " + id + " has no uniform " + key);
        }
        const Variant value = param.get("default", 0.0);
        values[key] = value;
        push(layer, key, value);
    }
    values_[id] = values;

    layer_index_[id.utf8().get_data()] = layers_.size();
    layers_.push_back(layer);
    set_enabled(id, bool(enabled_.get(id, false)));
}

ShaderOverlay::LayerState* ShaderOverlay::layer_for(const String& id) {
    const auto it = layer_index_.find(id.utf8().get_data());
    return it == layer_index_.end() ? nullptr : &layers_[it->second];
}

const ShaderOverlay::LayerState* ShaderOverlay::layer_for(const String& id) const {
    const auto it = layer_index_.find(id.utf8().get_data());
    return it == layer_index_.end() ? nullptr : &layers_[it->second];
}

void ShaderOverlay::push(LayerState& layer, const String& key, const Variant& value) {
    if (layer.materials.empty() || key.is_empty()) {
        return;
    }
    if (!layer.uniforms.has(key)) {
        return;
    }
    for (const Ref<ShaderMaterial>& material : layer.materials) {
        material->set_shader_parameter(key, value);
    }
}

Array ShaderOverlay::vertex_methods() const {
    Array methods;
    for (int i = 0; i < definitions_.size(); ++i) {
        const Dictionary definition = definitions_[i];
        if (String(definition.get("kind", String("screen"))) == "vertex") {
            methods.push_back(String("set_world_") + String(definition.get("id", String())));
        }
    }
    return methods;
}

bool ShaderOverlay::can_take_vertex_effects(Node* node) const {
    if (node == nullptr) {
        return false;
    }
    const Array methods = vertex_methods();
    if (methods.is_empty()) {
        return false;
    }
    for (int i = 0; i < methods.size(); ++i) {
        if (!node->has_method(String(methods[i]))) {
            return false;
        }
    }
    return true;
}

Node* ShaderOverlay::find_world() {
    Node* node = this;
    while (node != nullptr) {
        if (can_take_vertex_effects(node)) {
            return node;
        }
        const Array children = node->get_children();
        for (int i = 0; i < children.size(); ++i) {
            Node* child = Object::cast_to<Node>(children[i]);
            if (can_take_vertex_effects(child)) {
                return child;
            }
        }
        node = node->get_parent();
    }
    return nullptr;
}

void ShaderOverlay::push_vertex_effects() {
    Node* world = VoxelEngine::resolve_cached<Node>(world_id_);
    if (world == nullptr || !can_take_vertex_effects(world)) {
        world = find_world();
        VoxelEngine::cache_object(world_id_, world);
        if (world == nullptr) {
            return;
        }
    }
    for (int i = 0; i < definitions_.size(); ++i) {
        const Dictionary definition = definitions_[i];
        if (String(definition.get("kind", String("screen"))) != "vertex") {
            continue;
        }
        const String id = definition.get("id", String());
        const String method = String("set_world_") + id;
        if (!world->has_method(method)) {
            UtilityFunctions::push_error(
                "shader_overlay: the vertex effect '" + id + "' needs " + method +
                " and the engine has no such method");
            continue;
        }
        const Dictionary values = values_.get(id, Dictionary());
        Array args;
        args.push_back(bool(enabled_.get(id, false)));
        for (const std::string& knob : knobs_for(id)) {
            args.push_back(double(values.get(String(knob.c_str()), 0.0)));
        }
        world->callv(method, args);
    }
}
