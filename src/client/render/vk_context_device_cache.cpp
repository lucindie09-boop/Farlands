// -----------------------------------------------------------------------------
// The pipeline cache's disk backing, split from vk_context_device.cpp at the
// file-size cap: create loads any saved blob (a cache from another driver, or
// one truncated by a crash, is ignored rather than fatal), destroy writes the
// cache back and then destroys it. A cache is an optimization, never a reason
// to lose the window.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_context_device.hpp"

#include "core/platform.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {

// A cache is an optimization, never a reason to lose the window: if the driver will not
// make one, every pipeline still builds uncached through VK_NULL_HANDLE.
bool ContextDevice::create_pipeline_cache() {
    std::vector<uint8_t> initial;
    size_t loaded = 0;
    if (!pipeline_cache_path_.empty()
        && farlands::active_platform().read_bytes(pipeline_cache_path_, initial)) {
        loaded = initial.size();
    }
    VkPipelineCacheCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    if (loaded > 0) {
        info.initialDataSize = loaded;
        info.pInitialData = initial.data();
    }
    VkResult result = vkCreatePipelineCache(device_, &info, nullptr, &pipeline_cache_);
    if (result != VK_SUCCESS && loaded > 0) {
        // A cache from another driver, or one truncated by a crash, is ignored: start empty
        // rather than refuse to build pipelines for the rest of the run.
        info.initialDataSize = 0;
        info.pInitialData = nullptr;
        loaded = 0;
        result = vkCreatePipelineCache(device_, &info, nullptr, &pipeline_cache_);
    }
    if (result != VK_SUCCESS) {
        pipeline_cache_ = VK_NULL_HANDLE;
        std::fprintf(stderr, "vulkan_v1: vkCreatePipelineCache failed (%d); pipelines run "
                             "uncached\n",
                     static_cast<int>(result));
        return true;
    }
    if (!pipeline_cache_path_.empty()) {
        std::printf("[v1] pipeline cache: %zu bytes loaded from %s\n", loaded,
                    pipeline_cache_path_.c_str());
        std::fflush(stdout);
    }
    return true;
}

void ContextDevice::destroy_pipeline_cache() {
    if (device_ == VK_NULL_HANDLE || pipeline_cache_ == VK_NULL_HANDLE) {
        pipeline_cache_ = VK_NULL_HANDLE;
        return;
    }
    if (!pipeline_cache_path_.empty()) {
        size_t size = 0;
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, nullptr) == VK_SUCCESS
            && size > 0) {
            std::vector<uint8_t> data(size);
            if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, data.data()) == VK_SUCCESS
                && size > 0) {
                data.resize(size);
                const size_t slash = pipeline_cache_path_.find_last_of("/\\");
                if (slash != std::string::npos) {
                    (void)farlands::active_platform().create_directories(
                        pipeline_cache_path_.substr(0, slash));
                }
                const std::string temp = pipeline_cache_path_ + ".tmp";
                if (farlands::active_platform().write_bytes(temp, data.data(), data.size())
                    && farlands::active_platform().rename_file(temp, pipeline_cache_path_)) {
                    std::printf("[v1] pipeline cache: wrote %zu bytes to %s\n", data.size(),
                                pipeline_cache_path_.c_str());
                    std::fflush(stdout);
                } else {
                    (void)farlands::active_platform().remove_file(temp);
                    std::fprintf(stderr, "vulkan_v1: could not write the pipeline cache to %s\n",
                                 pipeline_cache_path_.c_str());
                }
            }
        }
    }
    vkDestroyPipelineCache(device_, pipeline_cache_, nullptr);
    pipeline_cache_ = VK_NULL_HANDLE;
}

} // namespace vk1
