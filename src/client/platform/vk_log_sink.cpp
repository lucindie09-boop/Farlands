#include "src/client/platform/vk_log_sink.hpp"

#include "core/base_types.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// One line a call, in the shape every other V1 line has: `[v1] log <level>: <what>`. A warning
// and an error say which they are, because those are the two the core raises about a data file
// (`src/core/block_types_internal.hpp`); an info line carries the file's own words.
//
// An error goes to stderr and the rest to stdout, which is where a run's output already splits:
// `--stream` scripts read stdout, and a bad file must still be visible in a redirect. Both are
// flushed, because a run that exits on a load error has no other chance to say it.
class ConsoleLogSink final : public farlands::LogSink {
public:
    void write(farlands::LogLevel level, farlands::StringView line) override {
        const char* tag = "info";
        bool to_stderr = false;
        switch (level) {
            case farlands::LogLevel::kDebug: tag = "debug"; break;
            case farlands::LogLevel::kInfo: tag = "info"; break;
            case farlands::LogLevel::kWarning: tag = "warning"; break;
            case farlands::LogLevel::kError:
                tag = "error";
                to_stderr = true;
                break;
        }
        // A view is not NUL-terminated, so its length is the precision. An empty line has no
        // character to point at.
        const char* text = line.data() != nullptr ? line.data() : "";
        std::fflush(stdout);
        std::FILE* out = to_stderr ? stderr : stdout;
        std::fprintf(out, "[v1] log %s: %.*s\n", tag, static_cast<int>(line.size()), text);
        std::fflush(out);
    }
};

ConsoleLogSink& sink() {
    // A plain object with no Vulkan or Godot member, so a function-local static is safe.
    static ConsoleLogSink instance;
    return instance;
}

} // namespace

void install_console_log_sink() { farlands::install_log_sink(&sink()); }

} // namespace detail
} // namespace vk1
