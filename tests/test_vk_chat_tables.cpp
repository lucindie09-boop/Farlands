// V1's chat box keeps its own copy of the game's completion tables (src/client/ui/vk_chat_internal.hpp)
// so that src/client includes no Godot header. This test pins the copy's entries to the
// game's lists as written here: a second copy is only safe while something compares them.

#include "doctest.h"

#include "src/client/ui/vk_chat_internal.hpp"

#include <iterator>
#include <string>
#include <vector>

TEST_CASE("vk chat tables: the copy of the game's completion names has the game's entries") {
    using namespace vk1::detail::chat_detail;
    // The game's own lists (`src/godot_bindings/chat_internal.hpp`).
    const std::vector<std::string> time = {"dawn", "day", "noon", "dusk", "night", "midnight"};
    std::vector<std::string> mine_time;
    for (const auto& when : kTimeOfDay) mine_time.emplace_back(when.name);
    CHECK(mine_time == time);

    const std::vector<std::string> biomes = {"ocean", "hills", "plains"};
    CHECK(std::vector<std::string>(std::begin(kBiomeNames), std::end(kBiomeNames)) == biomes);

    const std::vector<std::string> verbs = {"set", "speed"};
    CHECK(std::vector<std::string>(std::begin(kTimeVerbs), std::end(kTimeVerbs)) == verbs);

    const std::vector<std::string> paste = {"undo", "fluids", "gaps", "air", "strict"};
    CHECK(std::vector<std::string>(std::begin(kPasteKeywords), std::end(kPasteKeywords)) ==
          paste);

    std::vector<std::string> mobs;
    for (const auto& mob : kMobs) {
        mobs.emplace_back(mob.name);
        mobs.emplace_back(mob.tool);
    }
    // The game's two mobs, plus the skeleton this build adds -- every mob's tool stays
    // the goblin's.
    CHECK(mobs == std::vector<std::string>({"goblin", "goblin", "zombie", "goblin",
                                            "skeleton", "goblin"}));
}
