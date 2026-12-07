#ifndef FARLANDS_GODOT_BINDINGS_DEATH_SCREEN_HPP
#define FARLANDS_GODOT_BINDINGS_DEATH_SCREEN_HPP

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/texture2d.hpp>

// The death overlay, native. Replaces the death overlay script.
//
// A dark red tint, "You died!" and a Respawn button, shown while the player's
// health is zero. Respawn is the player's own (the engine-side body restores full
// health and teleports to the captured spawn); this node only reflects the
// `died`/`respawned` signals and presses `respawn()` back.
class DeathScreen : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(DeathScreen, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    DeathScreen();
    ~DeathScreen() override = default;

    static void _bind_methods();

    void _ready() override;

    // The one scale read: every size and offset on this screen goes through it, so
    // the overlay grows with the rest of the HUD.
    double ui_scale() const;

    void style_button(godot::Button* button, double width);
    void on_died();
    void on_respawned();
    void on_respawn_pressed();

    godot::Node* get_player() const { return player_; }
    godot::Label* get_title() const { return title_; }
    godot::Button* get_button() const { return button_; }

private:
    godot::Node* player_ = nullptr;
    godot::Label* title_ = nullptr;
    godot::Button* button_ = nullptr;
    godot::Ref<godot::Font> font_;
    godot::Ref<godot::Texture2D> button_texture_;
};

#endif // FARLANDS_GODOT_BINDINGS_DEATH_SCREEN_HPP
