#ifndef FARLANDS_VOXEL_ENGINE_THREAD_POOL_HPP
#define FARLANDS_VOXEL_ENGINE_THREAD_POOL_HPP
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <condition_variable>
#include <cstddef>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <type_traits>
#include <queue>
#include <thread>
#include <vector>

namespace VoxelEngine {

// Task classes are reported separately by the pool: the fill's total worker
// cost used to be one number, so the non-generation share (mesh, light region,
// far build, saves) could not be attributed. Chunk meshes are split into the
// first build and every later remesh, and region uploads are their own class:
// a fill can dirty many regions without building another chunk mesh. Count is
// final; the names are the keys ChunkManager.get_pool_stats() exposes.
enum class PoolTaskClass : uint8_t {
    Other = 0,
    Generation,
    MeshFirst,
    MeshRemesh,
    RegionUpload,
    Light,
    Far,
    Save,
    Path,
    Field,
    Prefetch,
    Count,
};

inline constexpr size_t kPoolTaskClassCount = static_cast<size_t>(PoolTaskClass::Count);

inline const char* pool_task_class_name(PoolTaskClass cls) noexcept {
    switch (cls) {
        case PoolTaskClass::Generation: return "generation";
        case PoolTaskClass::MeshFirst: return "mesh_first";
        case PoolTaskClass::MeshRemesh: return "mesh_remesh";
        case PoolTaskClass::RegionUpload: return "region_upload";
        case PoolTaskClass::Light: return "light";
        case PoolTaskClass::Far: return "far";
        case PoolTaskClass::Save: return "save";
        case PoolTaskClass::Path: return "path";
        // The crowd's shared flow field: its own class, so a probe can read what the crowd's
        // shared search costs apart from the per-agent plans it replaced.
        case PoolTaskClass::Field: return "field";
        case PoolTaskClass::Prefetch: return "prefetch";
        case PoolTaskClass::Other:
        case PoolTaskClass::Count:
            break;
    }
    return "other";
}

struct Task {
    virtual ~Task() = default;
    virtual void execute() = 0;
    PoolTaskClass task_class = PoolTaskClass::Other;
};

template<typename F>
struct FnTask : Task {
    explicit FnTask(F f, PoolTaskClass cls = PoolTaskClass::Other) : fn_(std::move(f)) {
        task_class = cls;
    }
    F fn_;
    void execute() override { fn_(); }
};

class ThreadPool {
public:
    explicit ThreadPool(std::size_t num_threads = default_thread_count())
        : stop_flag_(false), next_worker_(0)
    {
        num_threads = std::max(std::size_t(1), num_threads);

        // Create every per-worker queue before starting any thread. Each
        // worker navigates queues_[idx] on entry, and std::deque keeps its
        // map/finish pointers inside this object; growing it while a freshly
        // spawned worker reads those pointers is a data race (the pool object
        // often lives on the caller's stack, so TSan reports it there).
        for (std::size_t i = 0; i < num_threads; ++i)
            queues_.emplace_back();

        workers_.reserve(num_threads);
        for (std::size_t i = 0; i < num_threads; ++i)
            workers_.emplace_back([this, i] { worker_loop(i); });
    }

