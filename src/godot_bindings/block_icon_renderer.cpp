#include "godot_bindings/block_icon_renderer.hpp"

#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/light3d.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kDefinitionsPath = "res://data/block_definitions.json";
constexpr const char* kShapesPath = "res://data/block_shapes.json";
constexpr const char* kTextureDirectory = "res://assets/textures/blocks/";

// The camera's own distance. Orthographic, so it does not scale the block; it only
// keeps every cell of the batch on one view direction.
constexpr double kCameraDistance = 300.0;
constexpr double kCameraSize = 1.75;
constexpr double kCameraNear = 0.1;

// The batch reads the frame back twice, because one frame_post_draw lands before the
// viewport's own render has been composited into the texture.
constexpr int32_t kReadbackFrames = 2;

Ref<JSON> parse_json(const char* path, const char* what) {
    if (!FileAccess::file_exists(path)) {
        UtilityFunctions::push_error(String("Failed to load ") + what);
        return Ref<JSON>();
    }
    Ref<JSON> json;
    json.instantiate();
    if (json->parse(FileAccess::get_file_as_string(path)) != OK) {
        UtilityFunctions::push_error(String("Failed to parse ") + what + String(": ") +
                                     json->get_error_message());
        return Ref<JSON>();
    }
    return json;
}

} // namespace

void BlockIconRenderer::_ready() {
    load_block_definitions();
    load_block_shapes();
    setup_viewport();

    // The icons are a launch's first 3D render unless the world gets there first, and as
    // the first draw they pay the pipeline creation the world will have paid anyway.
    Node* const menu = get_node_or_null("/root/MenuLayer");
    if (menu != nullptr && menu->has_signal("world_bound")) {
        menu->connect("world_bound", Callable(this, "start_pre_render"), Object::CONNECT_ONE_SHOT);
    }
    const Ref<SceneTreeTimer> timer = get_tree()->create_timer(kWorldWaitSeconds);
    if (timer.is_valid()) {
        timer->connect("timeout", Callable(this, "start_pre_render"));
    }
}

void BlockIconRenderer::load_block_definitions() {
    const Ref<JSON> json = parse_json(kDefinitionsPath, "block_definitions.json");
    if (json.is_valid()) {
        block_defs_ = json->get_data();
    }
}

void BlockIconRenderer::load_block_shapes() {
    const Ref<JSON> json = parse_json(kShapesPath, "block_shapes.json");
    if (json.is_valid()) {
        const Variant data = json->get_data();
        if (data.get_type() == Variant::DICTIONARY) {
            block_shapes_ = data;
        }
    }
}

void BlockIconRenderer::setup_viewport() {
    viewport_ = memnew(SubViewport);
    viewport_->set_name("IconViewport");
    viewport_->set_transparent_background(true);
    viewport_->set_size(Vector2i(kIconSize, kIconSize));
    viewport_->set_update_mode(SubViewport::UPDATE_DISABLED);
    viewport_->set_msaa_3d(Viewport::MSAA_4X);
    add_child(viewport_);

    Ref<Environment> env;
    env.instantiate();
    env->set_background(Environment::BG_COLOR);
    env->set_bg_color(Color(1, 1, 1, 1));
    env->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
    env->set_ambient_light_color(Color(1, 1, 1, 1));
    env->set_ambient_light_energy(0.35);
    Ref<World3D> world;
    world.instantiate();
    world->set_environment(env);
    viewport_->set_world_3d(world);

    // Lighting shared with skin_preview/block_preview: one warm key and one cool fill,
    // so an icon reads the same as the maker's own preview of it.
    DirectionalLight3D* const sun = memnew(DirectionalLight3D);
    sun->set_param(Light3D::PARAM_ENERGY, 1.4);
    sun->set_rotation_degrees(Vector3(-45, -35, 0));
    viewport_->add_child(sun);

    DirectionalLight3D* const fill = memnew(DirectionalLight3D);
    fill->set_param(Light3D::PARAM_ENERGY, 0.5);
    fill->set_rotation_degrees(Vector3(70, 140, 0));
    viewport_->add_child(fill);

    block_mesh_ = memnew(MeshInstance3D);
    viewport_->add_child(block_mesh_);

    camera_ = memnew(Camera3D);
    camera_->set_projection(Camera3D::PROJECTION_ORTHOGONAL);
    camera_->set_size(kCameraSize);
    camera_->set_near(kCameraNear);
    camera_->set_far(kCameraDistance + 100.0);
    // Vanilla's dimetric angle: 45 degrees round, 30 up.
    const double yaw = Math_PI / 4.0;
    const double pitch = Math_PI / 6.0;
    const Vector3 eye(kCameraDistance * std::cos(pitch) * std::sin(yaw),
                      kCameraDistance * std::sin(pitch),
                      kCameraDistance * std::cos(pitch) * std::cos(yaw));
    camera_->set_position(eye);
    camera_->look_at_from_position(eye, Vector3(0, 0, 0), Vector3(0, 1, 0));
    camera_->make_current();
    viewport_->add_child(camera_);
}

