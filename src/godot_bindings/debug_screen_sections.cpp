#include "godot_bindings/debug_screen.hpp"

#include "godot_bindings/debug_format.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace screen = debug_screen;

double DebugScreen::ui_scale() {
    if (ui_scale_node_ == nullptr) {
        ui_scale_node_ = get_node_or_null("/root/UIScale");
    }
    if (ui_scale_node_ == nullptr) {
        return 1.0;
    }
    return static_cast<double>(ui_scale_node_->get("value"));
}

void DebugScreen::build_sections() {
    left_column_ = make_column();
    right_column_ = make_column();
    // The right column is anchored to the screen's right edge and grows leftwards, so its
    // right-aligned rows share one edge however long each one is.
    right_column_->set_anchor(SIDE_LEFT, 1.0);
    right_column_->set_anchor(SIDE_RIGHT, 1.0);
    right_column_->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);

    general_heading_ = make_heading(String("GENERAL"), false);
    general_body_ = make_body(false);
    performance_heading_ = make_heading(String("PERFORMANCE"), false);
    performance_body_ = make_body(false);
    specs_heading_ = make_heading(String("SPECS"), true);
    specs_body_ = make_body(true);
    add_section(left_column_, general_heading_, general_body_);
    add_section(left_column_, performance_heading_, performance_body_);
    add_section(right_column_, specs_heading_, specs_body_);

    // The report's own page: one column per edge, each a stack of labels, hidden until P.
    for (int32_t i = 0; i < screen::kReportColumnsMax; ++i) {
        VBoxContainer* const column = memnew(VBoxContainer);
        column->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
        column->add_theme_constant_override("separation", 0);
        if (i > 0) {
            column->set_anchor(SIDE_LEFT, 1.0);
            column->set_anchor(SIDE_RIGHT, 1.0);
            column->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);
        }
        column->set_visible(false);
        add_child(column);
        report_columns_.push_back(column);
        std::vector<Label*> parts;
        for (int32_t slot = 0; slot < screen::kReportPartsMax; ++slot) {
            Label* const label = make_body(false);
            label->set_visible(false);
            column->add_child(label);
            parts.push_back(label);
        }
        report_parts_.push_back(parts);
    }
}

VBoxContainer* DebugScreen::make_column() {
    VBoxContainer* const column = memnew(VBoxContainer);
    column->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    column->add_theme_constant_override("separation", 0);
    add_child(column);
    return column;
}

// A heading and the rows under it are one section: their own container, so the gap between
// sections is the column's separation and the heading cannot drift away from its body.
void DebugScreen::add_section(VBoxContainer* column, Label* heading, Label* body) {
    VBoxContainer* const section = memnew(VBoxContainer);
    section->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    section->add_theme_constant_override("separation", 0);
    section->add_child(heading);
    section->add_child(body);
    column->add_child(section);
}

Label* DebugScreen::make_heading(const String& text, bool right_aligned) {
    Label* const label = make_label(right_aligned);
    label->set_text(text);
    label->add_theme_color_override("font_color", screen::heading_color());
    return label;
}

Label* DebugScreen::make_body(bool right_aligned) {
    Label* const label = make_label(right_aligned);
    label->add_theme_color_override("font_color", screen::row_color());
    return label;
}

Label* DebugScreen::make_label(bool right_aligned) {
    Label* const label = memnew(Label);
    label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    label->add_theme_font_override("font",
                                   ResourceLoader::get_singleton()->load(screen::kFontPath));
    label->add_theme_color_override("font_outline_color", screen::outline_color());
    label->set_horizontal_alignment(right_aligned ? HORIZONTAL_ALIGNMENT_RIGHT
                                                  : HORIZONTAL_ALIGNMENT_LEFT);
    return label;
}

std::vector<Label*> DebugScreen::all_labels() const {
    return {general_heading_, general_body_, performance_heading_, performance_body_,
            specs_heading_,   specs_body_};
}

