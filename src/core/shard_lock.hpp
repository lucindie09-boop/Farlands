#ifndef FARLANDS_SHARD_LOCK_HPP
#define FARLANDS_SHARD_LOCK_HPP

// Shard locking for ChunkMap: the RAII lock types, the timed acquisition
// helpers they are built on, and the per-shard telemetry the perf report reads.
//
// They live here rather than in chunk_map.hpp so that the map's header stays a
// description of the map. ChunkMap re-exports both lock types as member
// aliases, so `ChunkMap::ShardLock` / `ChunkMap::ExclusiveShardLock` still name
// them and no call site had to change when this was split out.

#include "core/lock_order_checker.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <vector>

namespace VoxelEngine {

class ChunkMap; // friend of both lock types below

// How many shards the map is split across. ChunkMap::kNumShards aliases this.
// lock_order_checker.hpp tracks held shards in a std::bitset<64>, so the count
// can never exceed 64 — asserted here, where the number is defined.
inline constexpr size_t kShardCount = 64;
static_assert(kShardCount <= 64, "lock_order_checker's held-shard bitset is 64 wide");

// Every wait on any shard, for the P page's `Locks` row: one count and one worst
// wait, for the whole session. NOT drained, unlike ShardLockStats below: the
// page is drawn while the run is going, so its number has to be the session's,
// and a drained counter would show the report interval instead. Two relaxed
// atomics on the contended path only; the uncontended path never reaches here.
namespace shard_lock_totals {
inline std::atomic<uint64_t> g_waits{0};
inline std::atomic<uint64_t> g_wait_max_ns{0};

inline void record(uint64_t ns) {
    g_waits.fetch_add(1, std::memory_order_relaxed);
    uint64_t m = g_wait_max_ns.load(std::memory_order_relaxed);
    while (ns > m && !g_wait_max_ns.compare_exchange_weak(m, ns, std::memory_order_relaxed)) {}
}

// The session's numbers so far, read without clearing them.
inline void read(uint64_t& waits, uint64_t& worst_ns) {
    waits = g_waits.load(std::memory_order_relaxed);
    worst_ns = g_wait_max_ns.load(std::memory_order_relaxed);
}
} // namespace shard_lock_totals

// Per-shard lock telemetry, read by the perf report to attribute the main
// thread's spike frames. Every counter is relaxed: each field is independently
// consistent, but two fields are never consistent with each other, which is
// fine — these are diagnostics, not state.
struct ShardLockStats {
    std::atomic<uint64_t> shared_contended{0};
    std::atomic<uint64_t> shared_wait_total_ns{0};
    std::atomic<uint64_t> shared_wait_max_ns{0};
    std::atomic<uint64_t> excl_contended{0};
    std::atomic<uint64_t> excl_wait_total_ns{0};
    std::atomic<uint64_t> excl_wait_max_ns{0};
    std::atomic<uint64_t> excl_hold_total_ns{0};
    std::atomic<uint64_t> excl_hold_max_ns{0};

    void record_wait(bool exclusive, uint64_t ns) {
        shard_lock_totals::record(ns);
        if (exclusive) {
            excl_contended.fetch_add(1, std::memory_order_relaxed);
            excl_wait_total_ns.fetch_add(ns, std::memory_order_relaxed);
            uint64_t m = excl_wait_max_ns.load(std::memory_order_relaxed);
            while (ns > m && !excl_wait_max_ns.compare_exchange_weak(m, ns, std::memory_order_relaxed)) {}
        } else {
            shared_contended.fetch_add(1, std::memory_order_relaxed);
            shared_wait_total_ns.fetch_add(ns, std::memory_order_relaxed);
            uint64_t m = shared_wait_max_ns.load(std::memory_order_relaxed);
            while (ns > m && !shared_wait_max_ns.compare_exchange_weak(m, ns, std::memory_order_relaxed)) {}
        }
    }

    void record_hold(uint64_t ns) {
        excl_hold_total_ns.fetch_add(ns, std::memory_order_relaxed);
        uint64_t m = excl_hold_max_ns.load(std::memory_order_relaxed);
        while (ns > m && !excl_hold_max_ns.compare_exchange_weak(m, ns, std::memory_order_relaxed)) {}
    }

