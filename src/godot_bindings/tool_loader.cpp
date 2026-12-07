// The tool loader's bindings, its two small tables, and the presses that make a tool.

#include "godot_bindings/tool_loader.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

struct ToolEntry {
    const char* name;
    const char* path;
};

constexpr ToolEntry kTools[] = {
    {"liquid_lab", "res://scripts/liquid_texture_lab.gd"},
    {"pose_clone", "res://scripts/pose_clone_debug.gd"},
    {"goblin", "res://scripts/goblin_spawn.gd"},
    {"chunk_borders", "res://scripts/chunk_borders.gd"},
    {"hitboxes", "res://scripts/hitbox_overlay.gd"},
};

struct ActionTool {
    const char* action;
    const char* tool;
};

// The tools that only have a key (with F3 held), action -> tool name. A press makes the
// tool and is handed to it; after that the tool reads the key itself, which is why a name
// already made is skipped and the key cannot toggle its own overlay twice.
constexpr ActionTool kKeyTools[] = {
    {"toggle_chunk_borders", "chunk_borders"},
    {"toggle_hitboxes", "hitboxes"},
};

// G puts a goblin on the aimed block: the same thing the Tools page's button does, without
// the menu in the way. A key rather than the tool's own, because the tool is asked for by
// name from two places already and nothing else about it is an input handler.
constexpr const char* kGoblinTool = "goblin";
constexpr const char* kGoblinAction = "goblin_spawn";

// Autoloads the title does not need, created by ensure_autoload() before the world that
// reads them exists.
constexpr ToolEntry kLazyAutoloads[] = {
    {"SkinManager", "res://scripts/skin_manager.gd"},
    {"BlockManager", "res://scripts/block_manager.gd"},
};

}  // namespace

void ToolLoader::_bind_methods() {
    ClassDB::bind_method(D_METHOD("open_tool", "tool_name", "event"), &ToolLoader::open_tool,
                         DEFVAL(Ref<InputEvent>()));
    ClassDB::bind_method(D_METHOD("ensure_autoload", "autoload_name"), &ToolLoader::ensure_autoload);
    ClassDB::bind_method(D_METHOD("ensure_lazy_autoloads"), &ToolLoader::ensure_lazy_autoloads);
    ClassDB::bind_method(D_METHOD("get_created"), &ToolLoader::get_created);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_created"), "", "get_created");
    ClassDB::bind_method(D_METHOD("get_tools"), &ToolLoader::get_tools);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "TOOLS"), "", "get_tools");
    ClassDB::bind_method(D_METHOD("get_key_tools"), &ToolLoader::get_key_tools);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "KEY_TOOLS"), "", "get_key_tools");
    ClassDB::bind_method(D_METHOD("get_lazy_autoloads"), &ToolLoader::get_lazy_autoloads);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "LAZY_AUTOLOADS"), "", "get_lazy_autoloads");
    ClassDB::bind_method(D_METHOD("_hook_player", "node"), &ToolLoader::hook_player);
    ClassDB::bind_method(D_METHOD("_spawn_dummy"), &ToolLoader::spawn_dummy);
    ClassDB::bind_method(D_METHOD("_spawn_goblin"), &ToolLoader::spawn_goblin);
    ClassDB::bind_method(D_METHOD("_world_is_driven"), &ToolLoader::world_is_driven);
}

Dictionary ToolLoader::get_tools() const {
    Dictionary out;
    for (const ToolEntry& entry : kTools) {
        out[entry.name] = String(entry.path);
    }
    return out;
}

Dictionary ToolLoader::get_key_tools() const {
    Dictionary out;
    for (const ActionTool& entry : kKeyTools) {
        out[entry.action] = String(entry.tool);
    }
    return out;
}

Dictionary ToolLoader::get_lazy_autoloads() const {
    Dictionary out;
    for (const ToolEntry& entry : kLazyAutoloads) {
        out[entry.name] = String(entry.path);
    }
    return out;
}

void ToolLoader::_ready() {
    // A held spawn egg right-clicks through the player's `dummy_spawn` or `goblin_spawn`,
    // and the player arrives with the world: after this in the game, already there in a
    // probe, so both the tree and what is added to it are hooked.
    get_tree()->connect("node_added", Callable(this, "_hook_player"));
    hook_player(get_tree()->get_root()->find_child("Player", true, false));
}

void ToolLoader::hook_player(Node* node) {
    if (node == nullptr || node->get_name() != StringName("Player") ||
        !node->has_signal("dummy_spawn")) {
        return;
    }
    player_ = node;
    if (!node->is_connected("dummy_spawn", Callable(this, "_spawn_dummy"))) {
        node->connect("dummy_spawn", Callable(this, "_spawn_dummy"));
    }
    // The goblin egg's half: an item use, answered by the same tool the G key opens.
    if (node->has_signal("goblin_spawn") &&
        !node->is_connected("goblin_spawn", Callable(this, "_spawn_goblin"))) {
        node->connect("goblin_spawn", Callable(this, "_spawn_goblin"));
    }
}

