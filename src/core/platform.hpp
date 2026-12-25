#pragma once

// What the core needs from the host: files, directories, time and the process.
//
// The core reaches for FileAccess / DirAccess / OS / Engine today, which is what
// keeps `src/core` out of the engine-free gate. This is the seam that replaces
// them, in the same shape as base_types.hpp's LogSink: an interface, an install
// point, and a default implementation that needs no engine at all so the test
// binary and the fuzz harnesses work with nothing installed.
//
// Paths are plain strings in the host's own spelling -- the std implementation
// takes OS paths, the Godot one also understands res:// and user://, and a core
// file passes whatever it was given rather than knowing which is which.
//
// Header-only by necessity: the test binary links a fixed source list (CMakeLists.txt
// is not this package's to edit), so the std implementation is `inline` here. The
// Godot implementation lives in src/godot_bindings/platform_godot.cpp and is
// installed from the bindings, exactly like install_godot_log_sink().

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace farlands {

struct FileStat {
    bool exists = false;
    bool is_dir = false;
    uint64_t size = 0;
    int64_t mtime_unix = 0;  // seconds since the epoch, 0 when unknown
};

class Platform {
public:
    virtual ~Platform() = default;

    // --- files -------------------------------------------------------------
    [[nodiscard]] virtual bool read_text(std::string_view path, std::string& out) = 0;
    [[nodiscard]] virtual bool read_bytes(std::string_view path, std::vector<uint8_t>& out) = 0;
    [[nodiscard]] virtual bool write_text(std::string_view path, std::string_view text) = 0;
    [[nodiscard]] virtual bool write_bytes(std::string_view path, const void* data, size_t size) = 0;

    // A write that is either fully there or not there at all: the bytes go to a
    // sibling temp file, are flushed to disk, and are renamed over the target. A
    // crash mid-write leaves the old file intact, which is the property the save
    // format relies on.
    [[nodiscard]] virtual bool atomic_write_text(std::string_view path,
                                                 std::string_view text) = 0;
    [[nodiscard]] virtual bool atomic_write_bytes(std::string_view path, const void* data,
                                                  size_t size) = 0;

    // The two halves of an atomic write, split so a caller can rotate a backup
    // between them: stage the bytes in `<path>.tmp` with a flush, then rename
    // the temp over `path` and persist the directory entry. The defaults are an
    // unflushed write and a plain rename; StdPlatform overrides both.
    [[nodiscard]] virtual bool stage_atomic_write(std::string_view path, const void* data,
                                                  size_t size) {
        return write_bytes(std::string(path) + ".tmp", data, size);
    }
    [[nodiscard]] virtual bool commit_staged_write(std::string_view path) {
        return rename_file(std::string(path) + ".tmp", path);
    }

    // A random-access read: the terrain cache serves one chunk out of a
    // multi-megabyte pack, so it must not reload the file to reach an offset. The
    // default reads the whole file and slices it -- correct and O(file), which is
    // why both implementations below override it with a seek.
    [[nodiscard]] virtual bool read_bytes_at(std::string_view path, uint64_t offset, size_t size,
                                             std::vector<uint8_t>& out) {
        std::vector<uint8_t> whole;
        if (!read_bytes(path, whole)) return false;
        if (offset > whole.size() || size > whole.size() - offset) return false;
        out.assign(whole.begin() + static_cast<std::ptrdiff_t>(offset),
                   whole.begin() + static_cast<std::ptrdiff_t>(offset + size));
        return true;
    }

    // A file replaced in place must not stay readable through whatever handle an
    // implementation is holding open: the terrain cache closes a pack before it
    // renames over it, and after a successful replace the old payload's offsets
    // must not resolve. `freeze_file` drops the handle and refuses reads until
    // `thaw_file` reopens it; an implementation that holds nothing (and so keeps
    // the old file alive by descriptor) leaves both at their defaults.
    virtual void freeze_file(std::string_view /*path*/) {}
    virtual void thaw_file(std::string_view /*path*/) {}

    [[nodiscard]] virtual bool remove_file(std::string_view path) = 0;
    [[nodiscard]] virtual bool rename_file(std::string_view from, std::string_view to) = 0;
    [[nodiscard]] virtual FileStat stat(std::string_view path) = 0;

    // --- directories -------------------------------------------------------
    [[nodiscard]] virtual bool create_directories(std::string_view path) = 0;
    // Sorted, so a caller that hashes or diffs a listing is not at the mercy of
    // the filesystem's own order.
    [[nodiscard]] virtual bool list_directory(std::string_view path,
                                              std::vector<std::string>& out) = 0;
    [[nodiscard]] virtual bool remove_directory(std::string_view path) = 0;

    // --- time --------------------------------------------------------------
    [[nodiscard]] virtual int64_t wall_clock_unix() = 0;
    // Never goes backwards; the benchmark's own totals are differences of these.
    [[nodiscard]] virtual double monotonic_seconds() = 0;

    // --- process -----------------------------------------------------------
    [[nodiscard]] virtual bool environment(std::string_view name, std::string& out) = 0;
    [[nodiscard]] virtual std::vector<std::string> command_line_arguments() = 0;
};

// The std implementation: OS paths only, no engine, and every call is allowed to
// fail (a missing file is a false, not a crash).
class StdPlatform : public Platform {
public:
    [[nodiscard]] bool read_text(std::string_view path, std::string& out) override {
        std::ifstream in(std::string(path), std::ios::binary);
        if (!in) return false;
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return true;
    }

    [[nodiscard]] bool read_bytes(std::string_view path, std::vector<uint8_t>& out) override {
        std::ifstream in(std::string(path), std::ios::binary);
        if (!in) return false;
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return true;
    }

    [[nodiscard]] bool write_text(std::string_view path, std::string_view text) override {
        std::ofstream out(std::string(path), std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        return out.good();
    }

    [[nodiscard]] bool write_bytes(std::string_view path, const void* data,
                                   size_t size) override {
        std::ofstream out(std::string(path), std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        return out.good();
    }

    [[nodiscard]] bool stage_atomic_write(std::string_view path, const void* data,
                                          size_t size) override {
        return write_bytes_synced(std::string(path) + ".tmp", data, size);
    }

    [[nodiscard]] bool commit_staged_write(std::string_view path) override {
        const std::string target(path);
        const std::string temp = target + ".tmp";
        std::error_code ec;
        std::filesystem::rename(temp, target, ec);
        if (ec) return false;
#if !defined(_WIN32)
        // Persist the rename itself: a power cut after this call can otherwise
        // leave the old directory entry (or no entry) even though the bytes were
        // flushed before the rename.
        if (!sync_parent_directory(target)) return false;
#endif
        return true;
    }

    [[nodiscard]] bool atomic_write_bytes(std::string_view path, const void* data,
                                          size_t size) override {
        const std::string temp = std::string(path) + ".tmp";
        if (!stage_atomic_write(path, data, size)) {
            std::error_code ec;
            std::filesystem::remove(temp, ec);
            return false;
        }
        if (!commit_staged_write(path)) {
            std::error_code ec;
            std::filesystem::remove(temp, ec);
            return false;
        }
        return true;
    }

    [[nodiscard]] bool atomic_write_text(std::string_view path,
                                         std::string_view text) override {
        return atomic_write_bytes(path, text.data(), text.size());
    }

    [[nodiscard]] bool read_bytes_at(std::string_view path, uint64_t offset, size_t size,
                                     std::vector<uint8_t>& out) override {
        std::ifstream in(std::string(path), std::ios::binary);
        if (!in) return false;
        in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        if (!in) return false;
        out.resize(size);
        if (size == 0) return true;
        in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size));
        return static_cast<size_t>(in.gcount()) == size;
    }

    [[nodiscard]] bool remove_file(std::string_view path) override {
        std::error_code ec;
        return std::filesystem::remove(std::string(path), ec) && !ec;
    }

    [[nodiscard]] bool rename_file(std::string_view from, std::string_view to) override {
        std::error_code ec;
        std::filesystem::rename(std::string(from), std::string(to), ec);
        return !ec;
    }

    [[nodiscard]] FileStat stat(std::string_view path) override {
        FileStat out;
        std::error_code ec;
        const std::filesystem::path p{std::string(path)};
        out.exists = std::filesystem::exists(p, ec) && !ec;
        if (!out.exists) return out;
        out.is_dir = std::filesystem::is_directory(p, ec) && !ec;
        if (!out.is_dir) out.size = static_cast<uint64_t>(std::filesystem::file_size(p, ec));
        const auto mtime = std::filesystem::last_write_time(p, ec);
        if (!ec) {
            // file_clock's origin is unspecified, so the mtime is reported as a
            // difference from now rather than pretending it is a unix stamp.
            const auto now = std::filesystem::file_time_type::clock::now();
            const auto age = std::chrono::duration_cast<std::chrono::seconds>(now - mtime);
            out.mtime_unix = wall_clock_unix() - static_cast<int64_t>(age.count());
        }
        return out;
    }

    [[nodiscard]] bool create_directories(std::string_view path) override {
        std::error_code ec;
        std::filesystem::create_directories(std::string(path), ec);
        return !ec;
    }

    [[nodiscard]] bool list_directory(std::string_view path,
                                      std::vector<std::string>& out) override {
        std::error_code ec;
        const std::filesystem::path dir{std::string(path)};
        if (!std::filesystem::is_directory(dir, ec) || ec) return false;
        out.clear();
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            out.push_back(entry.path().filename().string());
        }
        if (ec) return false;
        std::sort(out.begin(), out.end());
        return true;
    }

    [[nodiscard]] bool remove_directory(std::string_view path) override {
        std::error_code ec;
        std::filesystem::remove_all(std::string(path), ec);
        return !ec;
    }

    [[nodiscard]] int64_t wall_clock_unix() override {
        return std::chrono::duration_cast<std::chrono::seconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    }

    [[nodiscard]] double monotonic_seconds() override {
        // epoch() must be read BEFORE now(): on its first call it initializes
        // `start` to a fresh now(), so evaluating now() first would subtract a
        // start that is a few hundred nanoseconds in the future -- a small
        // negative on clocks fine-grained enough to see the gap (Linux, not
        // Windows' ~0.5 ms tick).
        const auto& start = epoch();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
            .count();
    }

    [[nodiscard]] bool environment(std::string_view name, std::string& out) override {
        const std::string key(name);
#if defined(_MSC_VER)
        char* value = nullptr;
        size_t length = 0;
        if (_dupenv_s(&value, &length, key.c_str()) != 0 || value == nullptr) return false;
        out.assign(value);
        std::free(value);
        return true;
#else
        // The process environment cannot change under a running program, so the
        // mt-unsafe read is safe here exactly as the startup getenvs elsewhere are.
        // NOLINTNEXTLINE(concurrency-mt-unsafe) - env is fixed at process start
        const char* value = std::getenv(key.c_str());
        if (value == nullptr) return false;
        out.assign(value);
        return true;
#endif
    }

    [[nodiscard]] std::vector<std::string> command_line_arguments() override {
        return arguments;
    }

    // Set by the host before install_platform() if the program cares about argv;
    // the test binary leaves it empty.
    std::vector<std::string> arguments;

private:
    // Ask the filesystem to persist a rename in the target's parent directory.
    // macOS and Linux both need the directory's own fsync for the entry to
    // survive a power cut; a failure is reported rather than hidden.
#if !defined(_WIN32)
    [[nodiscard]] static bool sync_parent_directory(const std::string& target) {
        std::error_code ec;
        const std::filesystem::path parent = std::filesystem::path(target).parent_path(ec);
        const std::string dir = parent.empty() ? std::string(".") : parent.string();
        int flags = O_RDONLY;
#ifdef O_DIRECTORY
        flags |= O_DIRECTORY;
#endif
        const int fd = ::open(dir.c_str(), flags);
        if (fd < 0) return false;
        const bool ok = ::fsync(fd) == 0;
        (void)::close(fd);
        return ok;
    }
#endif

    // Temp-file writer for atomic writes: close success is not enough after a
    // power loss, so the OS is asked to flush the bytes before the rename.
    [[nodiscard]] static bool write_bytes_synced(const std::string& path, const void* data,
                                                 size_t size) {
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (file == nullptr) return false;
        bool ok = size == 0 || std::fwrite(data, 1, size, file) == size;
        if (ok && std::fflush(file) != 0) ok = false;
#if defined(_WIN32)
        if (ok && _commit(_fileno(file)) != 0) ok = false;
#else
        if (ok && ::fsync(::fileno(file)) != 0) ok = false;
#endif
        if (std::fclose(file) != 0) ok = false;
        return ok;
    }

    static const std::chrono::steady_clock::time_point& epoch() {
        static const std::chrono::steady_clock::time_point start =
            std::chrono::steady_clock::now();
        return start;
    }
};

