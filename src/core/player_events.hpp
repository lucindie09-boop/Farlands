#ifndef FARLANDS_CORE_PLAYER_EVENTS_HPP
#define FARLANDS_CORE_PLAYER_EVENTS_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace VoxelEngine {

// One player action a listener can answer. The names are the game's own signal names;
// the punch is the exception, because it is the hand's
// signal, not the controller's: the client's hand update emits it
// (`src/client/app/vk_scene_hand_update.cpp`) and the third-person
// model plays its stroke off that one value.
enum class PlayerEvent : std::uint8_t {
    kPlace = 0,   // "block_placed" (a block landed, a bucket filled, a spawn egg was used)
    kPunch,       // "swung" (the hand's own, strength 1.0 for a hit)
    kBreak,       // "block_broken" (block id before the drop rule, and the cell)
    kSwap,        // "item_swapped" (the slot the held item replaced itself in)
    kDamaged,     // "damaged" (half-hearts, after the reduction chain)
    kDied,        // "died"
    kRespawned,   // "respawned"
    kCount,
};

// The bus the frame loop emits into and a reader counts: one counter per signal, no
// listener table. The client's renderers have different listeners, so a count is the one thing
// both can be held to, and it is what a run prints.
class PlayerEvents {
public:
    void emit(PlayerEvent event) {
        const auto index = static_cast<std::size_t>(event);
        if (index < counts_.size()) {
            ++counts_[index];
        }
    }

    [[nodiscard]] std::int32_t count(PlayerEvent event) const {
        const auto index = static_cast<std::size_t>(event);
        return index < counts_.size() ? counts_[index] : 0;
    }

    [[nodiscard]] std::int32_t total() const {
        std::int32_t sum = 0;
        for (const std::int32_t value : counts_) {
            sum += value;
        }
        return sum;
    }

    // The game's own signal name, for a log line or a listener table. "" for the sentinel.
    [[nodiscard]] static const char* name(PlayerEvent event) {
        switch (event) {
            case PlayerEvent::kPlace:
                return "block_placed";
            case PlayerEvent::kPunch:
                return "swung";
            case PlayerEvent::kBreak:
                return "block_broken";
            case PlayerEvent::kSwap:
                return "item_swapped";
            case PlayerEvent::kDamaged:
                return "damaged";
            case PlayerEvent::kDied:
                return "died";
            case PlayerEvent::kRespawned:
                return "respawned";
            case PlayerEvent::kCount:
                break;
        }
        return "";
    }

    // "block_placed 2, swung 5": each event that fired, with its count, in declaration
    // order. Empty when nothing fired, so a run that did nothing says nothing.
    [[nodiscard]] std::string summary() const {
        std::string out;
        for (std::size_t i = 0; i < counts_.size(); ++i) {
            if (counts_[i] == 0) {
                continue;
            }
            if (!out.empty()) {
                out += ", ";
            }
            out += name(static_cast<PlayerEvent>(i));
            out += ' ';
            out += std::to_string(counts_[i]);
        }
        return out;
    }

private:
    std::array<std::int32_t, static_cast<std::size_t>(PlayerEvent::kCount)> counts_{};
};

} // namespace VoxelEngine

#endif // FARLANDS_CORE_PLAYER_EVENTS_HPP
