#ifndef FARLANDS_VK_PLATFORM_HPP
#define FARLANDS_VK_PLATFORM_HPP

// V1's host: the `farlands::Platform` the core reads files and the clock through, with the
// one thing the std fallback cannot do -- say where `user://` and `res://` are.
//
// The save code asks for `user://chunks/world.meta` and its neighbours
// (src/world/chunk_world_persistence.cpp). Under Godot the engine resolves that prefix to
// the project's user directory; the std fallback hands the string to the filesystem, where
// `user:` is not a legal Windows name at all, so a save from the game and a save from V1
// would never be the same file. This class is that resolution and nothing else: every other
// call forwards to `StdPlatform`, so there is one implementation of "read a file" in the
// tree, not two.
//
// With it installed, the save format needs no second reader: a world the game wrote opens in
// V1 and the other way round, because the bytes are written by the same code to a path the
// same name means.

#include "core/platform.hpp"

#include <string>
#include <string_view>

namespace vk1::detail {

class VkPlatform final : public farlands::Platform {
public:
    // `user_dir` is where `user://` lands; `res_dir` is where `res://` does, which is the
    // tree's root because that is where `data/` and `assets/` live.
    VkPlatform(std::string user_dir, std::string res_dir);

    // The mapping on its own, for a caller that wants to print or create a path.
    [[nodiscard]] std::string resolve(std::string_view path) const;
    [[nodiscard]] const std::string& user_dir() const { return user_dir_; }

    [[nodiscard]] bool read_text(std::string_view path, std::string& out) override;
    [[nodiscard]] bool read_bytes(std::string_view path, std::vector<uint8_t>& out) override;
    [[nodiscard]] bool write_text(std::string_view path, std::string_view text) override;
    [[nodiscard]] bool write_bytes(std::string_view path, const void* data, size_t size) override;
    [[nodiscard]] bool atomic_write_text(std::string_view path, std::string_view text) override;
    [[nodiscard]] bool atomic_write_bytes(std::string_view path, const void* data,
                                          size_t size) override;
    [[nodiscard]] bool read_bytes_at(std::string_view path, uint64_t offset, size_t size,
                                     std::vector<uint8_t>& out) override;
    void freeze_file(std::string_view path) override;
    void thaw_file(std::string_view path) override;
    [[nodiscard]] bool remove_file(std::string_view path) override;
    [[nodiscard]] bool rename_file(std::string_view from, std::string_view to) override;
    [[nodiscard]] farlands::FileStat stat(std::string_view path) override;
    [[nodiscard]] bool create_directories(std::string_view path) override;
    [[nodiscard]] bool list_directory(std::string_view path,
                                      std::vector<std::string>& out) override;
    [[nodiscard]] bool remove_directory(std::string_view path) override;
    [[nodiscard]] int64_t wall_clock_unix() override;
    [[nodiscard]] double monotonic_seconds() override;
    [[nodiscard]] bool environment(std::string_view name, std::string& out) override;
    [[nodiscard]] std::vector<std::string> command_line_arguments() override;

    // The live one, after `install`; null before. The save code never needs it -- it calls
    // `active_platform()` -- but a caller that wants the user directory back does.
    [[nodiscard]] static VkPlatform* installed();

private:
    std::string user_dir_;
    std::string res_dir_;
    farlands::StdPlatform files_;
};

// Install one for the process, with `user_dir` as `user://`. Idempotent, so a second call
// (two worlds in one process) keeps the first mapping rather than swapping it mid-save.
// Returns the installed instance.
VkPlatform& install(const std::string& user_dir, const std::string& res_dir = ".");

// The CPU's marketing name, for the run header: a frame-time comparison across
// machines is meaningless without the hardware it was taken on. "unknown" when
// the platform will not say.
[[nodiscard]] std::string cpu_description();

} // namespace vk1::detail

#endif // FARLANDS_VK_PLATFORM_HPP
