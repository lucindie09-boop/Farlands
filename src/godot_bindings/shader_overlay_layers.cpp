// The overlay's layer builders, one per kind in data/shaders.json: a pass over the
// frame, the pair of viewports a previous-frame pass reads, the world materials a
// vertex/texture effect moves, and the state a camera effect drives. The registry and
// the API are in shader_overlay.cpp; the frame walk is in shader_overlay_process.cpp.

#include "godot_bindings/shader_overlay.hpp"

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

constexpr const char* kPreviousFrameUniform = "previous_frame";
constexpr int kWorldPassZ = -1;
constexpr int kScreenPassZ = 0;

}  // namespace

Dictionary ShaderOverlay::uniform_names(const Ref<Shader>& shader) const {
    Dictionary names;
    const Array uniforms = shader->get_shader_uniform_list();
    for (int i = 0; i < uniforms.size(); ++i) {
        const Dictionary uniform = uniforms[i];
        names[String(uniform.get("name", String()))] = true;
    }
    return names;
}

bool ShaderOverlay::build_pass(const Dictionary& definition, const String& kind,
                               const String& id, LayerState& layer) {
    const String path = definition.get("shader", String());
    if (path.is_empty() || !ResourceLoader::get_singleton()->exists(path)) {
        UtilityFunctions::push_error(String("shaders.json: ") + id +
                                     String(" has no shader at ") + path);
        return false;
    }
    const Ref<Shader> shader = ResourceLoader::get_singleton()->load(path);
    if (shader.is_null()) {
        UtilityFunctions::push_error("shaders.json: " + id + " failed to load " + path);
        return false;
    }

    // Where this pass and its copy are drawn: a world pass at the world's depth, a
    // screen pass above the HUD art this node covers.
    const int pass_z = kind == "world" ? kWorldPassZ : kScreenPassZ;

    // The copy this pass reads, added first so it is processed first: same z_index as
    // the rect, and tree order breaks the tie. It is the whole of what lets two
    // reading passes stack -- each sees the frame as drawn up to where it sits.
    BackBufferCopy* copy = memnew(BackBufferCopy);
    copy->set_name(id + String("BackBuffer"));
    copy->set_copy_mode(BackBufferCopy::COPY_MODE_VIEWPORT);
    copy->set_z_index(pass_z);
    add_child(copy);

    ColorRect* rect = memnew(ColorRect);
    rect->set_name(id);
    rect->set_anchors_preset(Control::PRESET_FULL_RECT);
    rect->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    rect->set_color(Color(0, 0, 0, 0));
    rect->set_z_index(pass_z);
    Ref<ShaderMaterial> material;
    material.instantiate();
    material->set_shader(shader);
    rect->set_material(material);
    add_child(rect);

    // A pass that declares the previous frame is given two viewports and a blank to
    // start from; the pair is what turns "this frame" into "the frame before it".
    layer.uniforms = uniform_names(shader);
    if (layer.uniforms.has(kPreviousFrameUniform)) {
        build_history(id, layer.history);
        material->set_shader_parameter(kPreviousFrameUniform, blank_frame());
    }
    layer.rect = rect;
    layer.copy = copy;
    layer.materials.push_back(material);
    return true;
}

bool ShaderOverlay::build_history(const String& id, HistoryState& history) {
    const char* suffixes[2] = {"A", "B"};
    SubViewport* views[2] = {nullptr, nullptr};
    for (int i = 0; i < 2; ++i) {
        SubViewport* view = memnew(SubViewport);
        view->set_name(id + String("History") + String(suffixes[i]));
        view->set_size(Vector2i(get_viewport()->get_visible_rect().size));
        view->set_update_mode(SubViewport::UPDATE_DISABLED);
        add_child(view);
        // A viewport is not a Control, so the rect inside it is placed and sized by
        // hand rather than anchored: filling the viewport is the whole of its job.
        TextureRect* copied = memnew(TextureRect);
        copied->set_name("Frame");
        copied->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
        copied->set_stretch_mode(TextureRect::STRETCH_SCALE);
        copied->set_size(Vector2(view->get_size()));
        copied->set_texture(get_viewport()->get_texture());
        view->add_child(copied);
        views[i] = view;
    }
    history.first = views[0];
    history.second = views[1];
    history.writing = 0;
    history.priming = 0;
    history.active = true;
    return true;
}

bool ShaderOverlay::build_camera_effect(LayerState& layer) {
    // No rect, no shader, no materials: the switch and the params are plain state the
    // driver reads. One key list for every camera effect, because the builder is
    // shared and the driver picks by id which keys are its own.
    layer.uniforms["camera_jitter_strength"] = true;
    layer.uniforms["camera_jitter_rate"] = true;
    layer.enable_key = String();
    return true;
}

bool ShaderOverlay::build_material_effect(const Dictionary& definition,
                                          const String& kind, LayerState& layer) {
    const String id = definition.get("id", String());
    Dictionary uniforms;
    const Array paths = definition.get("materials", Array());
    for (int i = 0; i < paths.size(); ++i) {
        const String resource_path = paths[i];
        if (resource_path.is_empty() || !ResourceLoader::get_singleton()->exists(resource_path)) {
            UtilityFunctions::push_error(String("shaders.json: ") + id +
                                         String(" has no material at ") + resource_path);
            continue;
        }
        const Ref<ShaderMaterial> loaded = ResourceLoader::get_singleton()->load(resource_path);
        if (loaded.is_null() || loaded->get_shader().is_null()) {
            UtilityFunctions::push_error(String("shaders.json: ") + id +
                                         String(" could not load a material at ") + resource_path);
            continue;
        }
        // Loaded, not instantiated: these are the very resources the engine draws
        // with, so a value set here is set on the world.
        layer.materials.push_back(loaded);
        const Array list = loaded->get_shader()->get_shader_uniform_list();
        for (int u = 0; u < list.size(); ++u) {
            const Dictionary uniform = list[u];
            uniforms[String(uniform.get("name", String()))] = true;
        }
    }
    if (layer.materials.empty()) {
        UtilityFunctions::push_error(String("shaders.json: ") + id +
                                     String(" has no materials to drive"));
        return false;
    }
    const String enable_key = definition.get("enable_key", String());
    if (enable_key.is_empty() || !uniforms.has(enable_key)) {
        UtilityFunctions::push_error(String("shaders.json: ") + id +
                                     String(" has no enable_key uniform on its materials"));
        return false;
    }
    layer.uniforms = uniforms;
    layer.enable_key = enable_key;
    layer.kind = kind;
    return true;
}
