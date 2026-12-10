#ifndef FARLANDS_RENDER_SCREEN_EFFECTS_HPP
#define FARLANDS_RENDER_SCREEN_EFFECTS_HPP

// -----------------------------------------------------------------------------
// The screen-effect stack: the registry `data/shaders.json` describes, and the order
// a renderer walks it in.
//
// The game's half is `ShaderOverlay` (`src/godot_bindings/shader_overlay.cpp`): it reads
// the same file, builds one node per effect and lets the tree's own order decide what
// reads whose output. V1 has no tree, so this is the part of that node that is not an
// engine object -- the effects, their kinds, which are on, their strength, and the order
// -- kept plain so a test can pin it.
//
// The file names six kinds. Five of them draw something in the frame walk: a screen pass,
// a world pass, a previous-frame pass (a screen pass that also reads the last frame), a
// material effect on the world (vertex or texture), and a camera effect (jitter, not a
// draw). The registry keeps the file's order, because two screen passes stack in it.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace farlands {
namespace render {
namespace effects {

enum class Kind : uint8_t { kScreen = 0, kVertex, kTexture, kWorld, kFilter, kCamera, kCount };

// The file's own spelling, and back. An unknown name is `kCount`, which the loader
// refuses rather than guessing.
[[nodiscard]] Kind kind_from_name(std::string_view name) noexcept;
[[nodiscard]] const char* kind_name(Kind kind) noexcept;
// True for the kinds that draw into the frame: screen and filter (a screen pass), and
// world and texture/vertex (a world pass). A camera effect moves the camera instead.
[[nodiscard]] bool kind_draws(Kind kind) noexcept;
// The pass a drawing kind shares a depth and an order with: 0 for a screen pass, -1 for a
// world pass, 1 for a camera effect (the game's own two z values and its camera case).
[[nodiscard]] int32_t pass_depth(Kind kind) noexcept;

struct Effect {
    std::string id;
    std::string name;
    Kind kind = Kind::kCount;
    bool enabled = false;
    // The one knob every effect has, 0..1: the game scales an effect by its first
    // parameter where it has one and by 1 otherwise, so the stack keeps it uniform.
    float strength = 1.0f;
};

// The registry: one entry per `shaders` element, in file order.
class Registry {
public:
    // Reads the bytes and parses them. False with `error` set when the file is missing or
    // not the shape the loader expects; every effect that did read is kept.
    bool load_file(const std::string& path, std::string* error = nullptr);
    bool load_text(const std::string& text, std::string* error = nullptr);

    [[nodiscard]] const std::vector<Effect>& effects() const noexcept { return effects_; }
    [[nodiscard]] size_t size() const noexcept { return effects_.size(); }
    [[nodiscard]] const Effect* find(std::string_view id) const noexcept;

    // Both answer false for an id the file does not hold. A strength is clamped to 0..1:
    // an effect cannot be stronger than itself, and the game's sliders do not go past 1.
    bool set_enabled(std::string_view id, bool enabled);
    bool set_strength(std::string_view id, float strength);
    // Every enabled effect, in file order: the order the frame walk takes.
    [[nodiscard]] std::vector<const Effect*> enabled_in_order() const;

private:
    std::vector<Effect> effects_;
};

// The stack: which effects are on right now, without the registry's file behind it. A
// renderer keeps one and asks it per frame; the game's node does the same with its own
// children.
class Stack {
public:
    void clear() noexcept { entries_.clear(); }
    // A copy of the registry's enabled effects, in its order. Returns how many were copied.
    size_t fill_from(const Registry& registry);
    bool push(const Effect& effect);
    bool remove(std::string_view id);
    bool set_strength(std::string_view id, float strength);

    [[nodiscard]] const std::vector<Effect>& entries() const noexcept { return entries_; }
    [[nodiscard]] size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }
    // The ids in the order the frame walk draws them: the file's order, unchanged, because
    // two screen passes must stack in the order a person put them.
    [[nodiscard]] std::vector<std::string> order() const;

private:
    std::vector<Effect> entries_;
};

} // namespace effects
} // namespace render
} // namespace farlands

#endif // FARLANDS_RENDER_SCREEN_EFFECTS_HPP
