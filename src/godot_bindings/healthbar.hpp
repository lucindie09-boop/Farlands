#ifndef FARLANDS_GODOT_BINDINGS_HEALTHBAR_HPP
#define FARLANDS_GODOT_BINDINGS_HEALTHBAR_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <array>

// The health row above the hotbar's left edge, native. Replaces the HUD health script.
//
// Ten hearts on the hotbar's own grid: a 9-texel sprite on an 8-unit pitch, so
// neighbours share their outline column instead of showing a two-pixel gap. Health
// is in half-hearts (0..20), polled from the player ten times a second because it
// only changes when a hit lands or the player respawns.
//
// Damage shatters: the red a hit takes off a heart leaves as one shard per freed
// texel. The motion is still `scripts/ui_shatter.gd`'s, called through its Script
// exactly as the native Hotbar calls it -- one implementation of the throw, the
// floor and the fade for every surface whose art comes apart. What this class owns
// is which texels were freed and where they were drawn.
class Healthbar : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Healthbar, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr int32_t kHeartCount = 10;
    static constexpr int32_t kMaxHealth = 20;
    // Units between the hearts and the hotbar's top.
    static constexpr double kGapAboveHotbar = 2.0;
    // Heart layout in art texels: a 9x9 sprite on an 8-unit pitch.
    static constexpr int32_t kHeartTexels = 9;
    static constexpr int32_t kHeartPitchTexels = 8;
    // The states a heart is drawn in, in the order red_masks_ holds them.
    static constexpr int32_t kHeartEmpty = 0;
    static constexpr int32_t kHeartHalf = 1;
    static constexpr int32_t kHeartFull = 2;
    static constexpr double kPollInterval = 0.1;

    Healthbar();
    ~Healthbar() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _draw() override;

    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // The one layout the hearts and their shattering shards both go through, so a
    // shard can only ever fall from the texel the heart drew it at. Probe surface
    // too: probe_heart_shatter.gd reads the row's rect through it.
    godot::Vector2 heart_origin(int32_t index, double ui_scale) const;
    // One flag per texel of each heart state: 1 where that state's art is red.
    void build_red_masks();
    // "Bright red" against the art's black outline, rather than a sampled texel.
    bool is_red(const godot::Color& px) const;
    int32_t heart_state(int32_t half_hearts_left) const;
    // The hotbar's top edge as a `UIShatter.Surface`, built once per UI scale.
    godot::Variant hotbar_floor(double ui_scale);

    int32_t get_health() const { return health_; }
    void set_health(int32_t value) { health_ = value; }

    godot::Ref<godot::RefCounted> get_shards() const { return shards_; }
    godot::Ref<godot::Script> get_shatter_script() const { return shatter_script_; }

private:
    void shatter(int32_t old_health, int32_t new_health);
    void apply_health(int32_t new_health);
    double ui_scale_now() const;
    double centered_origin(double viewport_px, double panel_units) const;
    double edge_origin(double viewport_px, double panel_units, double inset_units) const;
    godot::Ref<godot::Texture2D> heart_texture(int32_t state) const;

    godot::Node* player_ = nullptr;
    godot::Ref<godot::Texture2D> heart_full_;
    godot::Ref<godot::Texture2D> heart_half_;
    godot::Ref<godot::Texture2D> heart_empty_;
    godot::Ref<godot::Texture2D> hotbar_texture_;
    // The art's red per state, in the order empty, half, full.
    std::array<godot::PackedByteArray, 3> red_masks_;
    // A `UIShatter.Surface` for the hotbar's top edge, and the scale it was read at.
    godot::Variant floor_surface_;
    double floor_scale_ = 0.0;
    int32_t health_ = kMaxHealth;
    double poll_ = 0.0;
    // Redraw gate, same pattern as the native Hotbar: repaint only on real changes.
    godot::Vector2 last_size_;
    double last_ui_scale_ = -1.0;
    godot::Ref<godot::Script> shatter_script_;
    godot::Ref<godot::Script> surface_class_;
    godot::Ref<godot::RefCounted> shards_;
};

#endif // FARLANDS_GODOT_BINDINGS_HEALTHBAR_HPP
