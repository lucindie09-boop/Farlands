#ifndef FARLANDS_NODE_CACHE_HPP
#define FARLANDS_NODE_CACHE_HPP

// Open-addressed memo for world-aligned sampler nodes. unordered_map pays a
// heap allocation per entry — thousands per chunk once the amplification
// bio-grid is memoized — while the keys here are dense uint64s, so a flat
// power-of-two table with linear probing is both faster and allocation-free
// after construction. Values must be trivially copyable.
//
// Slot key 0 means empty; real keys are stored as key + 1 (a key of
// UINT64_MAX would wrap to 0, but callers pack float bits or small ints,
// which never produce it).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace VoxelEngine {

template <typename V>
class NodeCacheT {
public:
    explicit NodeCacheT(size_t capacity = 16384)
        : cap_(capacity) {
        size_t slots = 1024;
        while (slots < capacity * 2) slots <<= 1;
        table_.assign(slots, Slot{});
        mask_ = slots - 1;
    }

    [[nodiscard]] const V* find(uint64_t key) const noexcept {
        const size_t i = slot_for(key);
        for (size_t n = 0; n <= mask_; ++n) {
            const Slot& s = table_[(i + n) & mask_];
            if (s.key == 0) return nullptr;
            if (s.key == key + 1) return &s.value;
        }
        return nullptr;
    }

    void emplace(uint64_t key, const V& value) {
        if (count_ >= cap_) {
            clear();
        }
        const size_t i = slot_for(key);
        for (size_t n = 0; n <= mask_; ++n) {
            Slot& s = table_[(i + n) & mask_];
            if (s.key == 0) {
                s.key = key + 1;
                s.value = value;
                ++count_;
                return;
            }
            if (s.key == key + 1) {
                s.value = value;
                return;
            }
        }
    }

    void clear() noexcept {
        for (Slot& s : table_) s.key = 0;
        count_ = 0;
    }

    [[nodiscard]] size_t size() const noexcept { return count_; }

private:
    struct Slot {
        uint64_t key = 0;
        V value{};
    };

    static size_t mix(uint64_t key) noexcept {
        // Fibonacci hashing: the high bits of key * phi are the well-mixed
        // ones, and & mask keeps the low bits of the product's top half.
        return static_cast<size_t>((key * 0x9E3779B97F4A7C15ULL) >> 32);
    }

    size_t slot_for(uint64_t key) const noexcept {
        return mix(key) & mask_;
    }

    std::vector<Slot> table_;
    size_t mask_ = 0;
    size_t count_ = 0;
    size_t cap_;
};

} // namespace VoxelEngine

#endif // FARLANDS_NODE_CACHE_HPP