    // Aggregated across all shards, and drained: the counters reset so each
    // perf-report interval measures itself, matching reset_all() on the timers.
    void drain_into(uint64_t out[8]) {
        auto pull = [](std::atomic<uint64_t>& a) { return a.exchange(0, std::memory_order_relaxed); };
        out[0] += pull(shared_contended);
        out[1] += pull(shared_wait_total_ns);
        out[2] = std::max(out[2], pull(shared_wait_max_ns));
        out[3] += pull(excl_contended);
        out[4] += pull(excl_wait_total_ns);
        out[5] = std::max(out[5], pull(excl_wait_max_ns));
        out[6] += pull(excl_hold_total_ns);
        out[7] = std::max(out[7], pull(excl_hold_max_ns));
    }
};

// Who a shared acquisition was waiting behind. A reader cannot ask SRW which
// thread blocks it, and a queued writer blocks new readers *before* it holds
// anything — so the answer has to come from the writer: each exclusive path
// marks what it is before it tries, and a reader that has to wait samples the
// mark. One relaxed store per exclusive acquisition, one relaxed load in the
// failure branch of try_lock_shared, two thread-local adds. Nothing at all on
// the uncontended read path.
//
// Named for the section, not for a caller: `all-exclusive` is the whole-map
// clear()/reserve(), `keys-exclusive` any multi-shard write band (lighting, the
// fluid drain, edits), `insert` and `erase` the two single-shard write accessors.
//
// What a mark covers is the *queueing*: it goes up before try_lock, so a writer
// waiting behind a long reader is labelled for as long as it waits, and a reader
// that then blocks behind it reads that label. A band whose caller keeps holding
// the shards after the acquiring function has returned is labelled only if that
// caller marks as well — clear() and reserve() do, because their own bodies are
// the hold. A reader stalled by an unmarked hold samples `none`, which is what a
// slow-rebuild line prints as `wait_kind=none` with a wait above zero: a wait that
// happened, by a writer this instrumentation cannot name.
namespace shard_writer {
inline constexpr uint8_t kNone = 0;
inline constexpr uint8_t kAllExclusive = 1;
inline constexpr uint8_t kKeysExclusive = 2;
inline constexpr uint8_t kInsert = 3;
inline constexpr uint8_t kErase = 4;
inline constexpr uint8_t kKindCount = 5;

inline const char* name(uint8_t kind) {
    if (kind == kAllExclusive) return "all-exclusive";
    if (kind == kKeysExclusive) return "keys-exclusive";
    if (kind == kInsert) return "insert";
    if (kind == kErase) return "erase";
    return "none";
}

// Best-effort under overlap: two writers on different shards both store, so this
// names the last one to enter — which is also the one a new reader is most likely
// queued behind. Read only by a diagnostic.
inline std::atomic<uint8_t> current{kNone};

// Scoped, so an early return cannot leave a kind up and make the log lie. It
// restores what was there before, which handles one writer path taking an
// exclusive lock inside another (clear() during teardown).
class [[nodiscard]] Mark {
public:
    explicit Mark(uint8_t kind) noexcept
        : previous_(current.exchange(kind, std::memory_order_relaxed)) {}
    ~Mark() { current.store(previous_, std::memory_order_relaxed); }
    Mark(const Mark&) = delete;
    Mark& operator=(const Mark&) = delete;

private:
    uint8_t previous_;
};
} // namespace shard_writer

// Writer holds, sliced by writer kind: the counterpart to shard_wait below, and
// the number that says whether a reader's stall came from a long section or from
// a short one it happened to land on.
//
// Global atomics rather than thread-local, unlike shard_wait: a hold belongs to
// the writer, and the writer is not always the thread that reports. The sky-light
// pass on a freshly installed chunk and the fluid drain both run on the main
// thread today, but the tally must not depend on that staying true.
//
// Cost: three relaxed atomics on release of an exclusive section, and none on
// acquire or anywhere in the shared path. Exclusive sections are rare next to the
// reads they block (one per completed chunk, one per drained fluid wake), so this
// is not a measurable addition to a section that costs microseconds anyway.
//
// The single-shard writes (insert/erase/find_and_erase*) take their unique_lock
// through shard_lock_detail::lock_excl_timed, which times the wait and not the
// hold, so they report their hold through ScopedHold below: two clock reads and
// one record per write, which is tens of nanoseconds against a map insert and is
// what makes this tally complete rather than skewed towards the rare bands.
namespace shard_hold {
struct Tally {
    std::atomic<uint64_t> count{0};
    std::atomic<uint64_t> total_ns{0};
    std::atomic<uint64_t> max_ns{0};
};

// Constant-initialised atomics: safe to touch from any thread at any time, with
// no static-construction-order question.
inline Tally g_by_kind[shard_writer::kKindCount];

inline void record(uint8_t kind, uint64_t hold_ns) {
    if (kind >= shard_writer::kKindCount) return;
    Tally& t = g_by_kind[kind];
    t.count.fetch_add(1, std::memory_order_relaxed);
    t.total_ns.fetch_add(hold_ns, std::memory_order_relaxed);
    uint64_t m = t.max_ns.load(std::memory_order_relaxed);
    while (hold_ns > m && !t.max_ns.compare_exchange_weak(m, hold_ns, std::memory_order_relaxed)) {}
}

// A hold for one single-shard write. Construct it BEFORE the lock and call
// start() once the lock is actually held, not before: locals die in reverse, so
// this records after the lock is released, and starting late keeps the time spent
// queueing out of it -- that time is the wait tally's, and counting it twice would
// report a section as long as the stall it caused.
//
// Scoped and not a pair of calls, for the same reason shard_writer::Mark is: the
// writes in chunk_map_inline.hpp return early on a miss, and a bare record at the
// bottom of each would miss exactly those paths.
class [[nodiscard]] ScopedHold {
public:
    explicit ScopedHold(uint8_t kind) noexcept : kind_(kind) {}
    ~ScopedHold() { stop(); }
    // Call with the lock held. Called twice, the first window is recorded and the
    // second starts fresh rather than being folded into it.
    void start() noexcept {
        stop();
        began_ = std::chrono::steady_clock::now();
        begun_ = true;
    }
    void stop() noexcept {
        if (!begun_) return;
        begun_ = false;
        const uint64_t ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - began_).count());
        record(kind_, ns);
    }
    ScopedHold(const ScopedHold&) = delete;
    ScopedHold& operator=(const ScopedHold&) = delete;

private:
    uint8_t kind_;
    bool begun_ = false;
    std::chrono::steady_clock::time_point began_{};
};

