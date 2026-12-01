extends RefCounted
## The planner's finished routes, for everything that asks for one.
##
## `ChunkManager.poll_paths()` hands back every plan finished since the last call and
## empties the queue as it does, so two callers polling in the same frame take each
## other's results: a strolling goblin would lose its route to the debug overlay, or
## the overlay its route to the goblin. One drain per frame fills this table instead,
## keyed by job id, and each caller takes only its own.
##
## The table itself moved into the extension with the body's port
## (`NavRouteCache`, `src/godot_bindings/nav_route_cache.cpp`): a body claiming its own
## plan is the hot caller, and it now costs no GDScript. This class is the delegate the
## debug overlay and the pose tools call, so they share that one table rather than
## draining the engine's queue a second time.

## Fill the table from the engine, once per physics frame however many callers ask.
static func poll(chunk_manager: Node) -> void:
	NavRouteCache.poll(chunk_manager)


## The finished plan for `job`, or an empty dictionary while it is still running.
## Taking one removes it: a route is collected once.
static func take(job: int) -> Dictionary:
	return NavRouteCache.take(job)