void ToolLoader::spawn_dummy() {
    Node* tool = open_tool("pose_clone", Ref<InputEvent>());
    if (tool != nullptr) {
        tool->call("spawn");
    }
}

// A held goblin egg: the same spawn the Tools page's button and the G key ask for, so the
// egg cannot make a different goblin than the tool does.
void ToolLoader::spawn_goblin() {
    Node* tool = open_tool(String(kGoblinTool), Ref<InputEvent>());
    if (tool != nullptr) {
        tool->call("spawn");
    }
}

void ToolLoader::_unhandled_input(const Ref<InputEvent>& event) {
    if (event->is_echo()) {
        return;
    }
    if (event->is_action_pressed(StringName(kGoblinAction))) {
        if (world_is_driven()) {
            Node* goblin = open_tool(String(kGoblinTool), Ref<InputEvent>());
            if (goblin != nullptr) {
                goblin->call("spawn");
                get_viewport()->set_input_as_handled();
            }
        }
        return;
    }
    for (const ActionTool& entry : kKeyTools) {
        if (created_.has(String(entry.tool))) {
            continue;
        }
        if (event->is_action_pressed(StringName(entry.action))) {
            open_tool(String(entry.tool), event);
            return;
        }
    }
}

bool ToolLoader::world_is_driven() const {
    // The id, not the pointer: a player freed between frames leaves this one dangling,
    // and `is_instance_valid` is not in godot-cpp's utility set.
    if (player_ == nullptr ||
        !UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(player_->get_instance_id()))) {
        return true;
    }
    const char* screens[] = {"is_chat_open", "is_settings_open", "is_inventory_open",
                             "is_table_menu_open"};
    for (const char* method : screens) {
        if (player_->has_method(method) && static_cast<bool>(player_->call(method))) {
            return false;
        }
    }
    return true;
}

Node* ToolLoader::open_tool(const String& tool_name, const Ref<InputEvent>& event) {
    Variant found = created_.get(tool_name, Variant());
    Node* tool = Object::cast_to<Node>(found);
    const bool made = tool == nullptr;
    if (made) {
        const char* path = nullptr;
        for (const ToolEntry& entry : kTools) {
            if (tool_name == String(entry.name)) {
                path = entry.path;
                break;
            }
        }
        if (path == nullptr) {
            UtilityFunctions::push_error(String("ToolLoader: ") + tool_name +
                                         String(" is not a tool"));
            return nullptr;
        }
        Ref<Script> script =
            Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
        if (script.is_null()) {
            UtilityFunctions::push_error(String("ToolLoader: ") + String(path) +
                                         String(" did not load"));
            return nullptr;
        }
        Variant instance = script->call("new");
        tool = Object::cast_to<Node>(instance);
        if (tool == nullptr) {
            UtilityFunctions::push_error(String("ToolLoader: ") + String(path) +
                                         String(" is not a Node"));
            return nullptr;
        }
        // Input off until after this press has been handed over: one event must not reach
        // the tool twice and toggle it back shut.
        tool->set_process_unhandled_input(false);
        add_child(tool);
        created_[tool_name] = tool;
        tool->call_deferred("set_process_unhandled_input", true);
    }
    if (!event.is_valid()) {
        if (tool->has_method("open")) {
            tool->call("open");
        }
    } else if (made && tool->has_method("_unhandled_input")) {
        tool->call("_unhandled_input", event);
    }
    return tool;
}

Node* ToolLoader::ensure_autoload(const String& autoload_name) {
    Node* root = get_tree()->get_root();
    Node* existing = root->get_node_or_null(NodePath(autoload_name));
    if (existing != nullptr) {
        return existing;
    }
    const char* path = nullptr;
    for (const ToolEntry& entry : kLazyAutoloads) {
        if (autoload_name == String(entry.name)) {
            path = entry.path;
            break;
        }
    }
    if (path == nullptr) {
        UtilityFunctions::push_error(String("ToolLoader: ") + autoload_name +
                                     String(" is not a deferred autoload"));
        return nullptr;
    }
    Ref<Script> script =
        Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
    if (script.is_null()) {
        UtilityFunctions::push_error(String("ToolLoader: ") + String(path) +
                                     String(" did not load"));
        return nullptr;
    }
    Variant instance = script->call("new");
    Node* node = Object::cast_to<Node>(instance);
    if (node == nullptr) {
        UtilityFunctions::push_error(String("ToolLoader: ") + String(path) +
                                     String(" is not a Node"));
        return nullptr;
    }
    node->set_name(autoload_name);
    root->add_child(node);
    return node;
}

void ToolLoader::ensure_lazy_autoloads() {
    for (const ToolEntry& entry : kLazyAutoloads) {
        ensure_autoload(String(entry.name));
    }
}
