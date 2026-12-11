// The screen-effect registry and stack. See screen_effects.hpp.

#include "render/screen_effects.hpp"

#include "core/json_file.hpp"

#include <algorithm>
#include <cmath>

namespace farlands {
namespace render {
namespace effects {

namespace {

constexpr const char* kKinds[static_cast<size_t>(Kind::kCount)] = {"screen",  "vertex", "texture",
                                                                  "world",   "filter", "camera"};

} // namespace

Kind kind_from_name(std::string_view name) noexcept {
    for (size_t i = 0; i < static_cast<size_t>(Kind::kCount); ++i) {
        if (name == kKinds[i]) return static_cast<Kind>(i);
    }
    return Kind::kCount;
}

const char* kind_name(Kind kind) noexcept {
    const auto index = static_cast<size_t>(kind);
    return index < static_cast<size_t>(Kind::kCount) ? kKinds[index] : "";
}

bool kind_draws(Kind kind) noexcept {
    switch (kind) {
        case Kind::kScreen:
        case Kind::kFilter:
        case Kind::kWorld:
        case Kind::kVertex:
        case Kind::kTexture: return true;
        case Kind::kCamera:
        case Kind::kCount: break;
    }
    return false;
}

int32_t pass_depth(Kind kind) noexcept {
    switch (kind) {
        // The game's kWorldPassZ and kScreenPassZ, and its camera case, which draws nothing.
        case Kind::kWorld:
        case Kind::kVertex:
        case Kind::kTexture: return -1;
        case Kind::kCamera: return 1;
        case Kind::kScreen:
        case Kind::kFilter:
        case Kind::kCount: break;
    }
    return 0;
}

bool Registry::load_file(const std::string& path, std::string* error) {
    VoxelEngine::schematic::JsonValue document;
    if (!VoxelEngine::json_detail::read_json_document(path, document, error)) {
        return false;
    }
    if (!document.is_object()) {
        if (error != nullptr) *error = path + ": root is not an object";
        return false;
    }
    const auto* shaders = document.member("shaders");
    if (shaders == nullptr || !shaders->is_array()) {
        if (error != nullptr) *error = path + ": no shaders array";
        return false;
    }
    effects_.clear();
    for (const auto& entry : shaders->items()) {
        if (!entry.is_object()) continue;
        const auto* id = entry.member("id");
        const auto* kind = entry.member("kind");
        if (id == nullptr || !id->is_string()) continue;
        Effect effect;
        effect.id = id->as_string();
        // The game's own default: an entry with no kind is a screen pass
        // (`shader_overlay.gd` reads `get("kind", "screen")`). Two of the file's entries are
        // written that way, and dropping them would take two rows off the Shaders page.
        effect.kind = kind != nullptr && kind->is_string() ? kind_from_name(kind->as_string())
                                                          : Kind::kScreen;
        // An effect whose kind the stack cannot draw is kept out: the row would print a
        // pass nothing walks, which reads as a working effect that never draws.
        if (effect.kind == Kind::kCount) continue;
        if (const auto* name = entry.member("name"); name != nullptr && name->is_string()) {
            effect.name = name->as_string();
        }
        if (const auto* on = entry.member("enabled"); on != nullptr && on->is_bool()) {
            effect.enabled = on->as_bool();
        }
        effects_.push_back(std::move(effect));
    }
    return true;
}

bool Registry::load_text(const std::string& text, std::string* error) {
    VoxelEngine::schematic::JsonValue document;
    if (!VoxelEngine::json_detail::parse_object_text(text, document, error)) {
        return false;
    }
    const auto* shaders = document.member("shaders");
    if (shaders == nullptr || !shaders->is_array()) {
        if (error != nullptr) *error = "text: no shaders array";
        return false;
    }
    effects_.clear();
    for (const auto& entry : shaders->items()) {
        if (!entry.is_object()) continue;
        const auto* id = entry.member("id");
        const auto* kind = entry.member("kind");
        if (id == nullptr || !id->is_string()) continue;
        Effect effect;
        effect.id = id->as_string();
        // The game's own default: an entry with no kind is a screen pass
        // (`shader_overlay.gd` reads `get("kind", "screen")`). Two of the file's entries are
        // written that way, and dropping them would take two rows off the Shaders page.
        effect.kind = kind != nullptr && kind->is_string() ? kind_from_name(kind->as_string())
                                                          : Kind::kScreen;
        if (effect.kind == Kind::kCount) continue;
        if (const auto* name = entry.member("name"); name != nullptr && name->is_string()) {
            effect.name = name->as_string();
        }
        if (const auto* on = entry.member("enabled"); on != nullptr && on->is_bool()) {
            effect.enabled = on->as_bool();
        }
        effects_.push_back(std::move(effect));
    }
    return true;
}

const Effect* Registry::find(std::string_view id) const noexcept {
    for (const auto& effect : effects_) {
        if (effect.id == id) return &effect;
    }
    return nullptr;
}

bool Registry::set_enabled(std::string_view id, bool enabled) {
    for (auto& effect : effects_) {
        if (effect.id == id) {
            effect.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool Registry::set_strength(std::string_view id, float strength) {
    for (auto& effect : effects_) {
        if (effect.id == id) {
            effect.strength = std::clamp(strength, 0.0f, 1.0f);
            return true;
        }
    }
    return false;
}

std::vector<const Effect*> Registry::enabled_in_order() const {
    std::vector<const Effect*> out;
    for (const auto& effect : effects_) {
        if (effect.enabled) out.push_back(&effect);
    }
    return out;
}

size_t Stack::fill_from(const Registry& registry) {
    entries_.clear();
    for (const auto& effect : registry.effects()) {
        if (effect.enabled) entries_.push_back(effect);
    }
    return entries_.size();
}

bool Stack::push(const Effect& effect) {
    if (effect.id.empty() || effect.kind == Kind::kCount) return false;
    entries_.push_back(effect);
    return true;
}

bool Stack::remove(std::string_view id) {
    const auto before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [id](const Effect& effect) { return effect.id == id; }),
                   entries_.end());
    return entries_.size() != before;
}

bool Stack::set_strength(std::string_view id, float strength) {
    for (auto& effect : entries_) {
        if (effect.id == id) {
            effect.strength = std::clamp(strength, 0.0f, 1.0f);
            return true;
        }
    }
    return false;
}

std::vector<std::string> Stack::order() const {
    std::vector<std::string> out;
    out.reserve(entries_.size());
    for (const auto& effect : entries_) out.push_back(effect.id);
    return out;
}

} // namespace effects
} // namespace render
} // namespace farlands
