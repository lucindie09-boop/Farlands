// `/clearmobs`, out of the frame loop's mob file (the 500-line cap). See vk_mobs.hpp.

#include "src/client/mobs/vk_mobs.hpp"

namespace vk1 {
namespace detail {

int32_t MobSim::clear() {
    // A clear is a tidy-up, not a kill: no loot, no death, no drop. Bodies that carry a
    // route lose it with them, which is what "no mobs" means for the frame loop.
    const int32_t removed = alive_count();
    bodies_.clear();
    return removed;
}

} // namespace detail
} // namespace vk1
