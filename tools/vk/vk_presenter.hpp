#ifndef FARLANDS_VK_PRESENTER_HPP
#define FARLANDS_VK_PRESENTER_HPP

// -----------------------------------------------------------------------------
// vkQueuePresentKHR costs ~0.2 ms inside the driver on this workload (run 264's
// nsys capture), a fixed tax on every frame. This moves the call onto its own
// thread: the frame loop posts a request after its submit and picks the
// VkResult up a frame later. `call_mutex` serializes the present call against
// the queue calls and the swapchain/device teardown that must not overlap it --
// on a device whose graphics and present families are the same, queue_ and
// present_queue_ are one VkQueue, so submits take it too.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <thread>

namespace vk1 {

class Presenter {
public:
    Presenter() = default;
    ~Presenter() { stop(); }
    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;

    void start(VkQueue queue);
    // Joins the thread. Requests still queued are dropped uncalled: callers stop
    // only on the teardown path, where presenting is already finished.
    void stop();
    // Queue one present. Blocks only when `kMaxPending` requests are already
    // waiting or in flight -- the backpressure that keeps per-slot semaphores
    // from being lapped by a stalled presenter.
    void post(VkSwapchainKHR swapchain, VkSemaphore wait, uint32_t image_index);
    // Wait until every posted request has been called and none is in flight.
    // Afterwards the caller owns the queues and swapchains the requests named.
    void flush();
    // The newest finished call's result, or false when none has completed since
    // the last poll.
    bool poll_result(VkResult& result);

    // Held around every present call; take it around queue calls that share the
    // queue and around swapchain teardown.
    std::mutex call_mutex;

private:
    struct Request {
        VkSwapchainKHR swapchain;
        VkSemaphore wait;
        uint32_t image_index;
    };
    void run();

    VkQueue queue_ = VK_NULL_HANDLE;
    // Guarded by mutex_: the worker is asleep on work_cv_. post() skips the
    // notify when it is not, which at frame rate is most of the time.
    bool waiting_ = false;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable work_cv_;
    std::condition_variable idle_cv_;
    std::deque<Request> pending_;
    uint32_t in_flight_ = 0;
    VkResult result_ = VK_SUCCESS;
    bool has_result_ = false;
    bool stop_ = false;
    static constexpr size_t kMaxPending = 8;
};

} // namespace vk1

#endif
