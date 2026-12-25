#include "core/platform.hpp"

#include "doctest.h"

#include <filesystem>
#include <string>
#include <vector>

using farlands::active_platform;
using farlands::FileStat;
using farlands::install_platform;
using farlands::Platform;
using farlands::StdPlatform;

namespace {

// A directory of the test's own, removed on every path through the case. The
// platform is exercised through its interface, so the same cases would run against
// the Godot implementation if a probe asked them to.
std::filesystem::path temp_root(const char* name) {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / (std::string("farlands_platform_") + name);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    return root;
}

void purge(const std::filesystem::path& root) {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

} // namespace

TEST_CASE("platform: a text file round-trips through the std implementation") {
    const std::filesystem::path root = temp_root("text");
    Platform& fs = active_platform();
    const std::string path = (root / "note.txt").string();

    CHECK(fs.write_text(path, "hello farlands"));
    std::string read;
    CHECK(fs.read_text(path, read));
    CHECK(read == "hello farlands");

    // A missing file is a false, not a crash and not an empty read that looks like
    // an empty file.
    std::string missing;
    CHECK_FALSE(fs.read_text((root / "absent.txt").string(), missing));

    // Bytes take the same path.
    const std::string raw("\x00\x01\x02", 3);
    CHECK(fs.write_bytes((root / "raw.bin").string(), raw.data(), raw.size()));
    std::vector<uint8_t> bytes;
    CHECK(fs.read_bytes((root / "raw.bin").string(), bytes));
    CHECK(bytes.size() == 3);
    CHECK(bytes[0] == 0);
    CHECK(bytes[2] == 2);

    purge(root);
}

TEST_CASE("platform: an atomic write replaces the file and leaves no temp behind") {
    const std::filesystem::path root = temp_root("atomic");
    Platform& fs = active_platform();
    const std::string path = (root / "save.bin").string();

    CHECK(fs.atomic_write_text(path, "first"));
    CHECK(fs.atomic_write_text(path, "second"));

    std::string read;
    CHECK(fs.read_text(path, read));
    CHECK(read == "second");

    // The whole point of the pattern: the temp is gone once the rename landed, so a
    // reader of the directory sees one file rather than two.
    std::vector<std::string> entries;
    CHECK(fs.list_directory(root.string(), entries));
    CHECK(entries.size() == 1);
    CHECK(entries[0] == "save.bin");

    purge(root);
}

TEST_CASE("platform: an atomic byte write replaces the file and leaves no temp behind") {
    const std::filesystem::path root = temp_root("atomic_bytes");
    Platform& fs = active_platform();
    const std::string path = (root / "save.bin").string();
    const std::vector<uint8_t> first{0, 1, 2, 255};
    const std::vector<uint8_t> second{9, 8, 7};

    CHECK(fs.atomic_write_bytes(path, first.data(), first.size()));
    CHECK(fs.atomic_write_bytes(path, second.data(), second.size()));

    std::vector<uint8_t> read;
    CHECK(fs.read_bytes(path, read));
    CHECK(read == second);

    std::vector<std::string> entries;
    CHECK(fs.list_directory(root.string(), entries));
    CHECK(entries.size() == 1);
    CHECK(entries[0] == "save.bin");

    // A failed atomic write leaves no half-written temp beside the target.
    CHECK_FALSE(fs.atomic_write_bytes((root / "missing" / "save.bin").string(), second.data(),
                                      second.size()));
    CHECK(fs.list_directory(root.string(), entries));
    CHECK(entries.size() == 1);

    purge(root);
}

TEST_CASE("platform: directories list sorted and report their own stat") {
    const std::filesystem::path root = temp_root("dirs");
    Platform& fs = active_platform();

    const std::filesystem::path nested = root / "a" / "b";
    CHECK(fs.create_directories(nested.string()));
    CHECK(fs.stat(nested.string()).is_dir);
    CHECK(fs.stat(nested.string()).exists);

    // Written out of order on purpose: the listing is sorted by the seam, not by
    // the filesystem.
    CHECK(fs.write_text((root / "z.txt").string(), "z"));
    CHECK(fs.write_text((root / "a.txt").string(), "a"));
    CHECK(fs.write_text((root / "m.txt").string(), "m"));

    std::vector<std::string> entries;
    CHECK(fs.list_directory(root.string(), entries));
    CHECK(entries.size() == 4);  // a.txt, m.txt, z.txt and the a directory
    CHECK(entries[0] == "a");
    CHECK(entries[1] == "a.txt");
    CHECK(entries[2] == "m.txt");
    CHECK(entries[3] == "z.txt");

    CHECK(fs.remove_file((root / "m.txt").string()));
    CHECK_FALSE(fs.stat((root / "m.txt").string()).exists);

    purge(root);
}

TEST_CASE("platform: stat reports the size it just wrote") {
    const std::filesystem::path root = temp_root("stat");
    Platform& fs = active_platform();
    const std::string path = (root / "size.bin").string();

    CHECK(fs.write_text(path, "0123456789"));
    const FileStat info = fs.stat(path);
    CHECK(info.exists);
    CHECK_FALSE(info.is_dir);
    CHECK(info.size == 10);

    CHECK_FALSE(fs.stat((root / "nothing").string()).exists);

    purge(root);
}

TEST_CASE("platform: rename moves a file and refuses a missing source") {
    const std::filesystem::path root = temp_root("rename");
    Platform& fs = active_platform();
    const std::string from = (root / "old.txt").string();
    const std::string to = (root / "new.txt").string();

    CHECK(fs.write_text(from, "payload"));
    CHECK(fs.rename_file(from, to));
    CHECK_FALSE(fs.stat(from).exists);
    std::string read;
    CHECK(fs.read_text(to, read));
    CHECK(read == "payload");

    CHECK_FALSE(fs.rename_file((root / "ghost.txt").string(), (root / "x.txt").string()));

    purge(root);
}

TEST_CASE("platform: the clocks run the way the benchmark expects") {
    Platform& fs = active_platform();

    // Wall clock: a real timestamp, not zero. 2020-01-01 as the floor so a broken
    // implementation cannot pass by returning something small.
    CHECK(fs.wall_clock_unix() > 1'577'836'800);

    // Monotonic: never negative and never goes backwards.
    const double first = fs.monotonic_seconds();
    const double second = fs.monotonic_seconds();
    CHECK(first >= 0.0);
    CHECK(second >= first);
}

TEST_CASE("platform: environment and arguments come from the host") {
    Platform& fs = active_platform();

    // PATH exists on every machine this builds on; the value is not asserted, only
    // that the seam returns one.
    std::string path_value;
    CHECK(fs.environment("PATH", path_value));
    CHECK_FALSE(path_value.empty());

    std::string absent;
    CHECK_FALSE(fs.environment("FARLANDS_SURELY_NOT_SET_12345", absent));

    // The std implementation takes its arguments from the host that installed it,
    // and the default install has none.
    CHECK(fs.command_line_arguments().empty());
}

TEST_CASE("platform: installing null restores a usable default") {
    // The same contract as the log sink: core code may call this without knowing
    // whether anything is installed.
    install_platform(nullptr);
    CHECK(&active_platform() != nullptr);

    StdPlatform replacement;
    replacement.arguments = {"--probe", "1"};
    install_platform(&replacement);
    CHECK(&active_platform() == &replacement);

    const std::vector<std::string> args = active_platform().command_line_arguments();
    CHECK(args.size() == 2);
    CHECK(args[0] == "--probe");

    // Leave the process with the default, so a later case cannot inherit this one.
    install_platform(nullptr);
}
