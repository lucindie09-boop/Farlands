// Item sprites, into the spare layers of the world's texture array. See vk_item_art.hpp.

#include "src/client/ui/vk_item_art.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace vk1 {
namespace item_art {

namespace {

constexpr const char* kItemsPath = "data/items.json";
constexpr const char* kItemTextureDir = "assets/textures/items/";

// Where the item layers start and how many there are. Function-local statics of plain
// integers: no Godot type, so the DLL-load rule has nothing to say about them.
int32_t& item_base() {
    static int32_t base = -1;
    return base;
}

int32_t& item_count() {
    static int32_t count = 0;
    return count;
}

// Nearest-neighbour, as the block array's own fit is: item art is pixel art.
void fit_nearest(const std::vector<uint8_t>& source, int width, int height, uint32_t size,
                 std::vector<uint8_t>& out) {
    const std::size_t side = size;
    if (width <= 0 || height <= 0 ||
        source.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) {
        return;
    }
    for (std::size_t y = 0; y < side; ++y) {
        const std::size_t sy = y * static_cast<std::size_t>(height) / side;
        for (std::size_t x = 0; x < side; ++x) {
            const std::size_t sx = x * static_cast<std::size_t>(width) / side;
            const std::size_t from = (sy * static_cast<std::size_t>(width) + sx) * 4u;
            const std::size_t to = (y * side + x) * 4u;
            std::memcpy(out.data() + to, source.data() + from, 4u);
        }
    }
}

void ensure_items_loaded() {
    VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    if (items.get_item_count() > 0) return;
    std::ifstream file(kItemsPath, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "[v1] items: cannot read %s\n", kItemsPath);
        return;
    }
    std::ostringstream text;
    text << file.rdbuf();
    std::string error;
    if (!items.load_from_json(text.str(), &error)) {
        std::fprintf(stderr, "[v1] items: %s\n", error.c_str());
    }
}

} // namespace

// The item's own sprite pixels: the PNG under assets/textures/items/, cropped to the
// sheet cell `get_item_sheet` names when the item is a spritesheet. Every reader that
// turns an item id into pixels -- the atlas layer, the viewmodel mesh, the dropped-item
// mesh -- comes through here so a sheet can never show its neighbours.
bool decode_item_sprite(int32_t id, std::vector<uint8_t>& out, int& width, int& height) {
    out.clear();
    width = 0;
    height = 0;
    const auto block = static_cast<VoxelEngine::BlockID>(id);
    const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    if (!items.is_item(block)) {
        return false;
    }
    const char* texture = items.get_item_texture(block);
    if (texture == nullptr || texture[0] == '\0') {
        return false;
    }
    const std::string path = std::string(kItemTextureDir) + texture + ".png";
    std::vector<uint8_t> image;
    int image_w = 0;
    int image_h = 0;
    if (!decode_image_rgba8(path, image_w, image_h, image) || image_w <= 0 || image_h <= 0) {
        return false;
    }
    const VoxelEngine::ItemSheet* sheet = items.get_item_sheet(block);
    if (sheet == nullptr || !sheet->is_sheet()
        || sheet->cell * sheet->columns > image_w || sheet->cell * sheet->rows > image_h) {
        out = std::move(image);
        width = image_w;
        height = image_h;
        return true;
    }
    // The frame is row-major inside the grid: fx/fy place its top-left texel.
    const int32_t fx = (sheet->frame % sheet->columns) * sheet->cell;
    const int32_t fy = (sheet->frame / sheet->columns) * sheet->cell;
    width = sheet->cell;
    height = sheet->cell;
    out.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    for (int32_t y = 0; y < height; ++y) {
        const std::size_t from =
            (static_cast<std::size_t>(fy + y) * static_cast<std::size_t>(image_w)
             + static_cast<std::size_t>(fx)) * 4u;
        const std::size_t to = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
        std::memcpy(out.data() + to, image.data() + from,
                    static_cast<std::size_t>(width) * 4u);
    }
    return true;
}

