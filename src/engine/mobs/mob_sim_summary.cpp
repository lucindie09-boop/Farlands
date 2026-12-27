// The run's own line about the bodies: the crowd's sleep numbers, one line a body, the
// navigation trace's route report and the rig line the goblin's parsed model lets a run
// print. Split out of `vk_mobs_model.cpp` when the sim moved into the engine-free core --
// the report reads only sim state and the model the draw side lends it.

#include "engine/mobs/mob_sim.hpp"

#include "core/mob_rig.hpp"
#include "core/obj_model.hpp"
#include "engine/mobs/nav_trace.hpp"

#include <cmath>
#include <cstdio>

namespace VoxelEngine {
namespace {

constexpr double kDegreesPerRadian = 57.29577951308232;
double degrees_of(double radians) { return radians * kDegreesPerRadian; }

} // namespace

void MobSim::print_summary(const VoxelEngine::obj::Model* model) const {
    if (bodies_.empty()) return;
    // The crowd's own line: how many the sleep policy parked, and how many carry a torch. A run
    // that summoned eight bodies and parked none would otherwise read as a crowd that never slept.
    std::printf("[v1] crowd: %d of %d asleep, %d torches carried, %d route answers this frame\n",
                asleep_count(), static_cast<int>(bodies_.size()), torches_now_, route_drained_);
    std::fflush(stdout);
    int32_t body_index = 0;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        const farlands::Vec3 at = body->sim.get_position();
        std::printf("[v1] mob: %s is %.2f blocks from %.2f,%.2f,%.2f, standing at "
                    "%.2f,%.2f,%.2f (%s)\n",
                    body->name.c_str(), body->walked, static_cast<double>(body->spawn.x),
                    static_cast<double>(body->spawn.y), static_cast<double>(body->spawn.z),
                    static_cast<double>(at.x), static_cast<double>(at.y),
                    static_cast<double>(at.z),
                    body->sim.is_on_floor() ? "on the floor" : "not on the floor");
        // The navigation trace: the route this body still has, the cell its head is in, and how
        // long it has stood in the cell it is in. `route_at` is the waypoint it is walking to, so
        // what is left is that one and every waypoint after it.
        const size_t walked_cells = body->route_at < body->route.size() ? body->route_at
                                                                        : body->route.size();
        const int32_t cells_left = static_cast<int32_t>(body->route.size() - walked_cells);
        const bool has_head = cells_left > 0;
        nav_trace::report(body_index, body->name.c_str(), body->state, cells_left, has_head,
                          has_head ? body->route[walked_cells] : farlands::Vec3{},
                          body->giveup.replans, body->giveup.last_reason);
        ++body_index;

        // What the walk did to the parts: the first leg's lowest corner at two moments a quarter
        // cycle apart, so the line is a distance between two poses rather than a claim. The
        // parts are the draw side's: a run with no model (the probes) skips the rig line.
        const VoxelEngine::obj::Part* leg_part = nullptr;
        if (model != nullptr) {
            for (const VoxelEngine::obj::Part& part : model->parts) {
                if (part.name == "leg") {
                    leg_part = &part;
                    break;
                }
            }
        }
        const double leg_degrees = degrees_of(VoxelEngine::mob_rig::leg_angle(body->swing));
        if (leg_part == nullptr || leg_part->triangles.empty()) {
            std::printf("[v1] rig: %s has no 'leg' part to swing\n", body->name.c_str());
            continue;
        }
        // The corner that hangs lowest: the toe the swing moves most.
        farlands::Vec3 toe = leg_part->triangles[0];
        for (const farlands::Vec3& point : leg_part->triangles) {
            if (point.y < toe.y) toe = point;
        }
        const double joint_y = static_cast<double>(leg_part->max.y);
        const double joint_z =
            0.5 * (static_cast<double>(leg_part->min.z) + static_cast<double>(leg_part->max.z));
        VoxelEngine::mob_rig::Swing later = body->swing;
        later.run_time += VoxelEngine::mob_rig::kCycleSeconds / 4.0;
        const auto turned = [joint_y, joint_z](const VoxelEngine::mob_rig::Swing& swing,
                                               const farlands::Vec3& point) {
            return VoxelEngine::mob_rig::turn_about_x(
                point.y, point.z, static_cast<float>(joint_y), static_cast<float>(joint_z),
                VoxelEngine::mob_rig::leg_angle(swing));
        };
        const VoxelEngine::mob_rig::TurnedYZ now = turned(body->swing, toe);
        const VoxelEngine::mob_rig::TurnedYZ after = turned(later, toe);
        std::printf("[v1] rig: walk %.2f of whole (%.2f blocks/s), leg %+.1f deg; the first leg's "
                    "lowest corner moved %.3f blocks between %.3f s (y %.3f, z %.3f) and "
                    "%.3f s (y %.3f, z %.3f)\n",
                    body->swing.amount, body->speed, leg_degrees,
                    static_cast<double>(std::hypot(static_cast<double>(after.y - now.y),
                                                   static_cast<double>(after.z - now.z))),
                    body->swing.run_time, static_cast<double>(now.y), static_cast<double>(now.z),
                    later.run_time, static_cast<double>(after.y), static_cast<double>(after.z));
    }
    std::fflush(stdout);
}

} // namespace VoxelEngine
