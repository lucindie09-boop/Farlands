#ifndef FARLANDS_GODOT_BINDINGS_SHADER_OVERLAY_HPP
#define FARLANDS_GODOT_BINDINGS_SHADER_OVERLAY_HPP

#include <godot_cpp/classes/back_buffer_copy.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// The screen-effect stack: the live state of every entry in data/shaders.json and the
// nodes that draw it, ported from scripts/shader_overlay.gd.
//
// The script's five kinds are the five things an effect can be: a `screen` or `world`
// pass gets a full-screen ColorRect, a ShaderMaterial and its own BackBufferCopy (the
// copy is what lets several reading passes stack: each sees the frame as drawn up to
// where it sits); a `vertex` or `texture` effect gets no rect and instead moves the
// uniforms on the world's own materials, loaded rather than instantiated; a `camera`
// effect gets nothing at all and writes the camera's h/v offset itself in `_process`,
// taking its own write back off before the next one. A pass whose shader declares
// `previous_frame` gets a pair of SubViewports that capture alternate frames and hand
// the older one over, which is the one thing a reading pass cannot get for itself.
//
// The class keeps the script's public surface exactly -- get_definitions,
// get_shader_ids, get_kinds, get_shader_name, is_enabled, set_enabled, get_value,
// set_value -- because the settings menu is the only writer of the saved settings and
// calls them by these names. `step` is the frame body, bound for the probes (a native
// `_process` is a virtual, not callable by name).
class ShaderOverlay : public godot::Control {
    GDCLASS(ShaderOverlay, godot::Control)

public:
    ShaderOverlay() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    // N toggles the Screen Blur pass and installs the dual-Kawase chain that entry is
    // the end of. It used to be a script on this node (scripts/shader_overlay_keys.gd);
    // a script here cannot override a bound native method without the engine's own
    // warning turning it into a parse error, so the node owns both.
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;
    // The key handling itself, bound for probes: an injected event through the real
    // input pipeline needs a window and a frame, and what is worth pinning is which
    // presses count. Returns whether the press was the overlay's.
    bool handle_input(const godot::Ref<godot::InputEvent>& event);
    void step(double delta) { _process(delta); }

    godot::Array get_definitions() const;
    godot::Array get_shader_ids() const;
    godot::Array get_kinds() const;
    godot::String get_shader_name(const godot::String& id) const;
    bool is_enabled(const godot::String& id) const;
    void set_enabled(const godot::String& id, bool enabled);
    godot::Variant get_value(const godot::String& id, const godot::String& key) const;
    void set_value(const godot::String& id, const godot::String& key,
                   const godot::Variant& value);

    // The two viewports a previous-frame pass alternates between. Both exist from
    // load; `writing` is the one capturing this frame and the other holds the frame
    // before it. `priming` spends one frame with both filling and a blank behind the
    // pass, so a trail starts at the frame it was switched on in.
    struct HistoryState {
        godot::SubViewport* first = nullptr;
        godot::SubViewport* second = nullptr;
        int writing = 0;
        int priming = 0;
        bool active = false;
    };

    // One entry of the registry, built. `rect`/`copy` are the pass's own nodes; a
    // material or camera effect has neither. `materials` is the pass's ShaderMaterial
    // or the world's own materials; `uniforms` is the set of names they declare, so a
    // parameter or switch the shader does not have is not pushed at it. The camera
    // driver's state lives here too: what it last wrote (`applied`), the held jitter
    // step (`offset`) and that step's clock.
    //
    // The child pointers are owned by this node (they are created in the builders and
    // never handed out); freeing one independently would leave this struct dangling,
    // which is the ownership rule `cached_node.hpp` exists for elsewhere. They are
    // kept as pointers because a pass reads its rect and copy every frame and they
    // cannot outlive their owner in normal use.
    struct LayerState {
        godot::String id;
        godot::String kind;
        godot::ColorRect* rect = nullptr;
        godot::BackBufferCopy* copy = nullptr;
        std::vector<godot::Ref<godot::ShaderMaterial>> materials;
        godot::Dictionary uniforms;
        godot::String enable_key;
        HistoryState history;
        godot::Vector2 applied;
        godot::Vector2 offset;
        double clock = 0.0;
    };

private:
    // The chain the blur pass is the end of, added once the registry's passes exist.
    void install_blur_chain();
    void load_definitions();
    void build_layer(const godot::Dictionary& definition);
    bool build_pass(const godot::Dictionary& definition, const godot::String& kind,
                    const godot::String& id, LayerState& layer);
    void build_history(const godot::String& id, HistoryState& history);
    void build_camera_effect(LayerState& layer);
    bool build_material_effect(const godot::Dictionary& definition, LayerState& layer);
    godot::Dictionary uniform_names(const godot::Ref<godot::Shader>& shader) const;

    LayerState* layer_for(const godot::String& id);
    const LayerState* layer_for(const godot::String& id) const;

    // The one place a value or a switch reaches the materials it names. A key the
    // layer's shader does not declare is dropped silently (the registry's warning is
    // made once, at load, by build_layer).
    void push(LayerState& layer, const godot::String& key, const godot::Variant& value);

    // The engine half of a vertex effect: the world's own boxes have to grow to where
    // the shaders put the geometry, and only it can do that. Called deferred, because
    // a menu row building calls it once per row and each call walks every chunk.
    void push_vertex_effects();
    godot::Node* find_world();
    bool can_take_vertex_effects(godot::Node* node) const;
    godot::Array vertex_methods() const;

    void push_frame_size();
    void resize_history(HistoryState& history, const godot::Vector2& frame);
    void advance_histories();
    void set_previous_frame(LayerState& layer, const godot::Ref<godot::Texture2D>& frame);
    godot::Ref<godot::Texture2D> blank_frame();

    void process_camera_effect(LayerState& layer, double delta);
    godot::Vector2 camera_jitter_motion(LayerState& layer, const godot::Dictionary& values,
                                        double delta);
    void camera_restore(LayerState& layer);

    // The registry in file order, returned as the JSON's own dictionaries: the menu
    // reads `id`, `name`, `kind`, `params` and `label` out of them.
    godot::Array definitions_;
    godot::Array kinds_;
    // Insertion-ordered layers (the script's Dictionary order) with an id index.
    std::vector<LayerState> layers_;
    std::unordered_map<std::string, std::size_t> layer_index_;
    godot::Dictionary enabled_;
    godot::Dictionary values_;
    // The scene's engine, if one can take every vertex method. Found by walking out
    // and cached as an instance ID (a raw pointer would dangle); re-found when it
    // leaves the tree.
    uint64_t world_id_ = 0;
    godot::Ref<godot::Texture2D> blank_;
};

#endif  // FARLANDS_GODOT_BINDINGS_SHADER_OVERLAY_HPP
