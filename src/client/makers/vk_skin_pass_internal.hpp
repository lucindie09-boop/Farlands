#ifndef FARLANDS_VK_SKIN_PASS_INTERNAL_HPP
#define FARLANDS_VK_SKIN_PASS_INTERNAL_HPP

// The two pieces the skin pass's two translation units share: loading a compiled shader and
// fitting a skin image into an atlas layer. Both were `static` in vk_skin_pass.cpp until the
// instanced pipeline and the mesh upload moved to vk_skin_pass_instanced.cpp at the line cap.

#include "core/skin_manager.hpp"

#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

inline VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "skin pass: cannot open %s\n", path.c_str());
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

// One skin image as a 64x64 RGBA layer: nearest, as the rest of the body art is.
inline void fit_skin(const farlands::skin::Image& image, std::vector<uint8_t>& out) {
    constexpr size_t kSide = 64;
    out.assign(kSide * kSide * 4u, 0);
    if (image.empty()) return;
    for (size_t y = 0; y < kSide; ++y) {
        const size_t sy = y * static_cast<size_t>(image.height) / kSide;
        for (size_t x = 0; x < kSide; ++x) {
            const size_t sx = x * static_cast<size_t>(image.width) / kSide;
            const size_t from = (sy * static_cast<size_t>(image.width) + sx) * 4u;
            const size_t to = (y * kSide + x) * 4u;
            std::memcpy(out.data() + to, image.pixels.data() + from, 4u);
        }
    }
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SKIN_PASS_INTERNAL_HPP
