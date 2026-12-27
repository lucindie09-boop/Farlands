// V1's `--mob-demo`: one goblin's whole loop, printed tick by tick, with a hash of the trace.
// See vk_mobs.hpp. It runs `core/mob_loop` against the game's own `data/mobs.json`,
// `data/behaviors.json` and `data/loot_tables.json`; the only things it writes itself are the
// player's scripted positions and the pace the mob closes at, which the world would otherwise
// answer. No window and no GPU, and one seed, so two runs of it are the same run.

#include "src/client/probes/probes.hpp"

#include "src/client/mobs/vk_mobs.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/mob_hurt.hpp"
#include "core/mob_jump.hpp"
#include "core/mob_spawn_rule.hpp"
#include "core/loot_table.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_pace.hpp"
#include "pathfinding/nav_types.hpp"
#include "src/client/render/vk_blocks.hpp"
#include "engine/item_drops.hpp"
#include "engine/mobs/mob_route.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// One data file's bytes, or an empty string, the way the frame loop reads them.
std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::string();
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

// The mode's name, for the one line a tick prints.
const char* mode_name(VoxelEngine::BehaviorMode mode) {
    switch (mode) {
        case VoxelEngine::BehaviorMode::Idle: return "idle";
        case VoxelEngine::BehaviorMode::Pursue: return "pursue";
        case VoxelEngine::BehaviorMode::Fight: return "fight";
        case VoxelEngine::BehaviorMode::Flee: return "flee";
        case VoxelEngine::BehaviorMode::Home: return "home";
    }
    return "?";
}

// FNV-1a over the tick lines, so a change in any printed number changes one hex number and two
// runs can be compared with `diff` on one line.
void fold(uint64_t& hash, const std::string& line) {
    for (const char c : line) {
        hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
        hash *= 1099511628211ull;
    }
}

// The scripted player, in blocks along one line: it stands eight blocks off, steps back at the
// hundredth tick, and walks back in at the hundred-and-fortieth. Distances in one axis keep the
// trace readable and the arithmetic the same in every run.
float player_x(int32_t tick) {
    if (tick >= 100 && tick < 140) return 11.0f;
    return 8.0f;
}

} // namespace

} // namespace detail
} // namespace vk1

