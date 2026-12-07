#ifndef FARLANDS_GODOT_BINDINGS_VARIANT_UTIL_HPP
#define FARLANDS_GODOT_BINDINGS_VARIANT_UTIL_HPP

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/variant.hpp>

// A node, as a Variant.
//
// `Variant(node)` is a trap. godot-cpp offers BOTH `Variant(const Object*)` and
// `Variant(bool)`, and a `T*` converts to `bool` more cheaply than to
// `const Object*`, so a node stored into a Variant that way becomes `true` — with
// no error, no warning and no cast to find in the code. Every position that takes
// a Variant has the same hole: a Dictionary or Array element, `.append`,
// `set_meta`, `Callable::bind`, `.call`, `emit_signal`, and a `Variant` parameter
// of one of our own helpers. The settings page was one long run of it: every
// row's control was `true`, so rows had no widget and the crosshair area crashed
// on the first one it touched.
//
// This takes a `const Object*` exactly, so the pointer overload is the only
// candidate that can be chosen. A derived pointer is fine: the static_cast to the
// base is what the `const Object*` overload then matches exactly.
//
// Use it everywhere a node goes into a Variant:
//
//     dict["row"] = as_variant(button);
//     rows.append(as_variant(control));
//     box->set_meta("slider", as_variant(slider));
//     callable_mp(this, &S::on_pressed).bind(as_variant(button));
//     menu_row("GUI Scale", as_variant(scale_button), undo);
template <typename T>
inline godot::Variant as_variant(T* object) {
    return godot::Variant(static_cast<const godot::Object*>(object));
}

#endif  // FARLANDS_GODOT_BINDINGS_VARIANT_UTIL_HPP
