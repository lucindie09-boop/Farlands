#ifndef FARLANDS_GODOT_BINDINGS_UI_ICON_THROW_HPP
#define FARLANDS_GODOT_BINDINGS_UI_ICON_THROW_HPP

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cstdint>
#include <vector>

// The departure effect: HUD art that leaves WHOLE. Replaces scripts/ui_icon_throw.gd.
//
// The shatter is for art that has been destroyed: it takes the texels a hit removed and
// throws them as pixels. A dropped item is not that - it is in transit, the player still has
// it - so the thing that leaves has to leave as one piece, exactly the art the slot was
// drawing, and the piece has to TURN as it goes: a rigid thing tumbling is the read, and a
// shatter cannot rotate because it is not one thing any more.
class UIIconThrow : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates one
    GDCLASS(UIIconThrow, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static void _bind_methods();

    // Throw one piece of `art` out of the HUD. `rect` is where it was drawn, `side` is -1..1
    // for which way it leaves the slot sideways, `exit_y` is the caller's bottom edge, and
    // `scale` is the caller's GUI scale (so the throw is in the same proportion to the icon
    // as the constants are to a 16-unit one).
    void launch(const godot::Ref<godot::Texture2D>& art, const godot::Rect2& rect, double side,
                double exit_y, double scale);
    // Move the pieces on; true while any are still in the air.
    bool advance(double delta);
    int32_t count() const { return static_cast<int32_t>(pieces_.size()); }
    void clear();
    // Draw the pieces, each turned about its own middle.
    void draw(godot::CanvasItem* canvas) const;

    // The pieces still in the air, as dictionaries: what a probe reads (the script handed out
    // its own Array, and the probes still ask this by the same name).
    godot::Array get_pieces() const;

private:
    struct Piece {
        godot::Ref<godot::Texture2D> tex;
        godot::Vector2 centre;
        godot::Vector2 size;
        godot::Vector2 vel;
        double angle = 0.0;
        double spin = 0.0;
        double age = 0.0;
        double life = 0.0;
        double exit_y = 0.0;
        double gravity = 0.0;
    };

    std::vector<Piece> pieces_;
};

#endif // FARLANDS_GODOT_BINDINGS_UI_ICON_THROW_HPP