// Write `data` to `path` through the atomic writer, optionally keeping the old
// primary as `<path>.bak`. The new bytes are staged and flushed FIRST: a full
// disk fails there, with the primary and the backup still as they were. The
// temp file is removed on every failure path.
[[nodiscard]] inline bool save_atomic_with_backup(Platform& platform, std::string_view path,
                                                  const void* data, size_t size,
                                                  bool keep_backup) {
    const std::string target(path);
    const std::string temp = target + ".tmp";
    if (!platform.stage_atomic_write(target, data, size)) {
        (void)platform.remove_file(temp);
        return false;
    }
    if (keep_backup && platform.stat(target).exists) {
        const std::string backup = target + ".bak";
        if (platform.stat(backup).exists && !platform.remove_file(backup)) {
            (void)platform.remove_file(temp);
            return false;
        }
        if (!platform.rename_file(target, backup)) {
            (void)platform.remove_file(temp);
            return false;
        }
    }
    if (!platform.commit_staged_write(target)) {
        (void)platform.remove_file(temp);
        return false;
    }
    return true;
}

// Never null, and the std implementation until a host says otherwise -- the same
// contract as the log sink, so core code can read a file without knowing whether
// it is running in Godot, in the test binary or in a fuzz harness.
inline Platform*& platform_slot() {
    static Platform* installed = nullptr;
    if (installed == nullptr) {
        static StdPlatform fallback;
        installed = &fallback;
    }
    return installed;
}

inline void install_platform(Platform* platform) {
    platform_slot() = platform != nullptr ? platform : []() -> Platform* {
        static StdPlatform fallback;
        return &fallback;
    }();
}

[[nodiscard]] inline Platform& active_platform() { return *platform_slot(); }

} // namespace farlands