Ref<ImageTexture> BlockIconRenderer::get_block_icon(int32_t block_id) {
    if (block_id < 0 || block_id >= block_defs_.size()) {
        return Ref<ImageTexture>();
    }
    // The cache is the primary path; a miss means the pre-render has not reached this
    // block yet, and the caller falls back to the block's own texture rather than
    // waiting a frame for an icon.
    if (!icons_.has(block_id)) {
        return Ref<ImageTexture>();
    }
    return icons_[block_id];
}

void BlockIconRenderer::clear_cache() { icons_.clear(); }

void BlockIconRenderer::start_pre_render() {
    if (started_) {
        return;
    }
    started_ = true;
    call_deferred("begin_batch");
}

void BlockIconRenderer::begin_batch() {
    if (batch_running_ || viewport_ == nullptr || camera_ == nullptr) {
        return;
    }
    cells_.clear();
    for (int32_t block_id = 0; block_id < block_defs_.size(); ++block_id) {
        const Dictionary definition = block_defs_[block_id];
        // Air has no icon; a transparent block (leaves) does.
        if (String(definition.get("name", String())) == "air" || icons_.has(block_id)) {
            continue;
        }
        const Ref<ArrayMesh> mesh = build_block_mesh(definition);
        if (mesh.is_null()) {
            continue;
        }
        cells_.push_back({block_id, mesh});
    }
    if (cells_.empty()) {
        return;
    }

    // The icons are laid out in the camera's OWN screen plane, so every cell sits at
    // the single icon's distance and only the viewport's extent changes.
    const int32_t count = static_cast<int32_t>(cells_.size());
    batch_columns_ = std::max(1, static_cast<int32_t>(std::ceil(std::sqrt(
                                     static_cast<double>(count)))));
    batch_rows_ = std::max(1, (count + batch_columns_ - 1) / batch_columns_);
    const double cell = camera_->get_size();
    const Basis basis = camera_->get_global_transform().basis;
    const Vector3 right = basis.get_column(0).normalized();
    const Vector3 up = basis.get_column(1).normalized();

    for (int32_t index = 0; index < count; ++index) {
        MeshInstance3D* const instance = memnew(MeshInstance3D);
        instance->set_mesh(cells_[index].mesh);
        // Centred on the same point the single-icon path uses, then moved to its cell.
        const Vector3 centre_offset =
            cells_[index].mesh->get_aabb().get_center() - Vector3(0.5, 0.5, 0.5);
        const int32_t col = index % batch_columns_;
        const int32_t row = index / batch_columns_;
        instance->set_position(right * ((col + 0.5 - batch_columns_ * 0.5) * cell) +
                               up * ((batch_rows_ * 0.5 - row - 0.5) * cell) - centre_offset);
        apply_block_textures(block_defs_[cells_[index].id], instance);
        viewport_->add_child(instance);
        batch_instances_.push_back(instance);
    }

    restore_size_ = viewport_->get_size();
    restore_camera_size_ = camera_->get_size();
    viewport_->set_size(Vector2i(batch_columns_ * kIconSize, batch_rows_ * kIconSize));
    camera_->set_size(cell * batch_rows_);
    viewport_->set_update_mode(SubViewport::UPDATE_ONCE);
    post_draw_count_ = 0;
    batch_running_ = true;
    RenderingServer::get_singleton()->connect("frame_post_draw", Callable(this, "capture_batch"));
}

void BlockIconRenderer::capture_batch() {
    if (!batch_running_) {
        return;
    }
    if (++post_draw_count_ < kReadbackFrames) {
        return;
    }
    batch_running_ = false;
    RenderingServer::get_singleton()->disconnect("frame_post_draw",
                                                 Callable(this, "capture_batch"));

    // The viewport answers with its own texture type; keeping that type avoids a
    // `Ref` downcast-constructor this godot-cpp build refuses.
    const Ref<ViewportTexture> target = viewport_->get_texture();
    const Ref<Image> atlas = target.is_valid() ? target->get_image() : Ref<Image>();
    viewport_->set_size(restore_size_);
    camera_->set_size(restore_camera_size_);
    viewport_->set_update_mode(SubViewport::UPDATE_DISABLED);
    for (MeshInstance3D* instance : batch_instances_) {
        instance->queue_free();
    }
    batch_instances_.clear();
    if (atlas.is_null()) {
        UtilityFunctions::push_error("BlockIconRenderer: batched icon render produced no image");
        cells_.clear();
        return;
    }

    // The readback is in screen order, so cell (row, col) is the same rectangle in the
    // atlas as it was on screen.
    for (int32_t index = 0; index < static_cast<int32_t>(cells_.size()); ++index) {
        const int32_t col = index % batch_columns_;
        const int32_t row = index / batch_columns_;
        const Ref<Image> slice =
            atlas->get_region(Rect2i(col * kIconSize, row * kIconSize, kIconSize, kIconSize));
        if (slice.is_null()) {
            continue;
        }
        icons_[cells_[index].id] = ImageTexture::create_from_image(slice);
    }
    cells_.clear();
}