// out is 3 * kKindCount, as (count, total_ns, max_ns) triples in kind order.
// Drains, so each caller measures its own interval, matching ShardLockStats.
inline void drain(uint64_t* out) {
    for (uint8_t k = 0; k < shard_writer::kKindCount; ++k) {
        Tally& t = g_by_kind[k];
        out[3 * k + 0] = t.count.exchange(0, std::memory_order_relaxed);
        out[3 * k + 1] = t.total_ns.exchange(0, std::memory_order_relaxed);
        out[3 * k + 2] = t.max_ns.exchange(0, std::memory_order_relaxed);
    }
}

// One "[lock-holds]" line from a drained tally, skipping kinds that held nothing
// so the line stays short in the common case. buf needs ~48 bytes per kind.
inline void format(const uint64_t* tallies, char* buf, size_t size) {
    size_t used = 0;
    const int head = std::snprintf(buf, size, "[lock-holds]");
    if (head > 0) used = static_cast<size_t>(head);
    for (uint8_t k = 0; k < shard_writer::kKindCount; ++k) {
        const uint64_t count = tallies[3 * k + 0];
        if (count == 0 || used >= size) continue;
        const int wrote = std::snprintf(buf + used, size - used, " %s: %llu holds, %.3f ms total, %.3f ms max;",
                                        shard_writer::name(k),
                                        static_cast<unsigned long long>(count),
                                        static_cast<double>(tallies[3 * k + 1]) / 1e6,
                                        static_cast<double>(tallies[3 * k + 2]) / 1e6);
        if (wrote > 0) used += static_cast<size_t>(wrote);
    }
    (void)used;
}
} // namespace shard_hold

