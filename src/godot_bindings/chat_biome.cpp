// /locatebiome's walk, off the frame. A probe is a whole column's climate and surface
// (~0.3 ms) and a far answer is thousands of them, so the search gets a generator of its
// own from the engine and a thread, and answers into the chat when it lands instead of
// freezing the frame it was typed on. One at a time, so two answers cannot arrive out of
// order.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/classes/time.hpp>

using namespace godot;
namespace detail = chat_detail;

void Chat::start_biome_search(Node* manager, const String& biome_name, int32_t cx, int32_t cz,
                              int32_t radius) {
    if (search_worker_.joinable()) {
        add_message(String("Still looking for ") + search_name_ + String(" - one at a time."),
                    detail::color_error(), detail::no_spot(), String());
        return;
    }
    RefCounted* raw = Object::cast_to<RefCounted>(manager->call("make_biome_search"));
    if (raw == nullptr) {
        // A DLL without the search object: the same answer, asked for on the frame.
        const Dictionary result = manager->call("find_biome", biome_name, cx, cz, radius);
        report_biome_search(result, biome_name, radius);
        return;
    }
    Ref<RefCounted> search(raw);
    search_name_ = biome_name;
    search_radius_ = radius;
    search_ = search;
    search_started_usec_ = Time::get_singleton()->get_ticks_usec();
    search_result_ = Dictionary();
    search_running_.store(true);
    // The search only reads its own generator: no scene tree, no world state.
    search_worker_ = std::thread([this, search, biome_name, cx, cz, radius]() {
        const Dictionary result = search->call("find", biome_name, cx, cz, radius);
        const std::lock_guard<std::mutex> lock(search_mutex_);
        search_result_ = result;
        search_running_.store(false);
    });
    search_line_ = String("Looking for the nearest ") + biome_name + String("...");
    add_message(search_line_, detail::color_system(), detail::no_spot(), String());
}

void Chat::poll_biome_search() {
    if (!search_worker_.joinable() || search_running_.load()) {
        return;
    }
    search_worker_.join();
    Dictionary result;
    {
        const std::lock_guard<std::mutex> lock(search_mutex_);
        result = search_result_;
    }
    const String biome_name = search_name_;
    const int32_t radius = search_radius_;
    search_ = Ref<RefCounted>();
    search_result_ = Dictionary();
    report_biome_search(result, biome_name, radius);
}

void Chat::stop_biome_search() {
    if (!search_worker_.joinable()) {
        return;
    }
    // Every probe checks the flag, so this waits a fraction of one probe rather than the
    // rest of the walk. The search owns its generator, so abandoning it is free.
    if (search_.is_valid()) {
        search_->call("cancel");
    }
    search_worker_.join();
    search_ = Ref<RefCounted>();
    search_result_ = Dictionary();
    search_running_.store(false);
}

void Chat::report_biome_search(const Dictionary& result, const String& biome_name,
                               int32_t radius) {
    String text;
    Color color = detail::color_success();
    Vector3 spot = detail::no_spot();
    if (static_cast<bool>(result.get("found", false))) {
        spot = Vector3(static_cast<double>(result.get("x", 0.0)),
                       static_cast<double>(result.get("y", 0.0)),
                       static_cast<double>(result.get("z", 0.0)));
        text = String("The nearest ") + biome_name + String(" is at (") +
               String::num_int64(static_cast<int64_t>(spot.x)) + String(", ") +
               String::num_int64(static_cast<int64_t>(spot.y)) + String(", ") +
               String::num_int64(static_cast<int64_t>(spot.z)) +
               String("). Click to teleport.");
    } else {
        if (static_cast<bool>(result.get("gave_up", false))) {
            // The walk stopped at its probe budget rather than the radius: there may be one
            // further out, so the answer says how far it looked.
            text = String("Could not find ") + biome_name +
                   String(" nearby - the search gave up after ") +
                   String::num_int64(static_cast<int64_t>(result.get("searched", 0))) +
                   String(" blocks.");
        } else {
            text = String("Could not find ") + biome_name + String(" within ") +
                   String::num_int64(radius) + String(" blocks.");
        }
        color = detail::color_error();
    }
    replace_announcement(text, color, spot);
}

// The announcement line becomes the answer. A line that /clearchat or the history cap took
// away while the search ran cannot be brought back, and the answer is posted instead.
void Chat::replace_announcement(const String& text, const Color& color, const Vector3& spot) {
    const String announcement = search_line_;
    search_line_ = String();
    if (!announcement.is_empty()) {
        for (int i = messages_.size() - 1; i >= 0; --i) {
            const Dictionary message = messages_[i];
            if (static_cast<String>(message["text"]) == announcement) {
                Dictionary replacement;
                replacement["text"] = text;
                replacement["color"] = color;
                replacement["spot"] = spot;
                replacement["copy"] = String();
                messages_[i] = replacement;
                scroll_offset_ = 0.0;
                queue_redraw();
                return;
            }
        }
    }
    add_message(text, color, spot, String());
}
