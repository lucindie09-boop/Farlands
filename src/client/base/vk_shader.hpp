#ifndef FARLANDS_VK_SHADER_HPP
#define FARLANDS_VK_SHADER_HPP

// The one shader-module loader every Vulkan pass shares: read a compiled SPIR-V file
// and hand it to `vkCreateShaderModule`. It was `detail::load_shader` in
// makers/vk_skin_pass_internal.hpp until the render and ui-device files needed it too,
// and a static copy per file is what the tree already had five of.

#include <vulkan/vulkan.h>

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

inline VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "shader: cannot open %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size <= 0 || size % 4 != 0) {
        std::fclose(file);
        return VK_NULL_HANDLE;
    }
    std::vector<uint32_t> code(static_cast<size_t>(size) / sizeof(uint32_t));
    const size_t read = std::fread(code.data(), 1, static_cast<size_t>(size), file);
    std::fclose(file);
    if (read != static_cast<size_t>(size)) return VK_NULL_HANDLE;
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = static_cast<size_t>(size);
    info.pCode = code.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SHADER_HPP