// This thread's shared-acquisition waits, split by writer kind. Thread-local
// because a rebuild's figure has to be its own lookups' waits: the pool's workers
// contend on the same shards, and their waits are not the frame's. (The per-shard
// ShardLockStats above counts every thread and is drained by the perf report;
// this is the same event, sliced by kind and by thread.)
namespace shard_wait {
struct Tally {
    uint64_t waits = 0;
    uint64_t ns = 0;
};
struct Snapshot {
    Tally by_kind[shard_writer::kKindCount];
};

inline thread_local Snapshot g_this_thread{};

inline void record(uint8_t kind, uint64_t wait_ns) {
    Tally& t = g_this_thread.by_kind[kind];
    ++t.waits;
    t.ns += wait_ns;
}

inline Snapshot snapshot() { return g_this_thread; }

struct Delta {
    uint64_t waits = 0;
    uint64_t ns = 0;
    uint8_t kind = shard_writer::kNone; // the kind that accounts for most of the wait
    uint64_t kind_ns = 0;
};

inline Delta delta(const Snapshot& before, const Snapshot& after) {
    Delta d;
    for (uint8_t k = 0; k < shard_writer::kKindCount; ++k) {
        const Tally& a = after.by_kind[k];
        const Tally& b = before.by_kind[k];
        d.waits += a.waits - b.waits;
        d.ns += a.ns - b.ns;
        if (a.ns - b.ns > d.kind_ns) {
            d.kind_ns = a.ns - b.ns;
            d.kind = k;
        }
    }
    return d;
}
} // namespace shard_wait

namespace shard_lock_detail {
// Contended-acquisition telemetry. The uncontended path is a single try_lock:
// no clock read, no counter write. A contended one pays one clock pair and a
// couple of relaxed fetch_adds — which is exactly the event being measured.
inline std::shared_lock<std::shared_mutex> lock_shared_timed(std::shared_mutex& m, ShardLockStats& st) {
    if (m.try_lock_shared()) return std::shared_lock<std::shared_mutex>(m, std::adopt_lock);
    // Sampled before the wait: this is the writer that is queued, not the one
    // that may have let us through.
    const uint8_t kind = shard_writer::current.load(std::memory_order_relaxed);
    const auto t0 = std::chrono::steady_clock::now();
    m.lock_shared();
    const uint64_t waited_ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
    st.record_wait(false, waited_ns);
    shard_wait::record(kind, waited_ns);
    return std::shared_lock<std::shared_mutex>(m, std::adopt_lock);
}

inline std::unique_lock<std::shared_mutex> lock_excl_timed(std::shared_mutex& m, ShardLockStats& st) {
    if (m.try_lock()) return std::unique_lock<std::shared_mutex>(m, std::adopt_lock);
    const auto t0 = std::chrono::steady_clock::now();
    m.lock();
    st.record_wait(true, static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()));
    return std::unique_lock<std::shared_mutex>(m, std::adopt_lock);
}

// Single-shard write accessors (insert/erase/...) use lock_excl_timed directly:
// wait telemetry only, no hold clock. Those writes run millions of times per
// session, and any per-call clock read or atomic write inside the critical
// section lands on the same cache line as the mutex — measurable overhead that
// amplifies the very convoys being diagnosed.
} // namespace shard_lock_detail

// RAII lock that holds shared_locks on one or more shards in ascending
// shard-index order (deadlock-safe).
class [[nodiscard]] ShardLock {
    friend class ChunkMap;
    std::vector<std::shared_lock<std::shared_mutex>> locks_;
#ifdef DEBUG_ENABLED
    std::vector<size_t> shard_indices_;
#endif
    ShardLock() = default;
public:
    ShardLock(ShardLock&&) = default;
#ifndef DEBUG_ENABLED
    ShardLock& operator=(ShardLock&&) = default;
#else
    ShardLock& operator=(ShardLock&& other) noexcept {
        if (this != &other) {
            for (auto si : shard_indices_) LOCK_ORDER_RELEASE(si);
            locks_ = std::move(other.locks_);
            shard_indices_ = std::move(other.shard_indices_);
        }
        return *this;
    }
#endif
    ~ShardLock() {
#ifdef DEBUG_ENABLED
        for (auto si : shard_indices_) LOCK_ORDER_RELEASE(si);
#endif
    }
    // Releases all held shard locks. Callers that re-lock periodically
    // (e.g. a long raycast refreshing its all-shard lock) MUST release
    // before re-acquiring: constructing a fresh lock_all() while the
    // previous one is still held is a recursive shared acquisition, which
    // SRW blocks forever once a writer is queued on any shard.
    void reset() noexcept {
#ifdef DEBUG_ENABLED
        for (auto si : shard_indices_) LOCK_ORDER_RELEASE(si);
        shard_indices_.clear();
#endif
        locks_.clear();
    }

#ifdef DEBUG_ENABLED
    // How many shards this lock actually holds. A lock's extent is otherwise
    // invisible from the outside, so tests read it here (debug builds only).
    [[nodiscard]] size_t shard_count() const noexcept { return locks_.size(); }
#endif
};

