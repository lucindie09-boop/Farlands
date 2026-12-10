// The Sky page's apply hooks. See vk_apply.hpp.
//
//   godrays          -> the god-ray overlay's switch. V1's sky pass draws no god-ray overlay
//                       (`GODRAYS_OVERLAY`'s pass is not ported), so the row moves nothing:
//                       no hook.
//   godrays_quality  -> that overlay's quality: no hook, for the same reason.
//
// The file stays with an empty table so the page has its own place in the contract: the
// screen reports both rows as "not applied in V1" from `print_not_applied`.

#include "tools/vk/vk_apply.hpp"

#include <cstddef>

namespace vk1 {
namespace detail {
const ApplyHook* sky_hooks(size_t& count) {
    // No row of this page has a hook yet; the comment at the top says why each one.
    count = 0;
    return nullptr;
}

} // namespace detail
} // namespace vk1
