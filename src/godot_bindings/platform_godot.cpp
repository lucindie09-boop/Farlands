#include "core/platform.hpp"

#include "godot_bindings/platform_godot.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

using namespace godot;  // the file is engine-facing; Ref/String/DirAccess are unqualified

namespace VoxelEngine {
namespace {

using godot::DirAccess;
using godot::FileAccess;
using godot::OS;
using godot::PackedByteArray;
using godot::ProjectSettings;
using godot::String;
using godot::Time;

// One open handle per file, shared by every worker and guarded by that file's own
// mutex. FileAccess's seek position is per instance, so the lock is what makes a
// shared handle safe; keeping the handle is what keeps the terrain cache's fill from
// opening (and cold-seeking) the same pack for every chunk it reads. Function-local
// static, never namespace scope: these are godot-cpp types, and constructing one
// before gdextension_init crashes the DLL load.
struct OpenFile {
    Ref<FileAccess> file;
    std::mutex mutex;
};

struct OpenFiles {
    std::mutex mutex;
    std::unordered_map<std::string, std::unique_ptr<OpenFile>> files;
    // Paths whose handle was dropped for a replace and which must not be served
    // from the old bytes until the replace reports what happened.
    std::unordered_set<std::string> frozen;
};

OpenFiles& open_files() {
    static OpenFiles state;
    return state;
}

// Everything here goes through the engine, not the OS, because a res:// path
// inside a .pck does not exist on disk: FileAccess is the only reader that can
// open it. The cost is that this implementation is engine-only, which is exactly
// why it lives in the bindings and not in the core.
class GodotPlatform final : public farlands::Platform {
public:
    [[nodiscard]] bool read_text(std::string_view path, std::string& out) override {
        if (!FileAccess::file_exists(godot_string(path))) return false;
        const String text = FileAccess::get_file_as_string(godot_string(path));
        out.assign(text.utf8().get_data(), static_cast<size_t>(text.length()));
        return true;
    }

    [[nodiscard]] bool read_bytes(std::string_view path,
                                  std::vector<uint8_t>& out) override {
        Ref<FileAccess> file = FileAccess::open(godot_string(path), FileAccess::READ);
        if (file.is_null()) return false;
        const PackedByteArray bytes = file->get_buffer(file->get_length());
        out.assign(bytes.ptr(), bytes.ptr() + bytes.size());
        return true;
    }

    // A seek on a shared handle: the lock covers both the seek and the read, because
    // a second thread sharing this handle would otherwise move the position between
    // them.
    [[nodiscard]] bool read_bytes_at(std::string_view path, uint64_t offset, size_t size,
                                     std::vector<uint8_t>& out) override {
        const std::string key(path);
        OpenFile* open = nullptr;
        {
            OpenFiles& state = open_files();
            const std::lock_guard<std::mutex> lock(state.mutex);
            if (state.frozen.count(key) != 0) return false;
            std::unique_ptr<OpenFile>& slot = state.files[key];
            if (!slot) slot = std::make_unique<OpenFile>();
            open = slot.get();
            if (open->file.is_null()) {
                open->file = FileAccess::open(godot_string(path), FileAccess::READ);
            }
            if (open->file.is_null()) return false;
        }

        const std::lock_guard<std::mutex> lock(open->mutex);
        if (open->file.is_null()) return false;
        open->file->seek(static_cast<int64_t>(offset));
        out.resize(size);
        if (size == 0) return true;
        return open->file->get_buffer(out.data(), static_cast<int64_t>(size)) == size;
    }

    // Closes whatever is held for this path and refuses to serve it until thaw_file.
    // Windows will not rename over a file another handle has open, so a pack replace
    // needs this first, and after a successful replace the reader's in-RAM offsets
    // describe bytes that are no longer there.
    void freeze_file(std::string_view path) override {
        const std::string key(path);
        OpenFiles& state = open_files();
        const std::lock_guard<std::mutex> lock(state.mutex);
        state.frozen.insert(key);
        const auto found = state.files.find(key);
        if (found == state.files.end()) return;
        OpenFile& open = *found->second;
        const std::lock_guard<std::mutex> file_lock(open.mutex);
        if (open.file.is_valid()) {
            open.file->close();
            // Drop the Ref too: close() leaves it valid, and read_bytes_at uses
            // is_null() to decide whether the handle has to be reopened.
            open.file = Ref<FileAccess>();
        }
    }

    void thaw_file(std::string_view path) override {
        const std::string key(path);
        OpenFiles& state = open_files();
        const std::lock_guard<std::mutex> lock(state.mutex);
        state.frozen.erase(key);
        const auto found = state.files.find(key);
        if (found == state.files.end()) return;
        OpenFile& open = *found->second;
        const std::lock_guard<std::mutex> file_lock(open.mutex);
        if (open.file.is_null()) {
            open.file = FileAccess::open(godot_string(path), FileAccess::READ);
        }
    }

