#include "render/texture_pack_manager.hpp"

#include "core/json_config.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#endif

namespace VoxelEngine {

namespace {

#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
bool default_path_exists(const std::string& path) {
    const godot::String godot_path(path.c_str());
    // In an exported build a PNG is not a file at its res:// path: it is a
    // remapped .ctex inside the .pck, and only ResourceLoader follows that
    // remap. Asking FileAccess alone reported every built-in block texture
    // missing and the whole set fell back to stone.png. Pack textures under
    // user:// live outside the import system and still answer FileAccess.
    return godot::FileAccess::file_exists(godot_path) ||
           godot::ResourceLoader::get_singleton()->exists(godot_path);
}

// pack.json -> TexturePack, filling defaults for missing fields. The schema
// range is validated by the caller via schema_supported().
//
// The document is a `schematic::JsonValue` like every other data reader's: the
// engine-free parser is the one that runs, and FileAccess only supplies bytes.
std::optional<TexturePack> parse_pack(const godot::String& root_dir,
                                      const schematic::JsonValue& json) {
    TexturePack pack;
    pack.root_dir = std::string(root_dir.utf8().get_data()) + "/";

    (void)json_config::as_text(json_config::member(json, "name"), pack.name);
    if (pack.name.empty()) {
        pack.name = std::string(root_dir.get_file().utf8().get_data());
    }

    // `variant_int` keeps the engine's reading of these fields: absent keeps the
    // struct's default, present-but-not-a-number reads as 0.
    const int64_t schema = json_config::variant_int(json_config::member(json, "schema"),
                                                    pack.schema);
    pack.schema = static_cast<int>(schema);
    pack.min_supported = static_cast<int>(json_config::variant_int(
        json_config::member(json, "min_supported"), pack.min_supported));
    pack.max_supported = static_cast<int>(json_config::variant_int(
        json_config::member(json, "max_supported"), pack.max_supported));
    if (const schematic::JsonValue* resolution = json_config::member(json, "base_resolution")) {
        const int res = static_cast<int>(json_config::variant_int(resolution, 0));
        // Validate base_resolution: must be positive and multiple of 4 for S3TC compression
        if (res > 0 && res % 4 == 0) {
            pack.base_resolution = res;
        } else {
            WARN_PRINT("Invalid base_resolution in pack.json: " + godot::String::num_int64(res) + " (must be positive and multiple of 4). Using default 16.");
            pack.base_resolution = 16;
        }
    }
    (void)json_config::as_text(json_config::member(json, "author"), pack.author);
    if (pack.min_supported > pack.max_supported) {
        std::swap(pack.min_supported, pack.max_supported);
    }
    return pack;
}
#endif // !FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

} // namespace

TexturePackManager::TexturePackManager() {
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    path_exists_ = default_path_exists;
#endif
}

TexturePackManager& TexturePackManager::get_instance() {
    static TexturePackManager instance;
    return instance;
}

void TexturePackManager::set_packs(std::vector<TexturePack> packs) {
    packs_ = std::move(packs);
    active_.clear();
}

void TexturePackManager::load_packs(const godot::String& root_dir) {
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    godot::Ref<godot::DirAccess> dir = godot::DirAccess::open(root_dir);
    if (!dir.is_valid()) {
        // No packs directory is a valid state — run with built-in textures.
        set_packs({});
        return;
    }

    std::vector<TexturePack> loaded;

    const auto add_pack_dir = [&loaded](const godot::String& pack_dir) {
        const godot::String pack_json_path = pack_dir.path_join("pack.json");
        // The bytes come through FileAccess (a pack can live under res:// or
        // user://); the parsing is the engine-free reader's, like every data file.
        godot::Ref<godot::FileAccess> file =
            godot::FileAccess::open(pack_json_path, godot::FileAccess::READ);
        if (file.is_null()) {
            godot::UtilityFunctions::print("Texture pack skipped (missing/unparseable pack.json): " + pack_dir);
            return;
        }
        const std::string text(file->get_as_text().utf8().get_data());
        file->close();
        schematic::JsonValue root;
        if (!json_detail::parse_object_text(text, root)) {
            godot::UtilityFunctions::print("Texture pack skipped (missing/unparseable pack.json): " + pack_dir);
            return;
        }
        std::optional<TexturePack> parsed = parse_pack(pack_dir, root);
        if (!parsed.has_value()) {
            godot::UtilityFunctions::print("Texture pack skipped (failed to parse pack.json): " + pack_dir);
            return;
        }
        if (!schema_supported(*parsed)) {
            godot::UtilityFunctions::print("Texture pack skipped (unsupported schema): " + pack_dir);
            return;
        }
        loaded.push_back(std::move(*parsed));
    };

    dir->list_dir_begin();
    godot::String entry = dir->get_next();
    while (!entry.is_empty()) {
        if (entry != "." && entry != "..") {
            const godot::String full = root_dir.path_join(entry);
            if (dir->current_is_dir()) {
                if (!entry.begins_with(".")) {
                    // Regular pack folder. Dot-dirs (the .cache of converted
                    // zips) are handled through the zip entries below.
                    add_pack_dir(full);
                }
            }
            // Zip files are not supported - use Python converter: python tools/pack_converter.py <zip> --out user://packs/
        }
        entry = dir->get_next();
    }
    dir->list_dir_end();

    set_packs(std::move(loaded));
#else
    (void)root_dir;
    set_packs({});
#endif
}

bool TexturePackManager::set_active_pack(const godot::String& name) {
    const godot::String lowered = name.to_lower();
    for (size_t i = 0; i < packs_.size(); ++i) {
        if (godot::String(packs_[i].name.c_str()).to_lower() == lowered) {
            active_.clear();
            active_.push_back(i);
            return true;
        }
    }
    return false;
}

void TexturePackManager::clear_active_pack() {
    active_.clear();
}

bool TexturePackManager::has_active_pack() const {
    return !active_.empty();
}

godot::String TexturePackManager::resolve(const godot::String& texture_name) const {
    const std::string resolved = resolve_texture(
        packs_, active_, std::string(texture_name.utf8().get_data()), path_exists_);
    return godot::String(resolved.c_str());
}

std::optional<godot::String> TexturePackManager::resolve_optional(const godot::String& texture_name) const {
    std::optional<std::string> resolved = resolve_texture_optional(
        packs_, active_, std::string(texture_name.utf8().get_data()), path_exists_);
    if (!resolved.has_value()) {
        return std::nullopt;
    }
    return godot::String(resolved->c_str());
}

int TexturePackManager::get_base_resolution() const {
    return base_resolution_for(packs_, active_);
}

} // namespace VoxelEngine
