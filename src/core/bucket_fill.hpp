#ifndef FARLANDS_CORE_BUCKET_FILL_HPP
#define FARLANDS_CORE_BUCKET_FILL_HPP

// -----------------------------------------------------------------------------
// The bucket's two directions, as one rule.
//
// `data/items.json` gives each filled bucket a `use` that pours its liquid
// (`{"kind": "pour", "block": "water"}`) and gives the empty bucket `{"kind": "fill"}`.
// What it does not say is which liquid a fill turns into: that pairing is this file's,
// so the edit path and a test ask the same question instead of each carrying a switch.
//
// A liquid with no filled bucket is not fillable, and a name that is not a filled bucket
// is not a liquid. Both directions answer null, which the callers report rather than
// guess at.
// -----------------------------------------------------------------------------

#include <cstring>

namespace farlands {
namespace bucket {

// The filled bucket a liquid source turns into (`"water"` -> `"water_bucket"`), or null.
[[nodiscard]] inline const char* fill_item_for(const char* liquid_block_name) noexcept {
    if (liquid_block_name == nullptr) return nullptr;
    if (std::strcmp(liquid_block_name, "water") == 0) return "water_bucket";
    if (std::strcmp(liquid_block_name, "lava") == 0) return "lava_bucket";
    if (std::strcmp(liquid_block_name, "acid") == 0) return "acid_bucket";
    return nullptr;
}

// The liquid a filled bucket holds (`"water_bucket"` -> `"water"`), or null.
[[nodiscard]] inline const char* liquid_of(const char* filled_item_name) noexcept {
    if (filled_item_name == nullptr) return nullptr;
    if (std::strcmp(filled_item_name, "water_bucket") == 0) return "water";
    if (std::strcmp(filled_item_name, "lava_bucket") == 0) return "lava";
    if (std::strcmp(filled_item_name, "acid_bucket") == 0) return "acid";
    return nullptr;
}

} // namespace bucket
} // namespace farlands

#endif // FARLANDS_CORE_BUCKET_FILL_HPP
