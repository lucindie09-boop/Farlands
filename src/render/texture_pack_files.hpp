#ifndef FARLANDS_TEXTURE_PACK_FILES_HPP
#define FARLANDS_TEXTURE_PACK_FILES_HPP

// A texture pack on disk, read without the engine.
//
// `TexturePackManager` finds packs through directory and file access and its header
// carries engine strings, so the client reads them through `core/platform.hpp`
// instead. Everything that is pure -- the schema range
// and the pack-then-builtin resolution order -- is the same rule here: a folder with a `pack.json` and `assets/textures/<name>.png` files.
//
// The caller passes its own root (`userdata/packs` in the client, `user://packs` in the legacy layout) and its own
// builtin folder, so neither spelling leaks into this header.

#include <optional>
#include <string>
#include <vector>

namespace farlands {
class Platform;
}

namespace VoxelEngine {
namespace texture_packs {

struct Pack {
    std::string name;
    std::string root_dir;  // "<root>/<folder>/", with the trailing slash
    int schema = 1;
    int min_supported = 1;
    int max_supported = 1;
    int base_resolution = 16;
    std::string author;  // optional, from pack.json
};

// Whether this engine's schema range accepts the pack's schema.
[[nodiscard]] inline bool supported(const Pack& pack) {
    return pack.schema >= pack.min_supported && pack.schema <= pack.max_supported;
}

// Scans `<root>/*/pack.json`, in the platform's sorted listing order. A folder that is not a
// directory or whose pack.json is missing or malformed is skipped, not fatal: one bad pack must
// not hide the others.
[[nodiscard]] std::vector<Pack> list(farlands::Platform& platform, const std::string& root);

// One pack from its own folder. Nullopt when pack.json is missing or not an object; `error`
// says which, and is left empty on a read failure.
[[nodiscard]] std::optional<Pack> read_one(farlands::Platform& platform, const std::string& pack_dir,
                                           std::string* error = nullptr);

// The pack's own picture for a texture name, or nullopt when this pack does not override it.
[[nodiscard]] std::optional<std::string> pack_texture_path(farlands::Platform& platform,
                                                           const Pack& pack,
                                                           const std::string& texture_name);

// The pack's picture when it has one, else `<builtin_root>/<name>.png`: the pack-then-builtin resolution
// order, one path per name so the array never gains duplicate layers for one texture.
[[nodiscard]] std::string resolve_face(farlands::Platform& platform, const Pack* pack,
                                       const std::string& texture_name,
                                       const std::string& builtin_root);

} // namespace texture_packs
} // namespace VoxelEngine

#endif // FARLANDS_TEXTURE_PACK_FILES_HPP
