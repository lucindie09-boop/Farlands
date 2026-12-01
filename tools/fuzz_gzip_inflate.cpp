#include "schematic/gzip_inflate.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

using namespace VoxelEngine::schematic;

// The inflater is the first thing a pasted block file runs through, and its input
// is whoever's: a `.schematic` is a gzip member, a `.schem` is gzip or zlib, and a
// bare NBT dump is not compressed at all. Both entry points are driven with the
// same bytes, because auto-detection is the call the game makes and the explicit
// kinds are the branches it decides between.
//
// The output cap is far below InflateLimits' 512 MB default: a header that claims
// half a gigabyte from nine bytes is the case this harness wants to reach, not pay
// for, and a fuzz run has to stay fast enough to explore.
namespace {

constexpr size_t kMaxInflatedBytes = 1u << 20;  // 1 MiB
const InflateLimits kLimits{kMaxInflatedBytes};

// The same bytes twice must inflate to the same bytes. The reader downstream
// pastes a build, so a decompressor whose second answer differed would be a bug
// the game's own determinism would hide until it mattered.
void require_deterministic(const uint8_t* data, size_t size, WrapKind kind,
                           const std::vector<uint8_t>& first) {
    std::vector<uint8_t> second;
    std::string error;
    if (!inflate_wrapped(data, size, kind, second, &error, kLimits)) std::abort();
    if (second != first) std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // Every wrapper kind on the same bytes: a gzip member read as zlib and vice
    // versa is exactly the misdetection a hand-edited file has.
    for (WrapKind kind : {WrapKind::Gzip, WrapKind::Zlib, WrapKind::Raw}) {
        std::vector<uint8_t> out;
        std::string error;
        if (!inflate_wrapped(data, size, kind, out, &error, kLimits)) continue;
        if (out.size() > kLimits.max_output_bytes) std::abort();
        require_deterministic(data, size, kind, out);
    }

    std::vector<uint8_t> out;
    WrapKind detected = WrapKind::Raw;
    std::string error;
    if (inflate_auto(data, size, out, &detected, &error, kLimits)) {
        if (out.size() > kLimits.max_output_bytes) std::abort();
        if (detected != WrapKind::Gzip && detected != WrapKind::Zlib &&
            detected != WrapKind::Raw) {
            std::abort();
        }
        // Whatever detection chose, the explicit path must not disagree about the
        // bytes: auto inflates concatenated gzip members in sequence, so the
        // explicit member's output is what that sequence begins with.
        std::vector<uint8_t> explicit_out;
        std::string explicit_error;
        if (inflate_wrapped(data, size, detected, explicit_out, &explicit_error, kLimits)) {
            if (explicit_out.size() > out.size()) std::abort();
            if (!std::equal(explicit_out.begin(), explicit_out.end(), out.begin())) {
                std::abort();
            }
        }
    }

    // A limit is a promise: whatever the stream claims, output past it fails.
    const InflateLimits tiny{16};
    std::vector<uint8_t> small;
    if (inflate_auto(data, size, small, nullptr, nullptr, tiny) && small.size() > 16) {
        std::abort();
    }

    return 0;
}
