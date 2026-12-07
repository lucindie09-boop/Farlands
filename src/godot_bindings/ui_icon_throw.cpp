#include "godot_bindings/ui_icon_throw.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

// The motion, in screen pixels and seconds. These are written for a 16-unit icon and are
// multiplied by the caller's scale, so the throw is as strong in pixels as the thing it
// throws is big. GRAVITY, LIFT and PUSH measure LENGTHS, so they scale; the turn, the drag
// and the clock are already in the shape's own terms and do not, which keeps the arc the
// same arc at every scale.
constexpr double kGravity = 460.0;
constexpr double kLift = 175.0;
constexpr double kLiftVary = 0.25;
constexpr double kPush = 60.0;
constexpr double kPushVary = 0.35;
constexpr double kDrag = 1.4;
constexpr double kSpin = 4.2;
constexpr double kSpinVary = 0.45;
constexpr double kLife = 1.8;
constexpr double kFade = 0.2;
// A drop is one piece per press; the cap is only a bound on a pile-up from a key held down
// while older pieces are still in the air.
constexpr int32_t kMaxPieces = 16;

} // namespace

void UIIconThrow::launch(const Ref<Texture2D>& art, const Rect2& rect, double side, double exit_y,
                         double scale) {
    if (art.is_null() || static_cast<int32_t>(pieces_.size()) >= kMaxPieces) {
        return;
    }
    // A scale of zero or less would leave the piece where it was drawn, which is a slot that
    // still looks occupied; one small factor is a weaker throw, not none.
    scale = std::fmax(scale, 0.05);
    const double lift =
        kLift * scale * UtilityFunctions::randf_range(1.0 - kLiftVary, 1.0 + kLiftVary);
    const double push =
        kPush * scale * UtilityFunctions::randf_range(1.0 - kPushVary, 1.0 + kPushVary);
    // The spin follows the throw: a piece pushed off to one side turns that way, and one
    // thrown straight up takes whichever way it likes.
    const double spin_dir = std::abs(side) > 1e-6
                                ? (side > 0.0 ? 1.0 : -1.0)
                                : (UtilityFunctions::randf() < 0.5 ? 1.0 : -1.0);
    Piece piece;
    piece.tex = art;
    piece.centre = rect.get_center();
    piece.size = rect.size;
    piece.vel = Vector2(side * push, -lift);
    piece.angle = 0.0;
    piece.spin = spin_dir * kSpin * UtilityFunctions::randf_range(1.0 - kSpinVary, 1.0 + kSpinVary);
    piece.age = 0.0;
    piece.life = kLife;
    piece.exit_y = exit_y;
    piece.gravity = kGravity * scale;
    pieces_.push_back(piece);
}

bool UIIconThrow::advance(double delta) {
    for (int32_t i = static_cast<int32_t>(pieces_.size()) - 1; i >= 0; --i) {
        Piece& piece = pieces_[static_cast<size_t>(i)];
        piece.age += delta;
        piece.vel.y += piece.gravity * delta;
        piece.vel.x -= piece.vel.x * std::fmin(kDrag * delta, 1.0);
        piece.centre += piece.vel * delta;
        piece.angle += piece.spin * delta;
        // Gone when it is past the bottom edge, or when its life runs out above it (the fade
        // in draw() is what covers the second case).
        if (piece.age >= piece.life || piece.centre.y - piece.size.y * 0.5 > piece.exit_y) {
            pieces_[static_cast<size_t>(i)] = pieces_.back();
            pieces_.pop_back();
        }
    }
    return !pieces_.empty();
}

void UIIconThrow::clear() {
    pieces_.clear();
}

void UIIconThrow::draw(CanvasItem* canvas) const {
    if (canvas == nullptr) {
        return;
    }
    for (const Piece& piece : pieces_) {
        double alpha = 1.0;
        const double left = piece.life - piece.age;
        if (left < kFade) {
            alpha = std::clamp(left / kFade, 0.0, 1.0);
        }
        const Vector2 size = piece.size;
        canvas->draw_set_transform(piece.centre, piece.angle, Vector2(1.0, 1.0));
        canvas->draw_texture_rect(piece.tex, Rect2(-size * 0.5, size), false,
                                  Color(1.0, 1.0, 1.0, static_cast<float>(alpha)));
    }
    canvas->draw_set_transform(Vector2(), 0.0, Vector2(1.0, 1.0));
}

Array UIIconThrow::get_pieces() const {
    Array out;
    for (const Piece& piece : pieces_) {
        Dictionary state;
        state["tex"] = piece.tex;
        state["centre"] = piece.centre;
        state["size"] = piece.size;
        state["vel"] = piece.vel;
        state["angle"] = piece.angle;
        state["spin"] = piece.spin;
        state["age"] = piece.age;
        state["life"] = piece.life;
        state["exit_y"] = piece.exit_y;
        state["gravity"] = piece.gravity;
        out.push_back(state);
    }
    return out;
}

void UIIconThrow::_bind_methods() {
    ClassDB::bind_method(D_METHOD("launch", "art", "rect", "side", "exit_y", "scale"),
                         &UIIconThrow::launch, DEFVAL(1.0));
    ClassDB::bind_method(D_METHOD("advance", "delta"), &UIIconThrow::advance);
    ClassDB::bind_method(D_METHOD("count"), &UIIconThrow::count);
    ClassDB::bind_method(D_METHOD("clear"), &UIIconThrow::clear);
    ClassDB::bind_method(D_METHOD("draw", "canvas"), &UIIconThrow::draw);
    ClassDB::bind_method(D_METHOD("get_pieces"), &UIIconThrow::get_pieces);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_pieces"), "", "get_pieces");
}
