// The stuck clock's own report: see vk_mob_steer_internal.hpp. Split out of
// vk_mob_steer.cpp when that file passed the line cap.

#include "src/client/mobs/vk_mob_steer.hpp"
#include "src/client/mobs/vk_mob_steer_internal.hpp"

#include "src/client/mobs/vk_mob_body.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace steer {

void stuck_report(const MobBody& body, const VoxelEngine::ChunkMap& map,
                  const farlands::Vec3& feet) {
    if (body.route_at >= body.route.size()) return;
    const Vec3& w = body.route[body.route_at];
    const Vec3 dir = flat_dir(w, feet);
    const CollisionResolver r = resolver_for(map);
    const Vec3 vel = body.sim.get_velocity();
    const float body_h = body.sim.body_size().y;
    // The sim's own question, asked the sim's way: the real body box, the wish as
    // motion, the body's own step height. `simblk` says whether the world the sim
    // resolves agrees with the probes above -- a 0 there with speed ~0 means the
    // wish is being eaten somewhere between here and `accumulate_and_tick`.
    const CollisionResolver::CollisionResult sim_probe = r.resolve(
        feet, Vec3{body.wish.x * 0.1f, 0.0f, body.wish.z * 0.1f}, body.sim.body_size(),
        body.attributes != nullptr ? body.attributes->step_height : 0.0f);
    char buf[448];
    std::snprintf(buf, sizeof(buf),
                  "STUCK %s#%d at=(%.2f,%.2f,%.2f) w=(%.2f,%.2f,%.2f) cell=%zu/%zu "
                  "dir=(%.2f,%.2f) speed=%.3f wish=(%.2f,%.2f) gap=%.2f blocked=%d "
                  "climbable=%d stands=%d floor_under=%d hop=%d floor=%d simblk=%d",
                  body.name.c_str(), body.uid, static_cast<double>(feet.x),
                  static_cast<double>(feet.y), static_cast<double>(feet.z),
                  static_cast<double>(w.x), static_cast<double>(w.y),
                  static_cast<double>(w.z), body.route_at, body.route.size(),
                  static_cast<double>(dir.x), static_cast<double>(dir.z),
                  std::hypot(static_cast<double>(vel.x), static_cast<double>(vel.z)),
                  static_cast<double>(body.wish.x), static_cast<double>(body.wish.z),
                  static_cast<double>(flat_gap(w, feet)),
                  blocked(dir, feet, kStepProbe, body_h, r) ? 1 : 0,
                  climbable(dir, feet, body_h, r) ? 1 : 0,
                  stands_after(dir, feet, kStepProbe, body_h, r) ? 1 : 0,
                  has_floor_under(w, r) ? 1 : 0, hop_ahead(w, feet) ? 1 : 0,
                  body.sim.is_on_floor() ? 1 : 0,
                  (sim_probe.collided_x || sim_probe.collided_z) ? 1 : 0);
    nav_trace::say(buf);
    // The columns the probes just asked about, as the solid y-levels the body
    // would stand in: `ocol` its own, `tcol` the waypoint's. A climb that reads
    // climbable=0 with a solid at feet+2 over the START column is a ceiling the
    // jump arc cannot clear -- nav checks the destination fits, not the transit.
    char ocol[48], tcol[48];
    const auto col_ids = [&](char* out, size_t cap, int32_t cx, int32_t cz) {
        size_t n = 0;
        const int32_t y0 = static_cast<int32_t>(std::floor(feet.y));
        for (int32_t y = y0; y <= y0 + 3; ++y) {
            if (!r.is_solid_at(cx, y, cz)) continue;
            n += std::snprintf(out + n, cap - n, "%s%d", n ? "," : "", y);
        }
        if (n == 0) std::snprintf(out, cap, "-");
    };
    col_ids(ocol, sizeof(ocol), static_cast<int32_t>(std::floor(feet.x)),
            static_cast<int32_t>(std::floor(feet.z)));
    col_ids(tcol, sizeof(tcol), cell_x(w), cell_z(w));
    std::snprintf(buf, sizeof(buf), "STUCK-AT %s#%d ocol(%d,%d)=[%s] tcol(%d,%d)=[%s]",
                  body.name.c_str(), body.uid,
                  static_cast<int32_t>(std::floor(feet.x)),
                  static_cast<int32_t>(std::floor(feet.z)), ocol, cell_x(w),
                  cell_z(w), tcol);
    nav_trace::say(buf);
}

} // namespace steer
} // namespace detail
} // namespace vk1
