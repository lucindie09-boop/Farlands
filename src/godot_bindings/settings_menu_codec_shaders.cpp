// The screen-shader stack's one code, native. The layout is the registry's own
// order -- a byte per switch, a byte per bool, two bytes per float against that
// param's range -- and the import insists the payload is exactly that long, so a
// code from a registry with different shaders is refused instead of landing
// half-applied.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/shader_overlay.hpp"

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr int32_t kCodeVersion = 1;
constexpr double kFloat16Max = 65535.0;

ShaderOverlay* overlay_of(Node* node) {
    return Object::cast_to<ShaderOverlay>(node);
}

bool is_bool_param(const Dictionary& param) {
    return String(param.get("type", Variant("float"))) == String("bool");
}

// One shader definition's payload width: its switch byte plus its params'.
int32_t definition_width(const Dictionary& definition) {
    int32_t total = 1;
    const Array params = definition.get("params", Array());
    for (int64_t i = 0; i < params.size(); ++i) {
        total += is_bool_param(params[i]) ? 1 : 2;
    }
    return total;
}

}  // namespace

// The size of an empty stack's code, plus every shader's own width. Static
// because the length is a property of the registry, not of one menu: it is asked
// before an import touches anything.
int32_t SettingsMenu::shader_code_size() {
    ShaderOverlay* const overlay = overlay_of(find(kShaderOverlayPath));
    if (overlay == nullptr) {
        return 0;
    }
    int32_t total = 0;
    const Array definitions = overlay->get_definitions();
    for (int64_t i = 0; i < definitions.size(); ++i) {
        total += definition_width(definitions[i]);
    }
    return total;
}

// The quantisation a param's two bytes can carry: its own step where that fits.
double SettingsMenu::shader_param_scale(const Dictionary& param) {
    const double step = static_cast<double>(param.get("step", Variant(0.01)));
    double units = step > 0.0 ? 1.0 / step : 100.0;
    const double max_value = static_cast<double>(param.get("max", Variant(1.0)));
    if (max_value > 0.0 && max_value * units > kFloat16Max) {
        units = std::floor(kFloat16Max / max_value);
    }
    return std::max(units, 1.0);
}

String SettingsMenu::export_shaders_code() {
    ShaderOverlay* const overlay = overlay_of(shader_overlay_node());
    if (overlay == nullptr) {
        return String();
    }

    PackedByteArray data;
    data.push_back(kCodeVersion);
    const Array definitions = overlay->get_definitions();
    for (int64_t i = 0; i < definitions.size(); ++i) {
        const Dictionary definition = definitions[i];
        const String id = String(definition.get("id", Variant("")));
        data.push_back(overlay->is_enabled(id) ? 1 : 0);
        const Array params = definition.get("params", Array());
        for (int64_t j = 0; j < params.size(); ++j) {
            const Dictionary param = params[j];
            const String key = String(param.get("key", Variant("")));
            if (is_bool_param(param)) {
                data.push_back(static_cast<bool>(overlay->get_value(id, key)) ? 1 : 0);
                continue;
            }
            data.append_array(pack_float16(static_cast<double>(overlay->get_value(id, key)),
                                           static_cast<double>(param.get("min", Variant(0.0))),
                                           static_cast<double>(param.get("max", Variant(1.0))),
                                           shader_param_scale(param)));
        }
    }
    return format_cs_code(String("FS"), base32_encode(data));
}

bool SettingsMenu::import_shaders_code(const String& code) {
    ShaderOverlay* const overlay = overlay_of(shader_overlay_node());
    if (overlay == nullptr) {
        return false;
    }
    const int32_t code_size = shader_code_size();
    const PackedByteArray data = decode_section_code(code, String("FS"), code_size);
    // Not one byte more, not one less: a code from a different registry is refused
    // whole rather than applied up to the first shader the two have in common.
    if (data.is_empty() || data.size() != code_size + 1) {
        return false;
    }

    int64_t index = 1;
    const Array definitions = overlay->get_definitions();
    for (int64_t i = 0; i < definitions.size(); ++i) {
        const Dictionary definition = definitions[i];
        const String id = String(definition.get("id", Variant("")));
        overlay->set_enabled(id, (data.get(index) & 1) != 0);
        index += 1;
        const Array params = definition.get("params", Array());
        for (int64_t j = 0; j < params.size(); ++j) {
            const Dictionary param = params[j];
            const String key = String(param.get("key", Variant("")));
            if (is_bool_param(param)) {
                overlay->set_value(id, key, (data.get(index) & 1) != 0);
                index += 1;
                continue;
            }
            overlay->set_value(
                id, key,
                unpack_float16(data, static_cast<int32_t>(index),
                               static_cast<double>(param.get("min", Variant(0.0))),
                               static_cast<double>(param.get("max", Variant(1.0))),
                               shader_param_scale(param)));
            index += 2;
        }
    }
    schedule_save();
    return true;
}
