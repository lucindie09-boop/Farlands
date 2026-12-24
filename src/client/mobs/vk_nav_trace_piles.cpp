// The session recorder's pile census (`nav_trace::piles`): once a second, one event line a live
// drop -- id, block, count, where it is and how fast it still moves -- so a dropped item's whole
// life (the throw, the roll, the merge, the take) is in the file rather than only its birth.
// Split from vk_nav_trace.cpp when that file reached the line cap; the recorder state it shares
// is `vk_nav_trace_internal.hpp`'s.

#include "src/client/mobs/vk_nav_trace.hpp"

#include "src/client/render/vk_items.hpp"
#include "src/client/mobs/vk_nav_trace_internal.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {
namespace nav_trace {

void piles(const ItemDrops& drops, double delta) {
    internal::Recorder& r = internal::rec();
    if (!r.enabled) return;
    r.next_pile -= delta;
    if (r.next_pile > 0.0) return;
    r.next_pile = internal::kSampleSeconds;
    for (const ItemDrop& pile : drops.piles()) {
        char buf[192];
        std::snprintf(buf, sizeof(buf),
                      "PILE id=%d block=%d x%d at %.2f,%.2f,%.2f vel=%.2f,%.2f,%.2f age=%.1f",
                      pile.id, pile.block_id, pile.count,
                      static_cast<double>(pile.position.x), static_cast<double>(pile.position.y),
                      static_cast<double>(pile.position.z), static_cast<double>(pile.velocity.x),
                      static_cast<double>(pile.velocity.y), static_cast<double>(pile.velocity.z),
                      pile.age);
        internal::append_capped(r.events, internal::stamp(r) + buf, internal::kMaxLines);
    }
}

} // namespace nav_trace
} // namespace detail
} // namespace vk1
