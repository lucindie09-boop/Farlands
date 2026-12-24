#ifndef FARLANDS_VK_HUD_EFFECTS_HPP
#define FARLANDS_VK_HUD_EFFECTS_HPP

// -----------------------------------------------------------------------------
// The HUD's overlays and animated effects: the compass letter, the tooltip box,
// the reticle card, the hurt edge and its damage shatter, the spent-stack and
// thrown-icon debris, the F3 debug screen and its marks, the FPS counter, and
// the death screen with its Respawn handshake. `Hud` owns the batch, the hotbar
// and the input routing; everything that is a transient mark over the frame --
// or the screen a dead body gets -- lives here (`vk_hud_overlay.cpp`,
// `vk_hud_hurt.cpp`, `vk_hud_spend.cpp`, `vk_hud_icon_throw.cpp`,
// `vk_hud_debug.cpp`, `vk_hud_death.cpp`).
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_shatter.hpp"
#include "ui/debug_mobs_page.hpp"
#include "ui/debug_report_page.hpp"
#include "ui/icon_throw.hpp"
#include "ui/shatter_motion.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Window;

namespace detail {

class Hud;

class HudEffects {
public:
    explicit HudEffects(Hud* hud) : hud_(hud) {}

    // The tooltip belongs to the frame that fills it: the pack's slot or the menu's row.
    // Cleared once a frame in `Hud::frame`; the screens and the menu fill it after.
    void clear_tooltip() { tooltip_.clear(); }
    void set_tooltip(std::string text) {
        tooltip_ = {hud_detail::TooltipLine{std::move(text), {255, 255, 255, 255}}};
    }
    void set_tooltip_lines(std::vector<hud_detail::TooltipLine> lines) {
        tooltip_ = std::move(lines);
    }

    // The compass (`ui/compass_math.hpp`, drawn in `vk_hud_overlay.cpp`): the camera's yaw
    // this frame. The ten-a-second poll and the four-menu gate are the rule's own.
    void set_compass_yaw(float radians) { compass_yaw_ = radians; }
    [[nodiscard]] const char* compass_letter() const { return compass_letter_; }

    // The hurt overlay (`vk_hud_hurt.cpp`): the red edge a hit raises and the low-health
    // beat. The driver hands in the hurt window's amount, 0..1, once a frame; the health the
    // beat reads is the last `draw_vitals` call's, so the two never disagree.
    void set_hurt(float amount);
    [[nodiscard]] float hurt_amount() const { return hurt_amount_; }
    // The health the beat compares against, noted by `Hud::draw_vitals` once a frame.
    void note_vitals_health(int32_t half_hearts) { health_for_hurt_ = half_hearts; }

    // The icon a dropped stack leaves behind: the slot's own art, thrown out of the HUD by
    // `ui/icon_throw.hpp`'s rule. `block_id` is the block or item the slot held.
    void throw_icon(int32_t block_id, float cx, float cy, float size);
    // The drop path's two reads of this state (`Hud::request_drop`): the pieces in the air
    // for its line, and the slot-emptied mark that keeps the spend shatter from also firing
    // for an icon that left by being thrown (`Hotbar::drop_selected`'s thrown_out_).
    [[nodiscard]] int32_t thrown_count() const { return icon_throw_.count(); }
    void note_thrown_slot(int32_t slot) {
        spend_fx_.thrown[static_cast<size_t>(slot)] = true;
    }

    // The F3 screen's numbers, as the driver reads them. The panel's labels and order are
    // `ui/debug_screen.hpp`'s; this is only what a run has to put in them.
    using DebugReadings = hud_detail::HudDebugReadings;
    // F3 toggles it; the driver only says whether it is up and hands over this frame's numbers.
    void set_debug_screen(bool open) { debug_open_ = open; }
    [[nodiscard]] bool debug_open() const { return debug_open_; }
    void set_debug_readings(const DebugReadings& readings) { debug_ = readings; }
    // The P page's own sections: the report and the crowd's rows. P replaces the whole F3
    // readout with them (`debug_screen_report.cpp`).
    void set_debug_mobs(const farlands::ui::debug_mobs::Readings& readings) {
        debug_mobs_ = readings;
        debug_mobs_on_ = true;
    }
    // The report's readings, fed once every 2 s while the P page is up; the page is the P
    // key's own toggle (`handle_debug_key`, `debug_screen.cpp:81-90`). Feeding must not turn
    // it on.
    void set_debug_report(const farlands::ui::debug_report::Readings& readings) {
        debug_report_ = readings;
    }
    [[nodiscard]] bool debug_report_page() const { return debug_report_on_; }
    // The F3+B / F3+H overlays (`chunk_borders.cpp`, `hitbox_overlay.cpp`): launch flags seed
    // the state, the combos toggle it at runtime, and the draw reads the getters.
    void set_debug_marks(bool borders, bool hitboxes) {
        debug_marks_.borders = borders;
        debug_marks_.hitboxes = hitboxes;
    }
    [[nodiscard]] bool debug_marks_borders() const { return debug_marks_.borders; }
    [[nodiscard]] bool debug_marks_hitboxes() const { return debug_marks_.hitboxes; }
    // The FPS counter's window: frames and seconds since the last reading, once a frame before `frame`.
    void frame_tick(double dt);
    [[nodiscard]] int32_t fps() const { return fps_.value; }
    void set_fps_counter_interval(double seconds) { fps_.interval = seconds; }
    [[nodiscard]] double fps_counter_interval() const { return fps_.interval; }
    // F3's press edge, read here because the HUD already reads the keyboard every frame. The
    // key is not an action in the game either (`debug_screen.cpp` reads KEY_F3 directly).
    void handle_debug_key(Window* window);