// RAII lock that holds unique_locks (exclusive) on one or more shards.
class [[nodiscard]] ExclusiveShardLock {
    friend class ChunkMap;
    std::vector<std::unique_lock<std::shared_mutex>> locks_;
#ifdef DEBUG_ENABLED
    std::vector<size_t> shard_indices_;
#endif
    ExclusiveShardLock() = default;
public:
    ExclusiveShardLock(ExclusiveShardLock&&) = default;
#ifndef DEBUG_ENABLED
    ExclusiveShardLock& operator=(ExclusiveShardLock&&) = default;
#else
    ExclusiveShardLock& operator=(ExclusiveShardLock&& other) noexcept {
        if (this != &other) {
            for (auto si : shard_indices_) LOCK_ORDER_RELEASE_EX(si);
            locks_ = std::move(other.locks_);
            shard_indices_ = std::move(other.shard_indices_);
            // The hold-telemetry state moves with the locks: a lock's
            // destructor reports the hold time from acquired_at_ over
            // held_count_ stats pointers, so leaving them behind would
            // report a zero hold on the moved-to lock and a bogus one on
            // the moved-from one. The source is zeroed, so destroying it
            // accounts nothing — which held_count_ == 0 already means.
            held_count_ = other.held_count_;
            for (size_t n = 0; n < held_count_; ++n)
                held_stats_[n] = other.held_stats_[n];
            acquired_at_ = other.acquired_at_;
            hold_kind_ = other.hold_kind_;
            other.held_count_ = 0;
        }
        return *this;
    }
#endif
    ~ExclusiveShardLock() {
#ifdef DEBUG_ENABLED
        for (auto si : shard_indices_) LOCK_ORDER_RELEASE_EX(si);
#endif
        // Writer hold accounting for the multi-shard exclusive locks (the
        // light workers' 27-key region, the install path). These are rare
        // compared to the single-shard writes, so the clock read here is
        // nothing — and their hold time is the number that names a long
        // reader stall. No-op for the moved-from lock.
        if (held_count_ != 0) {
            const auto now = std::chrono::steady_clock::now();
            const uint64_t ns = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(now - acquired_at_).count());
            for (size_t n = 0; n < held_count_; ++n) {
                held_stats_[n]->record_hold(ns);
            }
            // Per-kind, and once for the section rather than once per shard: the
            // section is what a reader waits for. The clock starts when the last
            // shard was taken (see the acquisition helpers), so the time spent
            // queueing for the lock is the wait telemetry's, not this one's.
            shard_hold::record(hold_kind_, ns);
        }
    }

private:
    // The stats object of each acquired shard, filled at acquisition. Raw
    // pointers rather than a base+index because shards are bigger than
    // their stats — indexing from &shards_[0].stats would walk straight
    // into mutexes and maps.
    ShardLockStats* held_stats_[kShardCount] = {};
    size_t held_count_ = 0;
    std::chrono::steady_clock::time_point acquired_at_{};
    // Which writer this section is, for shard_hold above. Set by the acquiring
    // ChunkMap member (it is a friend): the constructor cannot know, and the lock
    // is the thing whose lifetime is the hold. Nested exclusive locks of different
    // kinds would each attribute their own section, which stays honest; nothing in
    // this tree takes one band exclusive while holding another.
    uint8_t hold_kind_ = shard_writer::kNone;
};

} // namespace VoxelEngine

#endif // FARLANDS_SHARD_LOCK_HPP