void BlockIconRenderer::apply_block_textures(const Dictionary& definition,
                                             MeshInstance3D* target) {
    if (target == nullptr || target->get_mesh().is_null()) {
        return;
    }
    const Array textures = definition.get("textures", Array());
    const Array visible_faces = definition.get("visible_faces", Array());
    const String shape = definition.get("shape", String());

    // The first texture that exists is the fallback for every surface a full block does
    // not name (and for every surface of a shaped block, which shares one).
    Ref<Texture2D> fallback;
    for (int32_t i = 0; i < textures.size(); ++i) {
        const String name = textures[i];
        if (name.is_empty()) {
            continue;
        }
        const String path = String(kTextureDirectory) + name + String(".png");
        if (!FileAccess::file_exists(path)) {
            continue;
        }
        const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(path);
        fallback = Ref<Texture2D>(Object::cast_to<Texture2D>(loaded.ptr()));
        if (fallback.is_valid()) {
            break;
        }
    }

    const int32_t surfaces = target->get_mesh()->get_surface_count();
    for (int32_t surface = 0; surface < surfaces; ++surface) {
        Ref<Texture2D> face_texture = fallback;
        if (shape.is_empty() && surface < 6 && surface < textures.size()) {
            const bool shown = surface >= visible_faces.size() ||
                               static_cast<bool>(visible_faces[surface]);
            const String name = textures[surface];
            if (shown && !name.is_empty()) {
                const String path = String(kTextureDirectory) + name + String(".png");
                if (FileAccess::file_exists(path)) {
                    const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(path);
                    const Ref<Texture2D> texture(
                        Object::cast_to<Texture2D>(loaded.ptr()));
                    if (texture.is_valid()) {
                        face_texture = texture;
                    }
                }
            }
        }
        if (face_texture.is_null()) {
            continue;
        }
        Ref<StandardMaterial3D> material;
        material.instantiate();
        material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, face_texture);
        material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
        material->set_roughness(1.0);
        material->set_metallic(0.0);
        target->set_surface_override_material(surface, material);
    }
}

void BlockIconRenderer::test_render_icons() {
    UtilityFunctions::print("Testing block icon rendering...");
    std::vector<int32_t> test_blocks{1, 2, 3, 4};
    for (int32_t block_id = 0; block_id < block_defs_.size(); ++block_id) {
        const Dictionary definition = block_defs_[block_id];
        const String shape = definition.get("shape", String());
        if (!shape.is_empty()) {
            test_blocks.push_back(block_id);
            if (test_blocks.size() >= 10) {
                break;
            }
        }
    }
    for (const int32_t block_id : test_blocks) {
        const Ref<ImageTexture> icon = get_block_icon(block_id);
        if (icon.is_null()) {
            UtilityFunctions::print(String("Failed to render icon for block ") +
                                    String::num_int64(block_id));
            continue;
        }
        const Ref<Image> image = icon->get_image();
        const String name =
            block_id < block_defs_.size()
                ? String(Dictionary(block_defs_[block_id]).get("name", String("unknown")))
                : String("unknown");
        const String path = String("user://test_icon_") + String::num_int64(block_id) + String("_") +
                            name + String(".png");
        if (image.is_valid()) {
            image->save_png(path);
        }
        UtilityFunctions::print(String("Saved icon for block ") + String::num_int64(block_id) +
                                " (" + name + String(") to ") + path);
    }
    UtilityFunctions::print("Icon rendering test complete.");
}

void BlockIconRenderer::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_block_icon", "block_id"), &BlockIconRenderer::get_block_icon);
    ClassDB::bind_method(D_METHOD("start_pre_render"), &BlockIconRenderer::start_pre_render);
    ClassDB::bind_method(D_METHOD("begin_batch"), &BlockIconRenderer::begin_batch);
    ClassDB::bind_method(D_METHOD("capture_batch"), &BlockIconRenderer::capture_batch);
    ClassDB::bind_method(D_METHOD("clear_cache"), &BlockIconRenderer::clear_cache);
    ClassDB::bind_method(D_METHOD("test_render_icons"), &BlockIconRenderer::test_render_icons);
    ClassDB::bind_method(D_METHOD("get_icon_count"), &BlockIconRenderer::get_icon_count);
    ClassDB::bind_method(D_METHOD("is_started"), &BlockIconRenderer::is_started);
}
