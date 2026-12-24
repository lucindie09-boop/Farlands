#ifndef FARLANDS_VK_CONTEXT_DEVICE_HPP
#define FARLANDS_VK_CONTEXT_DEVICE_HPP

// -----------------------------------------------------------------------------
// The device half of the Vulkan context: the instance (with its validation
// layer), the window surface, the picked physical device, the logical device,
// its queues, the VMA allocator and the pipeline cache with its disk backing.
// Everything here is created once and lives as long as the window does;
// `Context::create` calls these in order and `Context::destroy` tears them down
// last, after the swapchain, scene and frame objects that borrow them are gone.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context_internal.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>

namespace vk1 {

class Window;

class ContextDevice {
public:
    ContextDevice() = default;

    // The create() sequence's device steps, in order: the instance around the
    // window's required extensions, the surface, the physical pick, the logical
    // device, the allocator and the pipeline cache.
    bool create_instance(const char* const* required, uint32_t required_count);
    bool create_surface(Window* window);
    bool pick_device();
    bool create_device();
    bool create_allocator();
    bool create_pipeline_cache();
    // Writes the cache back to its path when one was set, then destroys it.
    void destroy_pipeline_cache();
    // Everything this class owns, bottom-up: pipeline cache handled by its own
    // destroy first, then allocator, device, surface, messenger, instance. Only
    // safe once every user of them -- swapchain, scene, pools, frame objects --
    // is already destroyed.
    void destroy();

    // Whether the instance asks for the validation layer. On by default in a
    // debug build; `--novalidation` turns it off for a measurement. Set before
    // `create_instance`.
    void set_validation_enabled(bool enabled) { validation_enabled_ = enabled; }
    // Strict: sync validation plus ERROR-counted failures. Set before create.
    void set_validation_strict(bool strict) { validation_strict_ = strict; }
    [[nodiscard]] bool validation_strict() const { return validation_strict_; }
    // Strict asked for the layer and `create_instance` did not get a messenger:
    // `validation_layer_present()` must answer false so a CI leg does not read
    // the zero error count as a pass. Called by `Context::create`.
    void flag_validation_unavailable();
    // The pipeline cache's disk path; empty means in-memory only. Set before create.
    void set_pipeline_cache_path(const std::string& path) { pipeline_cache_path_ = path; }

    [[nodiscard]] VkInstance instance() const { return instance_; }
    [[nodiscard]] VkSurfaceKHR surface() const { return surface_; }
    [[nodiscard]] VkPhysicalDevice physical_device() const { return physical_device_; }
    [[nodiscard]] VkDevice device() const { return device_; }
    [[nodiscard]] VmaAllocator allocator() const { return allocator_; }
    [[nodiscard]] VkQueue queue() const { return queue_; }
    [[nodiscard]] VkQueue present_queue() const { return present_queue_; }
    [[nodiscard]] uint32_t graphics_family() const { return graphics_family_; }
    [[nodiscard]] uint32_t present_family() const { return present_family_; }
    [[nodiscard]] VkPipelineCache pipeline_cache() const { return pipeline_cache_; }
    [[nodiscard]] VkDebugUtilsMessengerEXT debug_messenger() const {
        return debug_messenger_;
    }
    [[nodiscard]] bool has_device() const { return device_ != VK_NULL_HANDLE; }
    // vkDeviceWaitIdle, for the rebuild paths that must not race a submission.
    void wait_idle() const;

    // "name (driver version)" of the chosen device, for the run record.
    [[nodiscard]] std::string device_description() const;
    // The chosen adapter's own name and vendor, as the F3 SPECS section prints them: the
    // standard Vulkan device properties, and the PCI vendor id's name (empty when unknown).
    [[nodiscard]] std::string device_name() const;
    [[nodiscard]] std::string device_vendor() const;
    // The device-local heaps' budget and this process's usage on them, in MiB,
    // from VK_EXT_memory_budget. False when the extension is absent or reports
    // no budget -- the stats line then says nothing rather than printing a zero.
    bool device_memory_budget_mb(double& used_mb, double& budget_mb) const;

private:
    bool create_debug_messenger();

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkQueue present_queue_ = VK_NULL_HANDLE;
    uint32_t graphics_family_ = ~0u;
    uint32_t present_family_ = ~0u;
    // The chosen device offered VK_EXT_memory_budget, so create_device enabled
    // it and the heap budget query answers real numbers.
    bool memory_budget_ = false;
    VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
    std::string pipeline_cache_path_;

    // Asked for, not guaranteed: a machine without the layer installed falls back
    // to an instance with no layers, and `create_instance` says so on stderr.
    // Off by default in a release build (`NDEBUG`, which is what `scons v1` compiles), because the
    // layer's cost lands in wall time there; `--validate-strict` turns it on regardless, and is
    // how a CI leg asks a release build to validate.
#ifdef NDEBUG
    bool validation_enabled_ = false;
#else
    bool validation_enabled_ = true;
#endif
    bool validation_strict_ = false;
};

} // namespace vk1

#endif // FARLANDS_VK_CONTEXT_DEVICE_HPP