// The FPS counter's own style, at this screen's smaller size: the project font, white rows under
// dimmer headings, everything in units times the GUI scale.
void DebugScreen::apply_scale() {
    last_scale_ = ui_scale();
    const double scale_factor = last_scale_;
    const int32_t font_size = static_cast<int32_t>(std::llround(screen::kFontUnits * scale_factor));
    const int32_t outline =
        std::max(1, static_cast<int32_t>(std::llround(screen::kOutlineUnits * scale_factor)));
    const double margin = screen::kMarginUnits * scale_factor;
    const double gap = screen::kSectionGapUnits * scale_factor;
    for (Label* label : all_labels()) {
        if (label == nullptr) {
            continue;
        }
        label->add_theme_font_size_override("font_size", font_size);
        label->add_theme_constant_override("outline_size", outline);
    }
    if (left_column_ != nullptr) {
        left_column_->set_offset(SIDE_LEFT, margin);
        left_column_->set_offset(SIDE_TOP, margin);
        left_column_->set_offset(SIDE_RIGHT, margin);
        left_column_->set_offset(SIDE_BOTTOM, margin);
        left_column_->add_theme_constant_override("separation",
                                                  static_cast<int32_t>(std::llround(gap)));
    }
    if (right_column_ != nullptr) {
        right_column_->set_offset(SIDE_LEFT, -margin);
        right_column_->set_offset(SIDE_RIGHT, -margin);
        right_column_->set_offset(SIDE_TOP, margin);
        right_column_->set_offset(SIDE_BOTTOM, margin);
        right_column_->add_theme_constant_override("separation",
                                                   static_cast<int32_t>(std::llround(gap)));
    }
    if (!report_columns_.empty()) {
        for (const std::vector<Label*>& parts : report_parts_) {
            for (Label* part : parts) {
                part->add_theme_constant_override("outline_size", outline);
            }
        }
        layout_report();
    }
}

// The counters' first sample is the expensive one: it is where the OS builds their instance lists
// (375 ms measured on Windows). Paying it here, behind the loading screen, is the difference
// between F3 costing a frame and costing a third of a second.
void DebugScreen::warm_stats() {
    if (stats_.is_null()) {
        return;
    }
    stats_->call("get_cpu_usage");
    stats_->call("get_vram_total");
}

Ref<RefCounted> DebugScreen::create_stats() {
    // ClassDB rather than a typed reference: the rows degrade to "-" when the loaded DLL predates
    // the binding, instead of the screen failing to compile.
    if (!ClassDB::class_exists("SystemStats")) {
        return Ref<RefCounted>();
    }
    Object* const made = ClassDB::instantiate("SystemStats");
    return Ref<RefCounted>(Object::cast_to<RefCounted>(made));
}

// The hardware and build facts: read once, because none of them can change while the game runs.
void DebugScreen::build_specs_lines() {
    String version = ProjectSettings::get_singleton()->get_setting("application/config/version",
                                                                   String(""));
    if (version.is_empty()) {
        version = String("dev");
    }
    const Dictionary engine_info = Engine::get_singleton()->get_version_info();
    const String engine_text = debug_fmt("%d.%d.%d", static_cast<int32_t>(engine_info.get("major", 0)),
                                         static_cast<int32_t>(engine_info.get("minor", 0)),
                                         static_cast<int32_t>(engine_info.get("patch", 0)));
    version_line_ = debug_fmt("Version: Farlands %s (Godot %s)", version.utf8().get_data(),
                              engine_text.utf8().get_data());

    String cpu_name = OS::get_singleton()->get_processor_name();
    if (cpu_name.is_empty()) {
        cpu_name = String("unknown");
    }
    cpu_line_ = debug_fmt("CPU: %dx %s", OS::get_singleton()->get_processor_count(),
                          cpu_name.utf8().get_data());

    const String gpu_name = RenderingServer::get_singleton()->get_video_adapter_name();
    const String gpu_vendor = RenderingServer::get_singleton()->get_video_adapter_vendor();
    if (gpu_name.is_empty()) {
        gpu_line_ = String("GPU: unknown");
    } else if (gpu_vendor.is_empty() || gpu_name.contains(gpu_vendor)) {
        // Some drivers already put the vendor in the adapter name; showing it twice reads as two
        // cards.
        gpu_line_ = debug_fmt("GPU: %s", gpu_name.utf8().get_data());
    } else {
        gpu_line_ = debug_fmt("GPU: %s (%s)", gpu_name.utf8().get_data(),
                              gpu_vendor.utf8().get_data());
    }

    // Capacity in GB (the OS reports bytes, and "32 GB" is how RAM is sold), then the modules' own
    // description -- "DDR4-3200 (2x 16 GB)" -- from the firmware.
    const Dictionary memory = OS::get_singleton()->get_memory_info();
    const double total_mb = static_cast<double>(memory.get("physical", 0)) / (1024.0 * 1024.0);
    if (total_mb <= 0.0) {
        ram_line_ = String("RAM: -");
    } else {
        ram_line_ = debug_fmt("RAM: %d GB", static_cast<int32_t>(std::llround(total_mb / 1024.0)));
        if (!stats_.is_null()) {
            const String spec = stats_->call("get_memory_spec");
            if (!spec.is_empty()) {
                ram_line_ = ram_line_ + String(" ") + spec;
            }
        }
    }

    if (specs_body_ != nullptr) {
        specs_body_->set_text(
            debug_join(PackedStringArray{cpu_line_, gpu_line_, ram_line_, version_line_}));
    }
}
