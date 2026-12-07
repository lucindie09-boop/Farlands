#ifndef FARLANDS_GODOT_BINDINGS_UI_SHATTER_HPP
#define FARLANDS_GODOT_BINDINGS_UI_SHATTER_HPP

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <cstdint>
#include <vector>

// What the shards land on, in one of two shapes. Replaces `UIShatter.Surface` from
// scripts/ui_shatter.gd.
//
// A box is what a slot or a grid wants: a flat top and hard sides, nothing read off any art.
// A top edge is what a panel wants, and it is measured from the art itself, because a
// panel's top is not a straight line - the hotbar's steps down two texels at every gap
// between slots. One Surface is built per burst and shared by every shard of it.
class UIShatterSurface : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates one
    GDCLASS(UIShatterSurface, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static void _bind_methods();

    // A flat box. Every column of it is the same height.
    static godot::Ref<UIShatterSurface> box(const godot::Rect2& rect);
    // The art's own top edge, a texel at a time: for each column of `tex`, the row of the
    // topmost texel that draws anything (-1 for a column with no ink, which is a gap).
    static godot::Ref<UIShatterSurface> from_top_edge(const godot::Ref<godot::Texture2D>& tex,
                                                      const godot::Vector2& at, double texel_size);

    // The y the bottom of a shard of `size` at `x` comes to rest on, or INF where there is
    // nothing there to rest on.
    double rest_y(double x, const godot::Vector2& size) const;
    // Which art column a shard of `size` at `x` is over, at its middle. -1 on a box, and -1
    // again for a shard clear of the art altogether.
    int32_t column_at(double x, const godot::Vector2& size) const;
    // The y of one specific column's top edge, in the same terms as rest_y().
    double rest_in(int32_t column) const;
    // Whether this shape has sides that turn a shard off: a box does, a top edge does not.
    bool has_sides() const;

    godot::Vector2 get_origin() const { return origin_; }
    void set_origin(const godot::Vector2& value) { origin_ = value; }
    double get_texel() const { return texel_; }
    void set_texel(double value) { texel_ = value; }
    godot::PackedInt32Array get_top() const { return top_; }
    void set_top(const godot::PackedInt32Array& value) { top_ = value; }
    godot::Rect2 get_rect() const { return rect_; }
    void set_rect(const godot::Rect2& value) { rect_ = value; }

private:
    godot::Vector2 origin_;
    double texel_ = 1.0;
    godot::PackedInt32Array top_;
    godot::Rect2 rect_;
};

// The shatter's motion: the pixels of a piece of HUD art that has been destroyed, thrown up
// and out and dropped by gravity. Replaces scripts/ui_shatter.gd.
//
// A shard is one texel of that art, drawn at the texel's own size and from the place the art
// drew it, so the frame at the instant of the hit is the frame it was. Nothing about a shard
// turns: at that size a square covers the same pixels at every angle.
class UIShatter : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates one
    GDCLASS(UIShatter, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static void _bind_methods();

    // The multiplier for one burst, so a caller putting more than one piece of art into the
    // air for the same event can roll it once and pass the same one to each burst().
    static double roll_strength();
    // A 0/1 flag per texel of `tex`: 1 where `keep` says the texel is the part that can be
    // destroyed.
    static godot::PackedByteArray mask_from_texture(const godot::Ref<godot::Texture2D>& tex,
                                                    const godot::Vector2i& art,
                                                    const godot::Callable& keep);
    // The texels `after` no longer has that `before` did: what one hit took away.
    static godot::PackedByteArray freed(const godot::PackedByteArray& before,
                                       const godot::PackedByteArray& after);
    // One colour per texel of the art, so an icon comes apart in its own colours.
    static godot::PackedColorArray colours_from_texture(const godot::Ref<godot::Texture2D>& tex,
                                                        const godot::Vector2i& art);
    // A flat box surface, for a native caller that used `UIShatter.Surface.box(rect)`.
    static godot::Ref<UIShatterSurface> box(const godot::Rect2& rect);

    // Throw every texel of `texels` that is set. `strength` is one roll_strength() for the
    // whole event (0 rolls its own), `colours` draws per texel when it is long enough, and
    // `intensity` scales both the throw and how long what it throws lives.
    void burst(const godot::PackedByteArray& texels, const godot::Vector2i& art,
               const godot::Vector2& origin, double texel, const godot::Color& colour,
               double strength, const godot::PackedColorArray& colours, double intensity,
               const godot::Variant& surface);
    // Move the shards on; true while any are still in the air.
    bool advance(double delta);
    // Throw away everything still in the air.
    void clear();
    // Draw the shards from a CanvasItem's `_draw()`.
    void draw(godot::CanvasItem* canvas) const;

    // The shards still in the air, as dictionaries: what a probe reads (the script handed
    // out its own Array, and the probes still ask this by the same name).
    godot::Array get_falling() const;
    int32_t count() const { return static_cast<int32_t>(falling_.size()); }

private:
    struct Shard {
        godot::Vector2 pos;
        godot::Vector2 vel;
        godot::Vector2 size;
        godot::Color colour;
        double life = 0.0;
        double age = 0.0;
        godot::Ref<UIShatterSurface> surface;
        // The art column it came to rest in, or -1 while it is still falling.
        int32_t column = -1;
    };

    void bounce(Shard& shard) const;
    void drop(int32_t index, const godot::Vector2i& art, const godot::Vector2& origin,
              double texel, const godot::Color& colour, double hit, double intensity,
              const godot::Ref<UIShatterSurface>& surface);
    static double texel_epsilon(const godot::Vector2& size);

    std::vector<Shard> falling_;
};

#endif // FARLANDS_GODOT_BINDINGS_UI_SHATTER_HPP