    // Death screen / Respawn button handshake: when `dead` is true, the cursor is unlocked
    // and clicking Respawn (or pressing Enter) sets the respawn request consumed once.
    void set_dead(bool dead) { dead_ = dead; }
    [[nodiscard]] bool is_dead() const { return dead_; }
    [[nodiscard]] bool take_respawn_requested();
    void handle_death_input(Window* window);

    // The draws `Hud::frame` and `Hud::draw_vitals` call, in the order it calls them.
    void draw_hurt(VkExtent2D extent);
    void draw_hurt_shards();
    void draw_death_screen(VkExtent2D extent);
    void draw_spend_shards(bool under);
    void draw_icon_throw();
    void draw_fps_counter(VkExtent2D extent);
    void draw_debug_panel(VkExtent2D extent);
    void draw_overlays(VkExtent2D extent);
    // The spent-stack shatter's per-frame diff (`vk_hud_spend.cpp`): a slot whose stack just
    // emptied throws the icon it was showing, the game's `spend_icon`/`spend_slot`/
    // `spend_craft_cell`. The four `spend_*` below are the screens' calls into it: a craft
    // cell or a table cell emptying throws at the same burst a pack slot's does.
    void track_slot_spends(const VoxelEngine::Inventory& inventory);
    void spend_slot_icon(int32_t slot, int32_t id);
    void spend_hotbar_strip(int32_t slot, int32_t id);
    void spend_craft_icon(int32_t cell, int32_t id);
    void spend_table_icon(int32_t cell, int32_t id);

private:
    // The brief-40 overlays (`vk_hud_overlay.cpp`): the compass letter, the tooltip, the
    // shattered hearts and the reticle card on the Gui page.
    void draw_compass(VkExtent2D extent);
    void draw_tooltip(VkExtent2D extent);
    void draw_reticle_card(VkExtent2D extent);
    void update_compass(double dt);
    // The hurt edge, from `set_hurt` and the health the bars last showed, and the hearts' own
    // damage shatter: the red a hit takes off a heart leaves as one shard a freed texel
    // (`vk_hud_hurt.cpp`, masks from `vk_hud_shatter.*`).
    // One hit's worth of shards, from the heart states `old_health` and `new_health` produce.
    void shatter_hearts(int32_t old_health, int32_t new_health);
    void spend_icon_burst(int32_t id, float icon_x, float icon_y, float texel, float land_x,
                          float land_y, float land_w, float land_h, float intensity,
                          bool under_overlay);
    // The hotbar art's top edge as a shatter floor (`vk_hud_shatter.hpp`), applied to a burst
    // the way `Healthbar::hotbar_floor` applies its surface: per-column when the art scanned,
    // the flat line when it did not.
    void apply_hotbar_floor(farlands::ui::shatter::Burst& burst, float strip_x,
                            float strip_y);
    farlands::ui::Rect respawn_button_rect() const;

    // The HUD this effects set borrows its batch, scale, extent and clock from.
    Hud* hud_;

    float compass_yaw_ = 0.0f;
    double compass_since_ = 0.0;
    const char* compass_letter_ = "N";
    bool compass_on_screen_ = false;
    bool compass_printed_ = false;
    std::vector<hud_detail::TooltipLine> tooltip_;
    // The pointer's framebuffer position, the reticle card's signature: `hud_detail::HudPointer`.
    // (The pointer itself is the HUD's: the screens and the wand read it too.)
    // The red edge, from `set_hurt` and the health the beat reads, kept from the calls above.
    float hurt_amount_ = 0.0f;
    int32_t health_for_hurt_ = 20;
    // The spin's own line, once a run: the first piece drawn at an angle says which one.
    bool icon_throw_angle_reported_ = false;
    farlands::ui::icon_throw::Thrower icon_throw_{};
    // The spend, damage, slot-pop and hurt-beat state: `hud_detail`'s structs in
    // vk_hud_internal.hpp.
    hud_detail::HudSpendShatter spend_fx_{};
    hud_detail::HudHurtState hurt_{};
    // The FPS counter's window and value: `hud_detail::HudFpsCounter`.
    hud_detail::HudFpsCounter fps_{};
    bool debug_open_ = false;
    bool debug_key_down_ = false;
    hud_detail::HudDebugMarks debug_marks_{};
    DebugReadings debug_{};
    farlands::ui::debug_mobs::Readings debug_mobs_{};
    farlands::ui::debug_report::Readings debug_report_{};
    bool debug_mobs_on_ = false;
    bool debug_report_on_ = false;
    bool dead_ = false;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_EFFECTS_HPP