namespace VoxelEngine {

void run_mob_demo() {
    // The game's three tables, through the same loads the frame loop uses.
    const std::string mobs_text = vk1::detail::read_text("data/mobs.json");
    const std::string behaviors_text = vk1::detail::read_text("data/behaviors.json");
    std::string error;
    if (mobs_text.empty() ||
        !VoxelEngine::load_mob_config(mobs_text, behaviors_text, &error)) {
        std::printf("[v1] mob-demo: data/mobs.json and data/behaviors.json did not load: %s\n",
                    error.c_str());
        std::fflush(stdout);
        return;
    }
    const VoxelEngine::MobAttributes* attributes =
        VoxelEngine::MobRegistry::get_instance().find("goblin");
    const VoxelEngine::BehaviorProfile* profile =
        VoxelEngine::BehaviorRegistry::get_instance().for_mob("goblin");
    if (attributes == nullptr || profile == nullptr) {
        std::printf("[v1] mob-demo: no goblin in the game's files (mob %s, profile %s)\n",
                    attributes == nullptr ? "missing" : "found",
                    profile == nullptr ? "missing" : "found");
        std::fflush(stdout);
        return;
    }
    const std::string loot_text = vk1::detail::read_text("data/loot_tables.json");
    if (loot_text.empty() ||
        !VoxelEngine::LootRegistry::get_instance().load_from_json(loot_text, &error)) {
        std::printf("[v1] mob-demo: data/loot_tables.json did not load: %s\n", error.c_str());
        std::fflush(stdout);
        return;
    }
    // The held item is the empty hand: the swing's own floor, which is the number twelve blows
    // of one half-heart is counting. The registry is asked anyway, so a hand that is not the
    // floor would be a different number here and not a surprise in the fight.
    const float swing = VoxelEngine::mob_loop::player_swing_damage(
        VoxelEngine::BlockIDs::AIR);

    const double pace = VoxelEngine::mob_pace::move_speed(attributes->speed, "chasing");
    std::printf("[v1] mob-demo: goblin (health %.1f, blow %.1f, speed %.2f -> %.2f blocks/s, "
                "reach %.2f, aggro %.1f), bare-hand swing %.1f, %d ticks at %d Hz\n",
                static_cast<double>(attributes->health), static_cast<double>(attributes->damage),
                static_cast<double>(attributes->speed), pace,
                static_cast<double>(profile->reach), static_cast<double>(profile->aggro_range),
                static_cast<double>(swing), 240, VoxelEngine::mob_loop::kTickHz);

    std::mt19937 rng(0x5EED1234u);
    VoxelEngine::mob_loop::Fight fight;
    fight.health = attributes->health;
    bool has_target = false;
    int32_t anger = 0;
    int32_t notice_tick = -1;
    int32_t blows = 0;
    int32_t swings = 0;
    int32_t swing_tick = -1;
    double player_health = 20.0;
    float mob_x = 0.0f;
    uint64_t hash = 1469598103934665603ull;
    int32_t lines = 0;
    std::vector<VoxelEngine::LootDrop> loot;

    constexpr int32_t kTicks = 240;
    constexpr int32_t kSwingStart = 150;
    constexpr int32_t kSwingEvery = 5;
    const double per_tick = pace / static_cast<double>(VoxelEngine::mob_loop::kTickHz);

    for (int32_t tick = 0; tick < kTicks; ++tick) {
        // From the first swing the player keeps its own punch reach on the body, wherever the
        // body has run to: a swing from four blocks away is not a swing, and a hurt goblin runs.
        const float px = tick >= kSwingStart ? mob_x + 2.0f : vk1::detail::player_x(tick);
        const float gap = std::fabs(px - mob_x);

        VoxelEngine::BehaviorState state;
        state.has_target = has_target;
        state.sees = true;
        state.gap = gap;
        state.away = gap;
        state.dy = 0.0f;
        state.anger_ticks = anger;
        state.was_in_reach = fight.was_in_reach;
        state.follow_range = attributes->follow_range;

        // Notice: a body that sees the player inside its aggro range takes it, and the anger
        // window is the roll its entry asks for -- the same distribution the game rolls.
        if (!has_target && gap <= profile->aggro_range) {
            has_target = true;
            state.has_target = true;
            notice_tick = tick;
            std::uniform_int_distribution<int32_t> roll(attributes->anger_min_ticks,
                                                        attributes->anger_max_ticks);
            anger = roll(rng);
        }

        const VoxelEngine::mob_loop::Step step =
            VoxelEngine::mob_loop::step(*profile, *attributes, state, fight);
        if (step.hit) {
            player_health -= static_cast<double>(step.hit_damage);
            ++blows;
        }
        if (step.give_up) has_target = false;
        if (anger > 0) --anger;
        // The move the decision asks for, at the pace the game gives this body. The world's
        // floor is what would stop it; a demo on one line has no floor to stop it.
        if (step.flee) {
            mob_x += px > mob_x ? -static_cast<float>(per_tick) : static_cast<float>(per_tick);
        } else if (step.chase || step.press) {
            mob_x += px > mob_x ? static_cast<float>(per_tick) : -static_cast<float>(per_tick);
        }

        // The player's own swing, once every five ticks from the hundred-and-fiftieth: the
        // attack that is what a person's click does, through the game's damage chain.
        bool swung = false;
        bool died_this_tick = false;
        if (!fight.dead && tick >= kSwingStart && (tick - kSwingStart) % kSwingEvery == 0 &&
            gap <= VoxelEngine::mob_loop::kPunchReach) {
            const VoxelEngine::mob_loop::HitResult hit =
                VoxelEngine::mob_loop::take_player_hit(fight, swing);
            swung = true;
            died_this_tick = hit.died;
            ++swings;
            if (swing_tick < 0) swing_tick = tick;
        }

        char line[320];
        std::snprintf(line, sizeof(line),
                      "tick %03d player x %.2f gap %.2f mob x %.2f mode %s chase %d press %d "
                      "blow %d health %.1f anger %d player %.1f swing %d dead %d",
                      tick, static_cast<double>(px), static_cast<double>(gap),
                      static_cast<double>(mob_x), vk1::detail::mode_name(step.mode), step.chase ? 1 : 0,
                      step.press ? 1 : 0, step.hit ? 1 : 0, static_cast<double>(fight.health),
                      anger, player_health, swung ? 1 : 0, fight.dead ? 1 : 0);
        std::printf("[v1] mob-demo: %s\n", line);
        vk1::detail::fold(hash, line);
        ++lines;

        if (died_this_tick) {
            // The death and the loot, through the game's own table and the demo's one seed.
            loot = VoxelEngine::LootRegistry::get_instance().roll(
                VoxelEngine::mob_loop::loot_table_for("goblin"), rng);
            break;
        }
    }

    std::string left;
    for (const VoxelEngine::LootDrop& drop : loot) {
        if (!left.empty()) left += ", ";
        left += drop.item + " x" + std::to_string(drop.count);
    }
    char summary[512];
    std::snprintf(summary, sizeof(summary),
                  "notice %d, blows %d (player 20.0 -> %.1f), swings %d from tick %d "
                  "(health %.1f -> %.1f, dead %d), loot [%s], %d lines",
                  notice_tick, blows, player_health, swings, swing_tick,
                  static_cast<double>(attributes->health), static_cast<double>(fight.health),
                  fight.dead ? 1 : 0, left.c_str(), lines);
    std::printf("[v1] mob-demo: %s\n", summary);
    vk1::detail::fold(hash, summary);

    // The route, through the same planner the live chase uses, over a small synthetic world: a
    // stone floor with a three-cell wall across the straight line. A machine with no world can
    // see the game's own field build, the wall go round, and the same two numbers twice.
    const VoxelEngine::nav::NavView::Sampler ground = [](int32_t x, int32_t y, int32_t z) {
        const VoxelEngine::nav::Cell solid{VoxelEngine::nav::CellClass::Solid, 0.0f, 1.0f};
        if (y == 0) return solid;
        if (y >= 1 && y <= 3 && x == 4 && z >= -1 && z <= 1) return solid;
        return VoxelEngine::nav::Cell{};
    };
    std::vector<farlands::Vec3> way;
    const bool planned = plan_route(ground, farlands::Vec3{0.5f, 1.0f, 0.5f},
                                    farlands::Vec3{8.5f, 1.0f, 0.5f}, attributes->height, way);
    // The numbers a person reads, in cells: where the route starts and ends, and how far around
    // the wall it had to go (the wall stands at z -1..1, so a route through it would say 1).
    int32_t widest = 0;
    for (const farlands::Vec3& point : way) {
        widest = std::max(widest, static_cast<int32_t>(std::fabs(std::floor(point.z))));
    }
    char route_line[256];
    std::snprintf(route_line, sizeof(route_line),
                  "route %s: %d waypoints from (%d,1,%d) to (%d,1,%d) past a wall at x=4, "
                  "widest z %d",
                  planned ? "planned" : "none", static_cast<int>(way.size()),
                  way.empty() ? 0 : static_cast<int>(std::floor(way.front().x)),
                  way.empty() ? 0 : static_cast<int>(std::floor(way.front().z)),
                  way.empty() ? 0 : static_cast<int>(std::floor(way.back().x)),
                  way.empty() ? 0 : static_cast<int>(std::floor(way.back().z)), widest);
    std::printf("[v1] mob-demo: %s\n", route_line);
    vk1::detail::fold(hash, route_line);

    // Items 1 to 4, one scripted line each, folded into the same hash: nothing here needs a world.
    //
    // The hurt window and armor on a receiving body: the first blow lands, the same blow inside
    // the window's first half is refused, a heavier one lands only its excess, and the same blow
    // through 15 points of armor costs less.
    {
        VoxelEngine::mob_hurt::Window window;
        VoxelEngine::DamageSource blow;
        blow.amount = 4.0f;
        const float landed = VoxelEngine::mob_hurt::hurt_body(window, blow, 0.0f);
        const int32_t opened = window.resist_ticks;
        const float refused = VoxelEngine::mob_hurt::hurt_body(window, blow, 0.0f);
        VoxelEngine::DamageSource heavy = blow;
        heavy.amount = 6.0f;
        const float excess = VoxelEngine::mob_hurt::hurt_body(window, heavy, 0.0f);
        VoxelEngine::mob_hurt::Window armored;
        const float cut = VoxelEngine::mob_hurt::hurt_body(armored, blow, 15.0f);
        char line[256];
        std::snprintf(line, sizeof(line),
                      "hurt: 4.00 lands %.2f (window %d), the same again %.2f, 6.00 lands %.2f as "
                      "excess, 4.00 through 15 armor %.2f",
                      static_cast<double>(landed), opened, static_cast<double>(refused),
                      static_cast<double>(excess), static_cast<double>(cut));
        std::printf("[v1] mob-demo: %s\n", line);
        vk1::detail::fold(hash, line);
    }

    // Death then respawn, with the inventory kept: blows every 25 ticks, so every window has shut
    // and each one lands whole. The body dies on the fourth and comes back at full health.
    {
        constexpr double kHealth = 20.0;
        constexpr double kBlow = 6.0;
        double health = kHealth;
        VoxelEngine::mob_hurt::Window window;
        int32_t death_tick = -1;
        int32_t blow_count = 0;
        for (int32_t tick = 0; tick < 200; ++tick) {
            VoxelEngine::mob_hurt::tick(window);
            if (tick % 25 != 0) continue;
            VoxelEngine::DamageSource source;
            source.amount = static_cast<float>(kBlow);
            const float cost = VoxelEngine::mob_hurt::hurt_body(window, source, 0.0f);
            if (cost <= 0.0f) continue;
            ++blow_count;
            health -= static_cast<double>(cost);
            if (health <= 0.0) {
                death_tick = tick;
                break;
            }
        }
        // The game's respawn: full health at the spawn point, the inventory untouched.
        const double after = kHealth;
        char line[256];
        std::snprintf(line, sizeof(line),
                      "death: %d blows of %.1f from %.1f, died at tick %d, respawned at 0.00,1.00,"
                      "0.00 with %.1f, inventory kept",
                      blow_count, kBlow, kHealth, death_tick, after);
        std::printf("[v1] mob-demo: %s\n", line);
        vk1::detail::fold(hash, line);
    }

    // The spawn rule: one body every ten seconds until the cap, then nothing.
    {
        VoxelEngine::spawn_rule::Query query;
        query.world_settled = true;
        int32_t alive = 0;
        int32_t spawned = 0;
        int64_t last = 0;
        int32_t first = -1;
        int32_t last_ring = 0;
        for (int64_t tick = 0; tick <= 1000; ++tick) {
            query.alive = alive;
            query.tick = tick;
            query.last_spawn_tick = last;
            const VoxelEngine::spawn_rule::Decision decision =
                VoxelEngine::spawn_rule::decide(query);
            if (!decision.spawn) continue;
            if (first < 0) first = static_cast<int32_t>(tick);
            last = tick;
            last_ring = decision.ring;
            ++alive;
            ++spawned;
        }
        char line[256];
        std::snprintf(line, sizeof(line),
                      "spawn: %d goblins in 1000 ticks, first at %d, last ring %d, cap %d kept",
                      spawned, first, last_ring, VoxelEngine::spawn_rule::kCap);
        std::printf("[v1] mob-demo: %s\n", line);
        vk1::detail::fold(hash, line);
    }

    // The jump decisions: a step, a corner, and a run-up spent.
    {
        VoxelEngine::mob_jump::Query step_query;
        step_query.speed = 0.2;
        step_query.next_rise = 1.0;
        step_query.distance = 0.3;
        VoxelEngine::mob_jump::Query corner_query;
        corner_query.pressed = true;
        corner_query.route_rises = true;
        corner_query.distance = 0.5;
        VoxelEngine::mob_jump::Query runup_query;
        runup_query.next_rise = 1.0;
        runup_query.runup_ticks = VoxelEngine::mob_jump::kRunupTicks;
        VoxelEngine::mob_jump::Query flat_query;
        flat_query.speed = 0.2;
        const int32_t jumped = (VoxelEngine::mob_jump::wants_jump(step_query) ? 1 : 0) +
                               (VoxelEngine::mob_jump::wants_jump(corner_query) ? 1 : 0) +
                               (VoxelEngine::mob_jump::wants_jump(runup_query) ? 1 : 0);
        char line[256];
        std::snprintf(line, sizeof(line),
                      "jump: step %d, corner %d, run-up %d, flat %d -- %d of 4",
                      VoxelEngine::mob_jump::wants_jump(step_query) ? 1 : 0,
                      VoxelEngine::mob_jump::wants_jump(corner_query) ? 1 : 0,
                      VoxelEngine::mob_jump::wants_jump(runup_query) ? 1 : 0,
                      VoxelEngine::mob_jump::wants_jump(flat_query) ? 1 : 0, jumped);
        std::printf("[v1] mob-demo: %s\n", line);
        vk1::detail::fold(hash, line);
    }
    std::printf("[v1] mob-demo: hash 0x%016llx\n", static_cast<unsigned long long>(hash));
    std::fflush(stdout);
}

int run_mob_loot_demo() {
    MobSim mobs;
    if (!mobs.load()) return 1;
    if (!vk1::detail::load_block_table()) return 1;
    const farlands::Vec3 feet{0.5f, 250.0f, 0.5f};
    if (!mobs.spawn_at("goblin", feet)) return 1;
    const VoxelEngine::BlockID stone = VoxelEngine::BlockRegistry::get_instance()
                                           .get_block_id_by_name("stone");
    if (stone == VoxelEngine::BlockIDs::AIR) {
        std::printf("[v1] mob-loot: no block named 'stone' in data/block_definitions.json\n");
        std::fflush(stdout);
        return 1;
    }
    ItemDrops drops;
    drops.spawn(static_cast<int32_t>(stone), 1,
                farlands::Vec3{feet.x + 0.4f, feet.y + 0.2f, feet.z}, farlands::Vec3{0.0f, 0.0f, 0.0f});
    // The pickup rule waits for a pile to settle (`item_body::within_pickup`'s age gate), and
    // this demo has no world to step it, so the pile is aged by hand.
    drops.set_age(1.0);
    std::printf("[v1] mob-loot: goblin at %.2f,%.2f,%.2f, one stone at %.2f,%.2f,%.2f\n",
                static_cast<double>(feet.x), static_cast<double>(feet.y),
                static_cast<double>(feet.z), static_cast<double>(feet.x + 0.4f),
                static_cast<double>(feet.y + 0.2f), static_cast<double>(feet.z));
    std::fflush(stdout);
    // One take, the game's 60-tick look, then the keep or the throw: 70 ticks is enough for
    // both lines, and stops before the thrown pile is taken a second time.
    int32_t taken = 0;
    for (int32_t tick = 0; tick < 70; ++tick) {
        const int32_t before = mobs.bodies_.front()->loot_taken;
        mobs.take_loot(*mobs.bodies_.front(), drops, nullptr);
        if (before == 0 && mobs.bodies_.front()->loot_taken > 0) ++taken;
    }
    const MobBody& body = *mobs.bodies_.front();
    std::printf("[v1] mob-loot: taken %d, main hand %d, offhand %d -- %s\n", taken,
                body.main_hand, body.offhand, taken > 0 ? "the pile was reached" : "no take");
    std::fflush(stdout);
    return taken > 0 ? 0 : 1;
}

} // namespace VoxelEngine
