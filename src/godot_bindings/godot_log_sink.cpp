#include "godot_log_sink.hpp"

#include "core/base_types.hpp"

#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace VoxelEngine {
namespace {

// A plain C++ object with no godot-cpp members, so a function-local static is
// safe here: the rule against godot-typed statics is about their constructors
// running at DLL load, and this one has none. The godot::String is built inside
// write(), by which time the interface table exists.
class GodotLogSink final : public farlands::LogSink {
public:
    void write(farlands::LogLevel level, farlands::StringView line) override {
        // godot::String has no (pointer, length) constructor, so the view is
        // materialised once: a line is short and this only runs when something has
        // something to say.
        const std::string owned(line);
        const godot::String message(owned.c_str());
        switch (level) {
            case farlands::LogLevel::kError:
                ERR_PRINT(message);
                break;
            case farlands::LogLevel::kWarning:
                WARN_PRINT(message);
                break;
            case farlands::LogLevel::kInfo:
                godot::UtilityFunctions::print(message);
                break;
            case farlands::LogLevel::kDebug:
                godot::UtilityFunctions::print_verbose(message);
                break;
        }
    }
};

GodotLogSink& sink() {
    static GodotLogSink instance;
    return instance;
}

} // namespace

void install_godot_log_sink() { farlands::install_log_sink(&sink()); }

} // namespace VoxelEngine
