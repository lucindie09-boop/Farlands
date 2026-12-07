#ifndef FARLANDS_GODOT_BINDINGS_NAV_ROUTES_HPP
#define FARLANDS_GODOT_BINDINGS_NAV_ROUTES_HPP

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>

// The planner's finished routes, for the debug tools that ask for one (`PoseCloneDebug`'s path
// overlay, and any script that still wants the table by name).
//
// This is the two-function delegate `scripts/nav_routes.gd` was, and it delegates to the same
// table the bodies drain (`NavRouteCache`): one drain per physics frame, keyed by job id, so the
// walking goblins and the overlay cannot take each other's results. The class exists so a caller
// can name it from GDScript without a script resource; the C++ callers use NavRouteCache directly.
class NavRoutes : public godot::RefCounted {
    GDCLASS(NavRoutes, godot::RefCounted)

public:
    // Fill the table from the engine, once per physics frame however many callers ask.
    static void poll(godot::Node* chunk_manager);
    // The finished plan for `job`, or an empty Dictionary while it is still running. Taking one
    // removes it: a route is collected once.
    static godot::Dictionary take(int32_t job);

protected:
    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_NAV_ROUTES_HPP