uint32_t append_item_layers(uint32_t layer_size, uint32_t layer_count, uint32_t block_layers,
                            BlockTextures& out) {
    item_base() = -1;
    item_count() = 0;
    ensure_items_loaded();
    const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    const int32_t count = static_cast<int32_t>(items.get_item_count());
    if (count <= 0 || layer_size == 0) return 0;
    if (block_layers + static_cast<uint32_t>(count) > layer_count) {
        std::fprintf(stderr,
                     "[v1] items: %u block layers leave no room for %d item sprites in %u\n",
                     block_layers, count, layer_count);
        return 0;
    }
    // From the end, so every block layer keeps the index the mesher already wrote.
    const int32_t base = static_cast<int32_t>(layer_count) - count;
    const std::size_t layer_bytes =
        static_cast<std::size_t>(layer_size) * static_cast<std::size_t>(layer_size) * 4u;
    uint32_t decoded = 0;
    for (int32_t i = 0; i < count; ++i) {
        const auto id = static_cast<VoxelEngine::BlockID>(
            VoxelEngine::ItemRegistry::FIRST_ITEM_ID + i);
        const char* texture = items.get_item_texture(id);
        if (texture == nullptr || texture[0] == '\0') continue;
        std::vector<uint8_t> image;
        int width = 0;
        int height = 0;
        if (!decode_item_sprite(static_cast<int32_t>(id), image, width, height)) {
            const std::string path = std::string(kItemTextureDir) + texture + ".png";
            std::fprintf(stderr, "[v1] items: %s did not decode\n", path.c_str());
            continue;
        }
        const int32_t layer = base + i;
        std::vector<uint8_t>& destination = out.layers[static_cast<std::size_t>(layer)];
        if (width == static_cast<int>(layer_size) && height == static_cast<int>(layer_size) &&
            image.size() == layer_bytes) {
            destination = image;
        } else {
            fit_nearest(image, width, height, layer_size, destination);
        }
        out.names[static_cast<std::size_t>(layer)] = std::string("item:") + texture;
        ++decoded;
    }
    item_base() = base;
    item_count() = count;
    std::printf("[v1] items: %u sprites on layers %d..%d from %s\n", decoded, base,
                base + count - 1, kItemTextureDir);
    std::fflush(stdout);
    return decoded;
}

int32_t layer_for_item_id(int32_t id) {
    if (item_base() < 0 || id < VoxelEngine::ItemRegistry::FIRST_ITEM_ID) return -1;
    const int32_t index = id - VoxelEngine::ItemRegistry::FIRST_ITEM_ID;
    if (index >= item_count()) return -1;
    return item_base() + index;
}

int32_t layer_for_id(int32_t id) {
    const auto block = static_cast<VoxelEngine::BlockID>(id);
    if (VoxelEngine::ItemRegistry::get_instance().is_item(block)) {
        return layer_for_item_id(id);
    }
    if (id <= 0) return 0;
    return VoxelEngine::BlockRegistry::get_instance().get_block(block).texture_indices[2];
}

const VoxelEngine::MeshGeometry* sprite_mesh(int32_t id) {
    // One mesh per item id for the run: the sprite's texels do not change, and a drop
    // asks for the same picture every frame it is in the air.
    static std::unordered_map<int32_t, std::unique_ptr<VoxelEngine::MeshGeometry>> cache;
    const auto found = cache.find(id);
    if (found != cache.end()) {
        return found->second.get();
    }
    std::unique_ptr<VoxelEngine::MeshGeometry> mesh;
    const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    if (items.is_item(static_cast<VoxelEngine::BlockID>(id))) {
        std::vector<uint8_t> rgba;
        int width = 0;
        int height = 0;
        if (decode_item_sprite(id, rgba, width, height)) {
            mesh = std::make_unique<VoxelEngine::MeshGeometry>(
                VoxelEngine::build_sprite_mesh(rgba.data(), width, height));
        }
    }
    const VoxelEngine::MeshGeometry* out = mesh.get();
    cache.emplace(id, std::move(mesh));
    return out;
}

VoxelEngine::item_body::Box drop_box(int32_t id) {
    // The game's `raw_boxes` for an item: `mesh->get_aabb().size` of the same
    // `build_sprite_mesh` V1 caches, floored at `kItemThickness` per axis and centred.
    const VoxelEngine::MeshGeometry* mesh = sprite_mesh(id);
    // The game's `raw_boxes` starts from `Vector3(1, 1, 1)` and only replaces it when the
    // mesh is valid, so an item with no art is a half-block box, not a sliver.
    farlands::Vec3 size{1.0f, 1.0f, 1.0f};
    if (mesh != nullptr && mesh->verts.size() >= 3) {
        farlands::Vec3 lo{mesh->verts[0], mesh->verts[1], mesh->verts[2]};
        farlands::Vec3 hi = lo;
        for (std::size_t i = 3; i + 2 < mesh->verts.size(); i += 3) {
            const farlands::Vec3 p{mesh->verts[i], mesh->verts[i + 1], mesh->verts[i + 2]};
            lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
        }
        size = farlands::Vec3{hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
    }
    const float floor = VoxelEngine::item_body::kItemThickness;
    const farlands::Vec3 half{std::max(size.x, floor) * 0.5f, std::max(size.y, floor) * 0.5f,
                              std::max(size.z, floor) * 0.5f};
    return VoxelEngine::item_body::Box{{-half.x, -half.y, -half.z}, {half.x, half.y, half.z}};
}

} // namespace item_art
} // namespace vk1
