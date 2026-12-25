#include "src/client/platform/vk_platform.hpp"

#include <cstdio>
#include <utility>

#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#include <string.h>
#endif

#if !defined(_WIN32)
#include <fstream>
#include <string>
#endif

namespace vk1::detail {

namespace {

VkPlatform* g_installed = nullptr;

// The two prefixes the core writes down. `user://chunks` and `res://data/...` are both
// written with the slashes, so the bare prefix is what is stripped.
bool strip_prefix(std::string_view path, std::string_view prefix, std::string_view& rest) {
    if (path.size() < prefix.size() || path.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    rest = path.substr(prefix.size());
    return true;
}

std::string join(std::string_view dir, std::string_view rest) {
    std::string out(dir);
    if (!out.empty() && out.back() != '/' && out.back() != '\\') {
        out.push_back('/');
    }
    out.append(rest);
    return out;
}

} // namespace

VkPlatform::VkPlatform(std::string user_dir, std::string res_dir)
    : user_dir_(std::move(user_dir)), res_dir_(std::move(res_dir)) {}

std::string VkPlatform::resolve(std::string_view path) const {
    // A save path can arrive already resolved when a caller keeps what it was given; the
    // prefixes are absolute by construction, so a second pass changes nothing.
    std::string_view rest;
    if (strip_prefix(path, "user://", rest)) {
        return join(user_dir_, rest);
    }
    if (strip_prefix(path, "res://", rest)) {
        return join(res_dir_, rest);
    }
    return std::string(path);
}

bool VkPlatform::read_text(std::string_view path, std::string& out) {
    return files_.read_text(resolve(path), out);
}

bool VkPlatform::read_bytes(std::string_view path, std::vector<uint8_t>& out) {
    return files_.read_bytes(resolve(path), out);
}

bool VkPlatform::write_text(std::string_view path, std::string_view text) {
    return files_.write_text(resolve(path), text);
}

bool VkPlatform::write_bytes(std::string_view path, const void* data, size_t size) {
    return files_.write_bytes(resolve(path), data, size);
}

bool VkPlatform::atomic_write_text(std::string_view path, std::string_view text) {
    return files_.atomic_write_text(resolve(path), text);
}

bool VkPlatform::atomic_write_bytes(std::string_view path, const void* data, size_t size) {
    return files_.atomic_write_bytes(resolve(path), data, size);
}

bool VkPlatform::read_bytes_at(std::string_view path, uint64_t offset, size_t size,
                               std::vector<uint8_t>& out) {
    return files_.read_bytes_at(resolve(path), offset, size, out);
}

void VkPlatform::freeze_file(std::string_view path) { files_.freeze_file(resolve(path)); }

void VkPlatform::thaw_file(std::string_view path) { files_.thaw_file(resolve(path)); }

bool VkPlatform::remove_file(std::string_view path) {
    return files_.remove_file(resolve(path));
}

bool VkPlatform::rename_file(std::string_view from, std::string_view to) {
    return files_.rename_file(resolve(from), resolve(to));
}

farlands::FileStat VkPlatform::stat(std::string_view path) { return files_.stat(resolve(path)); }

bool VkPlatform::create_directories(std::string_view path) {
    return files_.create_directories(resolve(path));
}

bool VkPlatform::list_directory(std::string_view path, std::vector<std::string>& out) {
    return files_.list_directory(resolve(path), out);
}

bool VkPlatform::remove_directory(std::string_view path) {
    return files_.remove_directory(resolve(path));
}

int64_t VkPlatform::wall_clock_unix() { return files_.wall_clock_unix(); }

double VkPlatform::monotonic_seconds() { return files_.monotonic_seconds(); }

bool VkPlatform::environment(std::string_view name, std::string& out) {
    return files_.environment(name, out);
}

std::vector<std::string> VkPlatform::command_line_arguments() {
    return files_.command_line_arguments();
}

VkPlatform* VkPlatform::installed() { return g_installed; }

VkPlatform& install(const std::string& user_dir, const std::string& res_dir) {
    if (g_installed == nullptr) {
        // A static instance rather than a heap one: the platform is read from a late-started
        // worker during a flush, and a heap object a static destructor freed under it would
        // be the teardown fault this file is trying to avoid.
        static VkPlatform platform(user_dir, res_dir);
        g_installed = &platform;
        farlands::install_platform(&platform);
        // Made here rather than by the caller: the save code assumes the directory exists
        // (the game's engine creates `user://` before anything writes into it).
        (void)platform.create_directories("user://chunks");
        std::printf("[v1] platform: user:// -> %s, res:// -> %s\n", platform.user_dir().c_str(),
                    res_dir.c_str());
    }
    return *g_installed;
}

std::string cpu_description() {
#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86))
    // The CPUID brand string is the marketing name Task Manager shows, read
    // without a registry call (which would need advapi32 in the link).
    int regs[4]{};
    __cpuid(regs, 0x80000000);
    if (static_cast<unsigned>(regs[0]) < 0x80000004u) {
        return "unknown";
    }
    char brand[49]{};
    for (int leaf = 0; leaf < 3; ++leaf) {
        __cpuid(regs, 0x80000002 + leaf);
        std::memcpy(brand + static_cast<size_t>(leaf) * 16u, regs, 16);
    }
    brand[48] = '\0';
    std::string out(brand);
    const size_t first = out.find_first_not_of(" \t");
    const size_t last = out.find_last_not_of(" \t");
    return first == std::string::npos ? "unknown" : out.substr(first, last - first + 1);
#else
    std::ifstream cpuinfo("/proc/cpuinfo");
    while (true) {
        std::string line;
        if (!std::getline(cpuinfo, line)) break;
        const std::string prefix = "model name";
        if (line.compare(0, prefix.size(), prefix) == 0) {
            const size_t colon = line.find(':');
            if (colon != std::string::npos) {
                std::string name = line.substr(colon + 1);
                const size_t first = name.find_first_not_of(" \t");
                const size_t last = name.find_last_not_of(" \t");
                return first == std::string::npos ? "unknown" : name.substr(first, last - first + 1);
            }
        }
    }
    return "unknown";
#endif
}

} // namespace vk1::detail
