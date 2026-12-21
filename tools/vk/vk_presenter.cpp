#include "tools/vk/vk_presenter.hpp"

namespace vk1 {

void Presenter::start(VkQueue queue) {
    queue_ = queue;
    thread_ = std::thread(&Presenter::run, this);
}

void Presenter::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    work_cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
}

void Presenter::post(VkSwapchainKHR swapchain, VkSemaphore wait, uint32_t image_index) {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_cv_.wait(lock,
                  [&] { return stop_ || pending_.size() + in_flight_ < kMaxPending; });
    if (stop_) {
        return;
    }
    pending_.push_back({swapchain, wait, image_index});
    // Only signal a worker that is actually asleep: one still inside
    // vkQueuePresentKHR picks the request up on its next loop around, and a
    // notify into the void is the syscall this saves.
    if (waiting_) {
        work_cv_.notify_one();
    }
    lock.unlock();
}

void Presenter::flush() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_cv_.wait(lock, [&] { return pending_.empty() && in_flight_ == 0; });
}

bool Presenter::poll_result(VkResult& result) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!has_result_) {
        return false;
    }
    result = result_;
    has_result_ = false;
    return true;
}

void Presenter::run() {
    for (;;) {
        Request request;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            waiting_ = true;
            work_cv_.wait(lock, [&] { return stop_ || !pending_.empty(); });
            waiting_ = false;
            if (stop_) {
                return;
            }
            request = pending_.front();
            pending_.pop_front();
            ++in_flight_;
        }
        VkResult result;
        {
            std::lock_guard<std::mutex> call(call_mutex);
            VkPresentInfoKHR present{};
            present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            present.waitSemaphoreCount = 1;
            present.pWaitSemaphores = &request.wait;
            present.swapchainCount = 1;
            present.pSwapchains = &request.swapchain;
            present.pImageIndices = &request.image_index;
            result = vkQueuePresentKHR(queue_, &present);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            --in_flight_;
            result_ = result;
            has_result_ = true;
            idle_cv_.notify_all();
        }
    }
}

} // namespace vk1
