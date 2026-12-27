#ifndef FARLANDS_MOB_FILES_HPP
#define FARLANDS_MOB_FILES_HPP

// The mobs' reader of the tree's files (data and models), shared by the sim and the
// draw side. A named namespace, because a helper two files share is not anonymous.

#include <fstream>
#include <sstream>
#include <string>

namespace VoxelEngine {
namespace mob_files {

// One file's bytes, or an empty string. The client runs from the tree's root, where
// `data/` and `assets/` are.
inline std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::string();
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

} // namespace mob_files
} // namespace VoxelEngine

#endif // FARLANDS_MOB_FILES_HPP
