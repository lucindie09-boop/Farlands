// The crosshair's drawing: the static both the HUD node and the settings menu's
// preview card call. It is a transcription of the script's `draw_crosshair`,
// `_draw_arms`, `_draw_seg` and `_draw_dot`, with the geometry pulled out into
// render/crosshair_shape.cpp so the rectangles can be tested without a viewport.

#include "godot_bindings/crosshair.hpp"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cmath>

using namespace godot;

namespace {

// The script's MARKER_CROSS / MARKER_DOT: in marker mode the shader reads the pixel
// back and replaces it, so these two are not colours on screen but the markers
// that say "this is the cross" and "this is the dot".
constexpr float kMarkerRed = 1.0f;

void draw_span(CanvasItem* canvas, const VoxelEngine::CrosshairSpan& span, int32_t thickness,
               const Color& color, double opacity) {
    Color fill = color;
    fill.a = static_cast<float>(opacity);
    const int32_t t = static_cast<int32_t>(std::floor(static_cast<double>(thickness - 1) / 2.0));
    if (span.y0 == span.y1) {
        canvas->draw_rect(
            Rect2(static_cast<float>(span.x0), static_cast<float>(span.y0 - t),
                  static_cast<float>(span.x1 - span.x0 + 1), static_cast<float>(thickness)),
            fill);
    } else {
        canvas->draw_rect(Rect2(static_cast<float>(span.x0 - t), static_cast<float>(span.y0),
                                static_cast<float>(thickness),
                                static_cast<float>(span.y1 - span.y0 + 1)),
                          fill);
    }
}

} // namespace

void Crosshair::draw_crosshair(CanvasItem* canvas, int32_t centre_x, int32_t centre_y, bool cross_on,
                               int32_t width, int32_t segment, int32_t gap,
                               const Color& cross_color, double cross_opacity, bool top_line,
                               bool dot_on, int32_t dot_size, const Color& dot_color,
                               double dot_opacity, double cross_degrees, double dot_degrees,
                               bool dot_reference, bool marker_mode) {
    if (canvas == nullptr) {
        return;
    }
    const VoxelEngine::CrosshairShape shape = VoxelEngine::shape_of(
        centre_x, centre_y, cross_on, width, segment, gap, top_line, dot_on, dot_size,
        cross_degrees, dot_degrees, dot_reference);
    const Vector2 centre(static_cast<float>(centre_x), static_cast<float>(centre_y));

    if (shape.has_cross) {
        const Color fill = marker_mode ? Color(kMarkerRed, 0.0f, 0.0f, 1.0f) : cross_color;
        const double alpha = marker_mode ? 1.0 : cross_opacity;
        if (shape.cross_turned) {
            canvas->draw_set_transform(centre, static_cast<float>(Math::deg_to_rad(shape.cross_degrees)),
                                       Vector2(1.0f, 1.0f));
        }
        for (int32_t i = 0; i < shape.span_count; ++i) {
            draw_span(canvas, shape.spans[i], shape.thickness, fill, alpha);
        }
        if (shape.cross_turned) {
            canvas->draw_set_transform(Vector2(), 0.0f, Vector2(1.0f, 1.0f));
        }
    }

    if (shape.has_dot) {
        Color fill = marker_mode ? Color(0.0f, kMarkerRed, 0.0f, 1.0f) : dot_color;
        fill.a = static_cast<float>(marker_mode ? 1.0 : dot_opacity);
        if (shape.dot_turned) {
            canvas->draw_set_transform(centre, static_cast<float>(Math::deg_to_rad(shape.dot_degrees)),
                                       Vector2(1.0f, 1.0f));
            canvas->draw_rect(Rect2(static_cast<float>(shape.dot_x), static_cast<float>(shape.dot_y),
                                    static_cast<float>(shape.dot_size),
                                    static_cast<float>(shape.dot_size)),
                              fill);
            canvas->draw_set_transform(Vector2(), 0.0f, Vector2(1.0f, 1.0f));
        } else {
            canvas->draw_rect(Rect2(static_cast<float>(shape.dot_x), static_cast<float>(shape.dot_y),
                                    static_cast<float>(shape.dot_size),
                                    static_cast<float>(shape.dot_size)),
                              fill);
        }
    }
}