    ~ThreadPool() {
        shutdown();
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    template<typename F>
    void fire_and_forget(F&& f, PoolTaskClass cls = PoolTaskClass::Other) {
        enqueue_task(std::make_unique<FnTask<std::decay_t<F>>>(std::forward<F>(f), cls));
    }

    void enqueue_task(std::unique_ptr<Task> task, bool high_priority = false) {
        if (stop_flag_.load(std::memory_order_acquire))
            std::abort();

        std::size_t idx = next_worker_.fetch_add(1, std::memory_order_relaxed) % queues_.size();
        auto& q = queues_[idx];
        {
            std::unique_lock<std::mutex> lock(q.mtx);
            if (high_priority)
                q.high_pri.emplace(std::move(task));
            else
                q.normal.emplace(std::move(task));
        }
        total_queue_size_.fetch_add(1, std::memory_order_relaxed);
        if (high_priority) {
            high_priority_queue_size_.fetch_add(1, std::memory_order_relaxed);
        }
        // notify_one into a worker that is not asleep is a lost syscall: the
        // worker re-checks its queue under the mutex before it sleeps, so a
        // skipped signal is only skipped when the worker will see the task
        // on its own next pass. `waiting` is set under the same mutex.
        if (q.waiting.load(std::memory_order_relaxed)) {
            q.cv.notify_one();
        }
    }

    [[nodiscard]] std::size_t get_queue_size() const {
        return total_queue_size_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] std::size_t get_high_priority_queue_size() const {
        return high_priority_queue_size_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] std::size_t get_steal_count() const noexcept {
        return steal_count_.load(std::memory_order_relaxed);
    }

    // Idle time split by whether the pool had queued work when the worker
    // finished its previous task. "Idle while work is queued" is the
    // interesting one: it means the worker had nothing in its own queue and
    // either waited out the poll or failed to steal, not that the admission
    // controller had nothing to give it. The window runs from the end of the
    // previous task (or thread start) to the next task the worker takes, so it
    // includes the own-queue wait as well as the failed-steal path.
    struct ClassStats {
        uint64_t busy_ns = 0;
        uint64_t tasks = 0;
    };

    struct Stats {
        uint64_t idle_ns_with_work = 0;
        uint64_t idle_episodes_with_work = 0;
        uint64_t idle_ns_no_work = 0;
        uint64_t idle_episodes_no_work = 0;
        uint64_t steals = 0;
        std::array<ClassStats, kPoolTaskClassCount> classes{};
    };

    [[nodiscard]] Stats get_stats() const noexcept {
        Stats s;
        s.idle_ns_with_work = idle_ns_with_work_.load(std::memory_order_relaxed);
        s.idle_episodes_with_work = idle_episodes_with_work_.load(std::memory_order_relaxed);
        s.idle_ns_no_work = idle_ns_no_work_.load(std::memory_order_relaxed);
        s.idle_episodes_no_work = idle_episodes_no_work_.load(std::memory_order_relaxed);
        s.steals = steal_count_.load(std::memory_order_relaxed);
        for (size_t i = 0; i < kPoolTaskClassCount; ++i) {
            s.classes[i].busy_ns = class_counters_[i].busy_ns.load(std::memory_order_relaxed);
            s.classes[i].tasks = class_counters_[i].tasks.load(std::memory_order_relaxed);
        }
        return s;
    }

    [[nodiscard]] std::size_t get_worker_count() const noexcept {
        return workers_.size();
    }

    void shutdown() {
        if (stop_flag_.exchange(true))
            return;
        for (auto& q : queues_)
            q.cv.notify_all();
        for (auto& w : workers_) {
            if (w.joinable())
                w.join();
        }
    }

private:
    struct PerWorker {
        std::queue<std::unique_ptr<Task>> high_pri;
        std::queue<std::unique_ptr<Task>> normal;
        mutable std::mutex mtx;
        std::condition_variable cv;
        // Written under mtx around cv waits; read without it in enqueue_task.
        // A stale read only costs or saves a notify_one, never a task.
        std::atomic<bool> waiting{false};
    };

    // Pops one task from a queue (high-priority first). Caller MUST hold the
    // queue's mutex. Task costs here are highly non-uniform (an empty-sky mesh
    // build is ~7x cheaper than a dense-terrain one), so a round-robin enqueue
    // can leave one worker with a long tail of expensive builds while others
    // sit idle. Work stealing rebalances: an idle worker grabs a task from a
    // busy worker's queue instead of blocking.
    std::unique_ptr<Task> pop_one(PerWorker& q) {
        auto& heap = !q.high_pri.empty() ? q.high_pri : q.normal;
        if (heap.empty()) return nullptr;
        std::unique_ptr<Task> task = std::move(heap.front());
        heap.pop();
        if (&heap == &q.high_pri) {
            high_priority_queue_size_.fetch_sub(1, std::memory_order_relaxed);
        }
        total_queue_size_.fetch_sub(1, std::memory_order_relaxed);
        return task;
    }

    // Scan the other workers' queues (round-robin, try-lock so a busy queue
    // never blocks a thief) and steal one task. High-priority tasks are stolen
    // first so a latency-critical build is not stranded behind slow work on
    // its dispatch worker.
    std::unique_ptr<Task> steal_task(std::size_t self) {
        const std::size_t n = queues_.size();
        for (std::size_t i = 1; i < n; ++i) {
            std::size_t target = (self + i) % n;
            PerWorker& q = queues_[target];
            std::unique_lock<std::mutex> lock(q.mtx, std::try_to_lock);
            if (!lock.owns_lock()) continue;
            std::unique_ptr<Task> task = pop_one(q);
            if (task) {
                steal_count_.fetch_add(1, std::memory_order_relaxed);
                return task;
            }
        }
        return nullptr;
    }

    void worker_loop(std::size_t idx) {
        auto& my = queues_[idx];
        std::chrono::steady_clock::time_point idle_start = std::chrono::steady_clock::now();
        uint64_t idle_queue = total_queue_size_.load(std::memory_order_relaxed);
        while (true) {
            std::unique_ptr<Task> task;
            {
                std::unique_lock<std::mutex> lock(my.mtx);
                // Poll for steal opportunities aggressively while work exists
                // anywhere in the pool; when everything is idle, sleep long so
                // 15 idle workers do not burn ~15k wakeups/sec churning.
                const auto poll = (total_queue_size_.load(std::memory_order_relaxed) > 0)
                                      ? kStealPollInterval
                                      : kIdlePollInterval;
                my.waiting.store(true, std::memory_order_relaxed);
                my.cv.wait_for(lock, poll, [this, &my] {
                    return stop_flag_.load(std::memory_order_acquire) ||
                           !my.high_pri.empty() || !my.normal.empty();
                });
                my.waiting.store(false, std::memory_order_relaxed);
                if (stop_flag_.load(std::memory_order_acquire) &&
                    my.high_pri.empty() && my.normal.empty())
                    return;
                task = pop_one(my);
            }
            if (!task) {
                // Own queue was empty (spurious wakeup / steal poll): try to
                // steal from a busy worker before going back to sleep.
                task = steal_task(idx);
                if (!task) continue;
            }
            const uint64_t idle_ns = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - idle_start).count());
            std::atomic<uint64_t>& ns_counter = idle_queue > 0 ? idle_ns_with_work_
                                                               : idle_ns_no_work_;
            std::atomic<uint64_t>& episode_counter = idle_queue > 0
                                                         ? idle_episodes_with_work_
                                                         : idle_episodes_no_work_;
            ns_counter.fetch_add(idle_ns, std::memory_order_relaxed);
            episode_counter.fetch_add(1, std::memory_order_relaxed);
            const auto task_start = std::chrono::steady_clock::now();
            const size_t task_class = static_cast<size_t>(task->task_class);
            task->execute();
            if (task_class < kPoolTaskClassCount) {
                const uint64_t task_ns = static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - task_start).count());
                class_counters_[task_class].busy_ns.fetch_add(task_ns, std::memory_order_relaxed);
                class_counters_[task_class].tasks.fetch_add(1, std::memory_order_relaxed);
            }
            idle_start = std::chrono::steady_clock::now();
            idle_queue = total_queue_size_.load(std::memory_order_relaxed);
        }
    }

    static std::size_t default_thread_count() noexcept {
        std::size_t hc = std::thread::hardware_concurrency();
        return (hc > 1) ? (hc - 1) : 1;
    }

    // While any task is queued anywhere in the pool, idle workers poll this
    // often to try stealing. Short enough to reclaim a stranded task within a
    // few milliseconds of it landing on a busy worker.
    static constexpr std::chrono::microseconds kStealPollInterval{1000};
    // When the whole pool is idle (nothing queued), idle workers sleep this
    // long between steal attempts. Long enough that 15 idle workers do not
    // burn ~15k wakeups/sec, short enough that a fresh burst of work is
    // picked up within a frame (~16ms). Enqueues still wake the target worker
    // immediately via notify_one, so this only caps steal latency.
    static constexpr std::chrono::microseconds kIdlePollInterval{16000};

    std::vector<std::thread> workers_;
    std::deque<PerWorker> queues_;
    std::atomic<bool> stop_flag_;
    std::atomic<std::size_t> next_worker_;
    std::atomic<std::size_t> total_queue_size_{0};
    std::atomic<std::size_t> high_priority_queue_size_{0};
    std::atomic<std::size_t> steal_count_{0};
    std::atomic<uint64_t> idle_ns_with_work_{0};
    std::atomic<uint64_t> idle_episodes_with_work_{0};
    std::atomic<uint64_t> idle_ns_no_work_{0};
    std::atomic<uint64_t> idle_episodes_no_work_{0};

    struct ClassCounter {
        std::atomic<uint64_t> busy_ns{0};
        std::atomic<uint64_t> tasks{0};
    };
    std::array<ClassCounter, kPoolTaskClassCount> class_counters_{};
};

} // namespace VoxelEngine

#endif
