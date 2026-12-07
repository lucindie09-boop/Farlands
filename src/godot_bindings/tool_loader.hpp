#ifndef FARLANDS_GODOT_BINDINGS_TOOL_LOADER_HPP
#define FARLANDS_GODOT_BINDINGS_TOOL_LOADER_HPP

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>

// The creator/debug tools, created on first use rather than at boot. Replaces
// scripts/tool_loader.gd.
//
// They used to be autoloads so their keys worked from anywhere, but compiling their
// scripts at boot put ~40 ms in front of the title screen for three tools. Each is
// instantiated here on first use: a tool with a key is handed the same press, so the press
// that creates it also opens it, and the lab and the pose clone are asked for by name from
// the Tools page and the dummy's spawn egg.
//
// The tools themselves are still GDScript for now, so this keeps `load()` and
// `script.new()` exactly as they were: the tool files decide what a tool is, and this node
// only remembers which ones it has made.
class ToolLoader : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS generates operator=
    GDCLASS(ToolLoader, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    ToolLoader() = default;
    ~ToolLoader() override = default;

    static void _bind_methods();

    void _ready() override;
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;

    // Makes `tool_name` if it is not there yet and answers it; null if that name is not a
    // tool. A keyed tool's press is handed over by hand, with the tool's input off until
    // then, so one event cannot reach it twice and toggle it back shut.
    godot::Node* open_tool(const godot::String& tool_name, const godot::Ref<godot::InputEvent>& event);
    // Creates a deferred autoload under `/root` if it is not there yet, and answers the node
    // either way. Called from BootScene; a second call is a lookup.
    godot::Node* ensure_autoload(const godot::String& autoload_name);
    void ensure_lazy_autoloads();

    godot::Dictionary get_created() const { return created_; }
    godot::Dictionary get_tools() const;
    godot::Dictionary get_key_tools() const;
    godot::Dictionary get_lazy_autoloads() const;

private:
    void hook_player(godot::Node* node);
    void spawn_dummy();
    void spawn_goblin();
    // Whether a press belongs to the game rather than to a screen over it: the chat takes
    // letters ("g" is a word) and a menu owns the mouse, so neither may drop a goblin into
    // the world behind it.
    bool world_is_driven() const;

    // Tool name -> script path. Two are asked for by name with no key of their own (the
    // Tools page's buttons, and the dummy egg for the pose clone); the two overlays are
    // reached by a key with F3 held and are made by the press that opens them.
    godot::Dictionary created_;
    // The player, hooked by `hook_player`: a press in the world has to be told apart from a
    // letter typed into the chat or a click on a menu.
    godot::Node* player_ = nullptr;
};

#endif // FARLANDS_GODOT_BINDINGS_TOOL_LOADER_HPP
