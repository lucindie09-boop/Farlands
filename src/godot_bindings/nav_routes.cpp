#include "godot_bindings/nav_routes.hpp"

#include "godot_bindings/nav_route_cache.hpp"

using namespace godot;

void NavRoutes::_bind_methods() {
    ClassDB::bind_static_method("NavRoutes", D_METHOD("poll", "chunk_manager"),
                                &NavRoutes::poll);
    ClassDB::bind_static_method("NavRoutes", D_METHOD("take", "job"), &NavRoutes::take);
}

void NavRoutes::poll(Node* chunk_manager) {
    NavRouteCache::poll(chunk_manager);
}

Dictionary NavRoutes::take(int32_t job) {
    return NavRouteCache::take(job);
}
