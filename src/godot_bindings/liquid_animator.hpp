#ifndef FARLANDS_GODOT_BINDINGS_LIQUID_ANIMATOR_HPP
#define FARLANDS_GODOT_BINDINGS_LIQUID_ANIMATOR_HPP

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// The world's own liquid animation, native. Replaces the liquid animation script, and is
// the `LiquidAnimator` autoload.
//
// The Liquid Texture Lab authors a strip and its Live button pushes frames into the
// world's texture array, but both only exist while the panel is up. This node is the other
// half: it animates every liquid in the game, from the moment a world exists, by the same
// route (ChunkManager.push_texture_frame -> Texture2DArray.update_layer) so a pool of
// water, a lava flow and a splash of acid all ripple as the player walks past them.
//
// Where a liquid's animation comes from, in order:
//   1. user://liquids/<liquid>.json — a strip saved in the Lab and bound to that liquid.
//      The settings in that file are re-generated here, so what animates is what the Lab
//      showed, byte for byte: the generator is deterministic and its seed travels in the
//      settings. Nothing reads the saved PNG.
//   2. the built-in preset for that liquid (LiquidTextureGen::default_settings), so
//      water, lava and acid animate out of the box with no saved strip at all.
//
// Two rules are load-bearing and are kept exactly:
//   * Hold time is `frame_time` game ticks, and a looping strip advances from its last
//     frame to index 1 rather than 0 (index 0 already played as the last frame — see
//     liquid_texture.hpp), so the world and the Lab show the same animation at the same
//     speed.
//   * A GPU-compressed texture array cannot take a raw RGBA frame and nothing on the CPU
//     can build a matching compressed chain, so while this node animates it turns texture
//     compression OFF for the session and puts the user's setting back when it stops.
class LiquidAnimator : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(LiquidAnimator, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    LiquidAnimator() = default;
    ~LiquidAnimator() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;

    // Turn world animation on or off. Off also puts every layer this node wrote back to
    // its PNG, so the world looks exactly as it did before this ran.
    void set_enabled(bool value);
    [[nodiscard]] bool is_enabled() const { return enabled_; }
    [[nodiscard]] bool get_allow_compression_flip() const { return allow_compression_flip_; }
    void set_allow_compression_flip(bool value) { allow_compression_flip_ = value; }

    // Forget everything known about one liquid and rebuild it from disk on the next tick.
    // The Lab calls this after binding a strip to a liquid.
    void reload(const godot::String& liquid);
    // Stop touching one liquid's layer for a while (the Lab's Live button owns it while
    // the player is tuning), then hand it back.
    void pause(const godot::String& liquid);
    void resume(const godot::String& liquid);
    // The strip bound to a liquid, or "" when it is running its built-in preset.
    [[nodiscard]] godot::String bound_name(const godot::String& liquid) const;
    // Per-liquid description of what is happening, for the Lab's status line and probes.
    [[nodiscard]] godot::Dictionary get_status() const;

private:
    struct State {
        godot::Dictionary settings;
        std::vector<godot::Ref<godot::Image>> frames;
        bool looped = false;
        int32_t hold = 3;
        int32_t frame = 0;
        int32_t pushed = -1;
        double accum = 0.0;
        bool ready = false;
        bool paused = false;
        godot::String source;
        godot::String note;
    };

    [[nodiscard]] State& state_for(const godot::String& liquid);
    void reset(State& state);
    [[nodiscard]] godot::Node* chunk_manager();
    [[nodiscard]] bool prepare(const godot::String& liquid, State& state);
    [[nodiscard]] bool build(const godot::String& liquid, State& state);
    void advance(State& state, double delta);
    void advance_frame(State& state);
    void flip_compression(godot::Node* manager);
    void restore_compression();

    bool enabled_ = true;
    bool allow_compression_flip_ = true;
    godot::Node* manager_ = nullptr;
    bool compression_flipped_ = false;
    bool compression_was_ = false;
    std::unordered_map<std::string, State> states_;
};

#endif // FARLANDS_GODOT_BINDINGS_LIQUID_ANIMATOR_HPP
