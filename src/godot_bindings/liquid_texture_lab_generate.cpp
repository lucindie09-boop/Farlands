#include "godot_bindings/liquid_texture_lab.hpp"

#include "godot_bindings/liquid_texture_gen.hpp"
#include "godot_bindings/liquid_texture_lab_internal.hpp"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/rect2i.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

// --------------------------------------------------------------------------
// Generation
// --------------------------------------------------------------------------

void LiquidTextureLab::regenerate() {
    dirty_ = false;
    const uint64_t started = Time::get_singleton()->get_ticks_usec();
    // The generator wants a PackedFloat32Array; JSON hands the ramp back as a plain
    // Array, so normalize every time instead of trusting the dictionary.
    Dictionary request = settings_.duplicate();
    request["ramp"] = static_cast<PackedFloat32Array>(request.get("ramp", PackedFloat32Array()));
    strip_ = LiquidTextureGen::generate_strip(request);
    last_ms_ = static_cast<double>(Time::get_singleton()->get_ticks_usec() - started) / 1000.0;
    if (strip_.is_null() || strip_->get_width() <= 0) {
        if (status_ != nullptr) {
            status_->set_text("generation failed");
        }
        return;
    }
    slice_frames();
    frame_ = 0;
    described_ = LiquidTextureGen::describe(request);
    looped_ = static_cast<bool>(described_.get("looped", false));
    measure_flatness();
    update_sheet();
    update_thumbs();
    update_previews();
    report_status();
}

void LiquidTextureLab::slice_frames() {
    frames_.clear();
    if (strip_.is_null()) {
        return;
    }
    const int32_t size = strip_->get_width();
    if (size <= 0) {
        return;
    }
    const int32_t count = static_cast<int32_t>(strip_->get_height() / static_cast<double>(size));
    for (int32_t index = 0; index < count; ++index) {
        frames_.push_back(strip_->get_region(Rect2i(0, index * size, size, size)));
    }
}

Ref<Image> LiquidTextureLab::frame_at(int32_t index) const {
    if (frames_.empty()) {
        return Ref<Image>();
    }
    const int32_t clamped = std::clamp(index, 0, static_cast<int32_t>(frames_.size()) - 1);
    return frames_[static_cast<size_t>(clamped)];
}

// One playback step. A looping strip's last frame IS the first frame's image, so the
// frame after it is index 1: showing index 0 again would hold that image for two frame
// times in a row, which is a visible hitch at the seam.
void LiquidTextureLab::advance() {
    if (frames_.empty()) {
        return;
    }
    int32_t next = frame_ + 1;
    if (next >= static_cast<int32_t>(frames_.size())) {
        next = (looped_ && frames_.size() > 1) ? 1 : 0;
    }
    frame_ = next;
}

void LiquidTextureLab::toggle_play() {
    playing_ = !playing_;
    refresh_play_button();
}

void LiquidTextureLab::refresh_play_button() {
    if (play_button_ != nullptr) {
        play_button_->set_text(playing_ ? "Pause" : "Play");
    }
}

// Fraction of pixels sitting exactly on the bottom/top ramp colour: a high number means
// the field is pinned against a ramp end, i.e. the liquid is being clipped into a flat
// colour. Bytes by get_data(), not get_pixel(): this runs after every regeneration and a
// 256x256x64 strip is four million pixels.
void LiquidTextureLab::measure_flatness() {
    flat_low_ = 0.0;
    flat_high_ = 0.0;
    if (strip_.is_null()) {
        return;
    }
    const int32_t stops = static_cast<int32_t>(setting_number("ramp_stops", 2.0));
    const PackedFloat32Array ramp = settings_.has("ramp")
                                        ? static_cast<PackedFloat32Array>(settings_.get("ramp", PackedFloat32Array()))
                                        : PackedFloat32Array();
    if (ramp.size() < static_cast<int64_t>(stops) * 4) {
        return;
    }
    const Array low = ramp_byte(ramp, 0);
    const Array high = ramp_byte(ramp, (stops - 1) * 4);
    const PackedByteArray data = strip_->get_data();
    const int64_t cells = static_cast<int64_t>(data.size() / 4);
    const int64_t stride = std::max<int64_t>(1, cells / 4096);
    int64_t total = 0;
    int64_t at_low = 0;
    int64_t at_high = 0;
    for (int64_t index = 0; index < cells; index += stride) {
        const int64_t offset = index * 4;
        ++total;
        if (data[offset] == static_cast<int64_t>(low[0]) &&
            data[offset + 1] == static_cast<int64_t>(low[1]) &&
            data[offset + 2] == static_cast<int64_t>(low[2])) {
            ++at_low;
        } else if (data[offset] == static_cast<int64_t>(high[0]) &&
                   data[offset + 1] == static_cast<int64_t>(high[1]) &&
                   data[offset + 2] == static_cast<int64_t>(high[2])) {
            ++at_high;
        }
    }
    if (total == 0) {
        return;
    }
    flat_low_ = static_cast<double>(at_low) / static_cast<double>(total);
    flat_high_ = static_cast<double>(at_high) / static_cast<double>(total);
}

// One ramp stop as the RGBA bytes the generator writes, posterize included, so the
// comparison is against what is actually on screen.
Array LiquidTextureLab::ramp_byte(const PackedFloat32Array& ramp, int32_t offset) const {
    const int32_t levels = static_cast<int32_t>(setting_number("posterize", 0.0));
    Array out;
    for (int32_t channel = 0; channel < 4; ++channel) {
        double value = std::clamp(static_cast<double>(ramp[offset + channel]), 0.0, 1.0);
        if (levels > 1 && channel < 3) {
            value = std::round(value * static_cast<double>(levels - 1)) /
                    static_cast<double>(levels - 1);
        }
        out.push_back(static_cast<int64_t>(std::round(value * 255.0)));
    }
    return out;
}

void LiquidTextureLab::report_status() {
    if (status_ == nullptr) {
        return;
    }
    const Dictionary described = described_.is_empty() ? LiquidTextureGen::describe(settings_)
                                                       : described_;
    const String style = settings_.has("style") ? static_cast<String>(settings_.get("style", "?"))
                                                : String("?");
    const int64_t resolution = static_cast<int64_t>(described.get("resolution", 0));
    String text = style + String("  ") + String::num_int64(resolution) + String("x") +
                  String::num_int64(resolution) + String("  ") +
                  String::num_int64(static_cast<int64_t>(described.get("strip_frames", 0))) +
                  String(" frames (strip ") +
                  String::num_int64(static_cast<int64_t>(described.get("strip_width", 0))) + String("x") +
                  String::num_int64(static_cast<int64_t>(described.get("strip_height", 0))) + String(")") +
                  (looped_ ? String("  loop") : String("  no loop")) + String("  ") +
                  String::num(last_ms_, 1) + String(" ms\nflat top ") +
                  String::num(flat_high_ * 100.0, 1) + String("%   flat bottom ") +
                  String::num(flat_low_ * 100.0, 1) + String("%");
    status_->set_text(text);
}