    [[nodiscard]] bool write_text(std::string_view path, std::string_view text) override {
        Ref<FileAccess> file = FileAccess::open(godot_string(path), FileAccess::WRITE);
        if (file.is_null()) return false;
        file->store_buffer(reinterpret_cast<const uint8_t*>(text.data()),
                           static_cast<int64_t>(text.size()));
        return true;
    }

    [[nodiscard]] bool write_bytes(std::string_view path, const void* data,
                                   size_t size) override {
        Ref<FileAccess> file = FileAccess::open(godot_string(path), FileAccess::WRITE);
        if (file.is_null()) return false;
        file->store_buffer(static_cast<const uint8_t*>(data), static_cast<int64_t>(size));
        return true;
    }

    // No atomic rename exists through FileAccess, but the engine's own access is
    // the only one that can write user://, so the temp-then-rename is done with it
    // and the temp file is removed on failure.
    [[nodiscard]] bool atomic_write_text(std::string_view path,
                                         std::string_view text) override {
        const std::string target(path);
        const std::string temp = target + ".tmp";
        if (!write_text(temp, text)) return false;
        if (!rename_file(temp, target)) {
            DirAccess::remove_absolute(godot_string(temp));
            return false;
        }
        return true;
    }

    [[nodiscard]] bool remove_file(std::string_view path) override {
        return DirAccess::remove_absolute(godot_string(path)) == godot::Error::OK;
    }

    [[nodiscard]] bool rename_file(std::string_view from, std::string_view to) override {
        return DirAccess::rename_absolute(godot_string(from), godot_string(to)) ==
               godot::Error::OK;
    }

    [[nodiscard]] farlands::FileStat stat(std::string_view path) override {
        farlands::FileStat out;
        out.is_dir = DirAccess::dir_exists_absolute(godot_string(path));
        Ref<FileAccess> file = FileAccess::open(godot_string(path), FileAccess::READ);
        out.exists = out.is_dir || file.is_valid();
        if (file.is_valid()) {
            out.size = static_cast<uint64_t>(file->get_length());
            // The one mtime FileAccess does expose, as a unix second count. The
            // terrain cache's least-recently-used sweep is the caller: without it
            // every cache directory sorted equal and the sweep picked arbitrarily.
            out.mtime_unix = static_cast<int64_t>(FileAccess::get_modified_time(godot_string(path)));
        }
        return out;
    }

    [[nodiscard]] bool create_directories(std::string_view path) override {
        return DirAccess::make_dir_recursive_absolute(godot_string(path)) ==
               godot::Error::OK;
    }

    [[nodiscard]] bool list_directory(std::string_view path,
                                      std::vector<std::string>& out) override {
        Ref<DirAccess> dir = DirAccess::open(godot_string(path));
        if (dir.is_null()) return false;
        out.clear();
        dir->list_dir_begin();
        String name = dir->get_next();
        while (!name.is_empty()) {
            if (name != "." && name != "..") out.push_back(name.utf8().get_data());
            name = dir->get_next();
        }
        dir->list_dir_end();
        std::sort(out.begin(), out.end());
        return true;
    }

    // Removes the directory only when it is empty. A recursive delete is not
    // offered here on purpose: the tree's own save code removes its files first and
    // then the directory, and a seam that silently deletes a subtree is not one a
    // caller should reach for.
    [[nodiscard]] bool remove_directory(std::string_view path) override {
        return DirAccess::remove_absolute(godot_string(path)) == godot::Error::OK;
    }

    [[nodiscard]] int64_t wall_clock_unix() override {
        return static_cast<int64_t>(Time::get_singleton()->get_unix_time_from_system());
    }

    [[nodiscard]] double monotonic_seconds() override {
        return static_cast<double>(Time::get_singleton()->get_ticks_usec()) / 1'000'000.0;
    }

    [[nodiscard]] bool environment(std::string_view name, std::string& out) override {
        const String key = godot_string(name);
        if (!OS::get_singleton()->has_environment(key)) return false;
        const String value = OS::get_singleton()->get_environment(key);
        out.assign(value.utf8().get_data(), static_cast<size_t>(value.length()));
        return true;
    }

    [[nodiscard]] std::vector<std::string> command_line_arguments() override {
        std::vector<std::string> out;
        for (const String& arg : OS::get_singleton()->get_cmdline_args()) {
            out.push_back(arg.utf8().get_data());
        }
        return out;
    }

private:
    static String godot_string(std::string_view text) {
        // std::string_view is not NUL-terminated in principle; every path in this
        // tree comes from a std::string or a literal, and this is the one place
        // that assumption is made.
        return String(std::string(text).c_str());
    }
};

GodotPlatform& sink() {
    static GodotPlatform instance;  // plain C++ object, no godot-cpp members
    return instance;
}

} // namespace

void install_godot_platform() { farlands::install_platform(&sink()); }

} // namespace VoxelEngine
