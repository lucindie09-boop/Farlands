#ifndef FARLANDS_VK_CHAT_COMPLETE_HPP
#define FARLANDS_VK_CHAT_COMPLETE_HPP

// -----------------------------------------------------------------------------
// The chat box's completion logic, godot-free, split out of `vk_chat.cpp` at the line cap:
// the candidate pool, the parameter hint, the ghost text, and the word replacement a Tab
// makes. The game's own is `src/godot_bindings/chat_complete.cpp`; this is its V1 twin,
// and the box in `vk_chat.cpp` only calls it.
// -----------------------------------------------------------------------------

#include "core/block_table.hpp"
#include "src/client/ui/vk_chat.hpp"
#include "src/client/ui/vk_chat_internal.hpp"
#include "src/client/ui/vk_chat_world.hpp"

#include "core/item_registry.hpp"
#include "core/block_types.hpp"

#include "ui/chat_command.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vk1::detail {

namespace chat_complete_detail {

// One candidate replaced in the word under the caret, the way the game's `perform_tab_cycle`
// writes it: the word's end is the next space, not the caret, so a caret mid-word does not
// cut the word the Tab is completing.
inline std::string with_word(const std::string& text, const std::vector<std::string>& matches,
                             int32_t index) {
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(text, static_cast<int32_t>(text.size()));
    const std::size_t start = static_cast<std::size_t>(span.start);
    const std::size_t word_end = std::min(text.find(' ', start), text.size());
    return text.substr(0, start) + matches[static_cast<std::size_t>(index)] +
           text.substr(word_end);
}

// `/time set <when>`'s hint list: the six forms the game offers, then HH:MM which the parser
// also accepts (`clock_minutes` in the game's `chat_commands.cpp`).
inline std::string time_forms_hint() {
    namespace command = farlands::ui::chat_command;
    std::string forms = "<";
    for (int32_t i = 0; i < command::kTimeFormCount; ++i) {
        if (i != 0) forms += "|";
        forms += command::kTimeForms[i];
    }
    return forms + "|HH:MM>";
}

// The /give pool: the game's BlockTextures::get_block_names, which lists the blocks that
// are not hidden and then the items.
inline std::vector<std::string> give_pool() {
    std::vector<std::string> names;
    VoxelEngine::load_block_table();
    const VoxelEngine::BlockRegistry& blocks = VoxelEngine::BlockRegistry::get_instance();
    for (std::size_t i = 1; i < blocks.get_count(); ++i) {
        const VoxelEngine::BlockType& block = blocks.get_block(static_cast<VoxelEngine::BlockID>(i));
        if (block.name != nullptr && block.name[0] != '\0' &&
            !blocks.is_hidden(static_cast<VoxelEngine::BlockID>(i))) {
            names.emplace_back(block.name);
        }
    }
    const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    for (std::size_t i = 0; i < items.get_item_count(); ++i) {
        const char* name = items.get_item_name(static_cast<VoxelEngine::BlockID>(
            static_cast<size_t>(VoxelEngine::ItemRegistry::FIRST_ITEM_ID) + i));
        if (name != nullptr && name[0] != '\0') {
            names.emplace_back(name);
        }
    }
    return names;
}

} // namespace chat_complete_detail

inline std::vector<std::string> fill_tab_candidates(const std::string& prefix,
                                                    const std::string& word,
                                                    const std::vector<std::string>& blocks) {
    if (prefix.empty()) {
        std::vector<std::string> commands;
        for (const char* command : chat_detail::kCommands) commands.emplace_back(command);
        return farlands::chat::candidates(word, commands);
    }
    // The game splits the prefix on spaces from its front, so the command is the first word
    // and the position is how many words precede the caret: `/time ` is one, `/time set ` is
    // two. A partial first word (`/ti`) names no command, so nothing is offered behind it.
    const std::vector<std::string> parts = farlands::chat::split_words(prefix);
    const std::string head = parts.empty() ? std::string() : farlands::chat::to_lower(parts[0]);
    const std::size_t count = parts.size();
    std::vector<std::string> pool;
    const auto add = [&pool, &word](const char* name) {
        if (name != nullptr && farlands::chat::candidates(word, {name}).size() == 1) {
            pool.emplace_back(name);
        }
    };
    if (count == 1 && head == "/give") {
        return farlands::chat::candidates(word, blocks);
    }
    if (count == 1 && head == "/locatebiome") {
        for (const char* biome : chat_detail::kBiomeNames) add(biome);
    } else if (count == 1 && head == "/summon") {
        for (const auto& mob : chat_detail::kMobs) add(mob.name);
    } else if (count == 1 && head == "/time") {
        for (const char* verb : chat_detail::kTimeVerbs) add(verb);
    } else if (count == 2 && head == "/time" && farlands::chat::to_lower(parts[1]) == "set") {
        for (const char* form : farlands::ui::chat_command::kTimeForms) add(form);
    } else if (count >= 2 && head == "/paste") {
        for (const char* keyword : chat_detail::kPasteKeywords) add(keyword);
    }
    return pool;
}

inline std::string fill_param_hint(const std::vector<std::string>& parts) {
    if (parts.empty()) {
        return std::string();
    }
    const std::string& cmd = parts.front();
    const std::size_t arg_count = parts.size();
    if (cmd == "/give") {
        return arg_count == 1 ? "<block>" : (arg_count >= 2 ? "[count]" : "");
    }
    if (cmd == "/tp") {
        switch (arg_count) {
            case 1: return "<x>";
            case 2: return "<y>";
            case 3: return "<z>";
            case 4: return "[yaw]";
            default: return "[pitch]";
        }
    }
    if (cmd == "/fly") return arg_count == 1 ? "[speed]" : "";
    if (cmd == "/time") {
        if (arg_count == 1) return "set <when> | speed [multiplier]";
        const std::string verb = arg_count >= 2 ? farlands::chat::to_lower(parts[1]) : "";
        if (arg_count == 2 && verb == "set") return chat_complete_detail::time_forms_hint();
        if (arg_count == 2 && verb == "speed") return "[multiplier]";
        return "";
    }
    if (cmd == "/locatebiome") return arg_count == 1 ? "<biome>" : "";
    if (cmd == "/summon") return arg_count == 1 ? "<mob>" : "[amount]";
    if (cmd == "/up") return arg_count == 1 ? "[distance]" : "";
    if (cmd == "/paste") {
        if (arg_count == 1) return "<file> [fluids] [gaps] [air] [strict] | undo | list";
        return arg_count >= 2 ? "fluid|gap|air|strict" : "";
    }
    if (cmd == "/texturepack") return arg_count == 1 ? "<name>" : "";
    if (cmd == "/genstats") return arg_count == 1 ? "[reset]" : "";
    if (cmd == "/squish") {
        if (arg_count == 1) return "[on|off|slice <n>|span <n>]";
        return arg_count == 2 ? "<n>" : "";
    }
    if (cmd == "/spikes") return arg_count == 1 ? "[on|off]" : "";
    return std::string();
}

} // namespace vk1::detail

#endif // FARLANDS_VK_CHAT_COMPLETE_HPP
