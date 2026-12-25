// The working-directory fix both entry points share: the game reads `data/` and its SPIR-V
// from the WORKING DIRECTORY, and a double-click starts the exe in its own folder (`bin/`),
// so the repository is one level up from there and every table lookup missed. This puts the
// working directory on the folder that holds `data/block_definitions.json`, found from the
// exe's own path, so Explorer and a shell agree.
//
// `bin/vulkan_v1` and `bin/v1_probes` both start here: a probe that reads the same tables has
// to find them from the same place the game does.

#pragma once

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
// `far` and `near` are 16-bit legacy macros the SDK still defines, and V1's own structs
// have members by those names (`engine/sleep_policy.hpp`). They go here so a TU that
// includes this header first does not poison the headers that follow it.
#ifdef far
#undef far
#endif
#ifdef near
#undef near
#endif
#endif

namespace vk1::detail {

[[nodiscard]] inline bool enter_game_directory() {
    std::error_code ec;
    const std::filesystem::path data_file = std::filesystem::path("data") /
                                            "block_definitions.json";
    if (std::filesystem::is_regular_file(data_file, ec)) {
        return true;
    }
    std::filesystem::path start = std::filesystem::current_path(ec);
    if (ec) {
        return false;
    }
#if defined(_WIN32)
    // The exe's own folder: `GetModuleFileNameA` is the one call that answers it with no
    // handle to the process, and the exe is where a double-click's working directory is.
    char module[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, module, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        start = std::filesystem::path(std::string(module, length)).parent_path();
    }
#endif
    for (int up = 0; up < 4; ++up) {
        if (std::filesystem::is_regular_file(start / data_file, ec)) {
            std::filesystem::current_path(start, ec);
            if (!ec) {
                std::printf("[v1] launch: working directory set to %s\n", start.string().c_str());
                std::fflush(stdout);
                return true;
            }
            return false;
        }
        if (!start.has_parent_path() || start.parent_path() == start) {
            break;
        }
        start = start.parent_path();
    }
    return false;
}

// A double-click's console closes with the process, so a start that cannot find the game says
// why and waits: a message nobody can read is not a message.
inline void hold_console_open() {
    std::fputs("Press Enter to close.\n", stdout);
    std::fflush(stdout);
    char line[8];
    // fgets is warn_unused_result; EOF (a piped stdin) means there is nothing
    // to wait for anyway.
    if (std::fgets(line, sizeof(line), stdin) == nullptr) return;
}

} // namespace vk1::detail
