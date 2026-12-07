#ifndef FARLANDS_GODOT_BINDINGS_NAV_ROUTE_CACHE_HPP
#define FARLANDS_GODOT_BINDINGS_NAV_ROUTE_CACHE_HPP

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>

// The planner's finished routes, for everything that asks for one.
//
// `ChunkManager.poll_paths()` hands back every plan finished since the last call and empties the
// queue as it does, so two callers polling in the same frame take each other's results: a strolling
// goblin would lose its route to the debug overlay, or the overlay its route to the goblin. One
// drain per frame fills this table instead, keyed by job id, and each caller takes only its own.
//
// This was `scripts/nav_routes.gd`, and then a bound `NavRoutes` delegate over it; both are gone.
// It moved here with the goblin port so the body's own claim of a finished plan costs no GDScript
// at all, and the class is bound itself, so a GDScript caller still shares the one drain rather
// than polling the engine's queue a second time.
//
// The table is static state and it holds only std types -- the plan's own numbers and cells. The
// Godot `Dictionary` is built when a caller takes an entry, because a `Dictionary` at static scope
// would be constructed before the engine's interface table exists (see AGENTS.md).
class NavRouteCache : public godot::RefCounted {
    GDCLASS(NavRouteCache, godot::RefCounted)

public:
    // Fills the table from the engine, once per physics frame however many callers ask.
    static void poll(godot::Node* chunk_manager);
    // The finished plan for `job`, or an empty Dictionary while it is still running. Taking one
    // removes it: a route is collected once.
    static godot::Dictionary take(int32_t job);

protected:
    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_NAV_ROUTE_CACHE_HPP
