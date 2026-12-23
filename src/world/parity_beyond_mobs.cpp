// The mob loop, from world/parity_beyond.hpp.
//
// What runs here is the game's own: `core/mob_loop` for the fight, `core/mob_hurt` for the
// blow's window and armor, `core/mob_spawn_rule` for the cap, `core/mob_jump` for the
// step's decision, `core/mob_pace` for the chase speed and `core/loot_table` for the drop.
// The scenario is `tools/vk/probes/vk_mob_demo.cpp`'s, kept identical so the demo's hash
// and this phase's trace describe one run: a goblin, a scripted player on one line, and
// the player's swings through the same damage chain the click uses.
//
// The mob and loot tables are the game's own `data/mobs.json`, `data/behaviors.json` and
// `data/loot_tables.json`, read the way the demo reads them: both legs run from the
// repository root, where those files live. `load_mob_config` stages and commits, so a
// registry the extension already filled is replaced with the same content, not doubled.
//
// What is NOT here: the route around a wall. `plan_route` is a V1 tool over
// `pathfinding/`; the planner's own probes cover it, and a parity phase that needed a
// nav field would be measuring the field builder, not the mob.

#include "world/parity_beyond_internal.hpp"

#include "core/loot_table.hpp"
#include "core/mob_attributes.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_hurt.hpp"
#include "core/mob_jump.hpp"
#include "core/mob_loop.hpp"
#include "core/mob_pace.hpp"
#include "core/mob_spawn_rule.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace VoxelEngine {
namespace parity_detail {
namespace {

// One data file's bytes, or an empty string -- the same read the demo and the frame loop
// do. Both legs run from the repository root, so `data/` resolves in either process.
std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::string();
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

const char* mode_name(BehaviorMode mode) {
    switch (mode) {
        case BehaviorMode::Idle: return "idle";
        case BehaviorMode::Pursue: return "pursue";
        case BehaviorMode::Fight: return "fight";
        case BehaviorMode::Flee: return "flee";
        case BehaviorMode::Home: return "home";
    }
    return "?";
}

// The scripted player, in blocks along one line: it stands eight blocks off, steps back at
// the hundredth tick, and walks back in at the hundred-and-fortieth. Identical to the
// demo's `player_x`, so the two traces cannot drift apart.
float player_x(int32_t tick) {
    if (tick >= 100 && tick < 140) return 11.0f;
    return 8.0f;
}

void fold_line(uint64_t& hash, const std::string& line) {
    for (const char c : line) {
        hash = block_hash_detail::mix(hash, static_cast<uint64_t>(static_cast<unsigned char>(c)));
    }
}

// The four scripted checks the demo folds into its hash, kept as single lines here: the
// hurt window and armor, death and respawn, the spawn cap and the jump decisions. Every
// number is an integer or a %.2f of a short float chain, so the line reads the same on
// every platform.
void scripted_checks(std::string& out, uint64_t& hash) {
    {
        mob_hurt::Window window;
        DamageSource blow;
        blow.amount = 4.0f;
        const float landed = mob_hurt::hurt_body(window, blow, 0.0f);
        const int32_t opened = window.resist_ticks;
        const float refused = mob_hurt::hurt_body(window, blow, 0.0f);
        DamageSource heavy = blow;
        heavy.amount = 6.0f;
        const float excess = mob_hurt::hurt_body(window, heavy, 0.0f);
        mob_hurt::Window armored;
        const float cut = mob_hurt::hurt_body(armored, blow, 15.0f);
        char line[256];
        std::snprintf(line, sizeof(line),
                      "[parity] mob hurt landed=%.2f window=%d again=%.2f excess=%.2f "
                      "armored=%.2f",
                      static_cast<double>(landed), opened, static_cast<double>(refused),
                      static_cast<double>(excess), static_cast<double>(cut));
        out += line;
        out += '\n';
        fold_line(hash, line);
    }
    {
        constexpr double kHealth = 20.0;
        constexpr double kBlow = 6.0;
        double health = kHealth;
        mob_hurt::Window window;
        int32_t death_tick = -1;
        int32_t blows = 0;
        for (int32_t tick = 0; tick < 200; ++tick) {
            mob_hurt::tick(window);
            if (tick % 25 != 0) continue;
            DamageSource source;
            source.amount = static_cast<float>(kBlow);
            const float cost = mob_hurt::hurt_body(window, source, 0.0f);
            if (cost <= 0.0f) continue;
            ++blows;
            health -= static_cast<double>(cost);
            if (health <= 0.0) {
                death_tick = tick;
                break;
            }
        }
        char line[256];
        std::snprintf(line, sizeof(line),
                      "[parity] mob death blows=%d of=%.1f from=%.1f died=%d respawn=%.1f",
                      blows, kBlow, kHealth, death_tick, kHealth);
        out += line;
        out += '\n';
        fold_line(hash, line);
    }
    {
        spawn_rule::Query query;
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
            const spawn_rule::Decision decision = spawn_rule::decide(query);
            if (!decision.spawn) continue;
            if (first < 0) first = static_cast<int32_t>(tick);
            last = tick;
            last_ring = decision.ring;
            ++alive;
            ++spawned;
        }
        char line[256];
        std::snprintf(line, sizeof(line),
                      "[parity] mob spawn count=%d first=%d last_ring=%d cap=%d",
                      spawned, first, last_ring, spawn_rule::kCap);
        out += line;
        out += '\n';
        fold_line(hash, line);
    }
    {
        mob_jump::Query step_query;
        step_query.speed = 0.2;
        step_query.next_rise = 1.0;
        step_query.distance = 0.3;
        mob_jump::Query corner_query;
        corner_query.pressed = true;
        corner_query.route_rises = true;
        corner_query.distance = 0.5;
        mob_jump::Query runup_query;
        runup_query.next_rise = 1.0;
        runup_query.runup_ticks = mob_jump::kRunupTicks;
        mob_jump::Query flat_query;
        flat_query.speed = 0.2;
        const int32_t jumped = (mob_jump::wants_jump(step_query) ? 1 : 0) +
                               (mob_jump::wants_jump(corner_query) ? 1 : 0) +
                               (mob_jump::wants_jump(runup_query) ? 1 : 0);
        char line[256];
        std::snprintf(line, sizeof(line),
                      "[parity] mob jump step=%d corner=%d runup=%d flat=%d of=4",
                      mob_jump::wants_jump(step_query) ? 1 : 0,
                      mob_jump::wants_jump(corner_query) ? 1 : 0,
                      mob_jump::wants_jump(runup_query) ? 1 : 0,
                      mob_jump::wants_jump(flat_query) ? 1 : 0);
        out += line;
        out += '\n';
        fold_line(hash, line);
    }
}

} // namespace

int32_t mob_phase(std::string& out, BeyondParityReport& report) {
    const std::string mobs_text = read_text("data/mobs.json");
    const std::string behaviors_text = read_text("data/behaviors.json");
    std::string error;
    if (mobs_text.empty() ||
        !load_mob_config(mobs_text, behaviors_text, &error)) {
        add(out, "[parity] mob config=missing detail=%s", error.empty() ? "unreadable" : "parse");
        return 0;
    }
    const MobAttributes* attributes = MobRegistry::get_instance().find("goblin");
    const BehaviorProfile* profile = BehaviorRegistry::get_instance().for_mob("goblin");
    if (attributes == nullptr || profile == nullptr) {
        add(out, "[parity] mob config=missing detail=goblin");
        return 0;
    }
    const std::string loot_text = read_text("data/loot_tables.json");
    if (loot_text.empty() ||
        !LootRegistry::get_instance().load_from_json(loot_text, &error)) {
        add(out, "[parity] mob config=missing detail=loot");
        return 0;
    }
    const float swing = mob_loop::player_swing_damage(BlockIDs::AIR);

    const double pace = mob_pace::move_speed(attributes->speed, "chasing");
    add(out,
        "[parity] mob setup health=%.1f blow=%.1f speed=%.2f->%.2f reach=%.2f aggro=%.1f "
        "swing=%.1f hz=%d",
        static_cast<double>(attributes->health), static_cast<double>(attributes->damage),
        static_cast<double>(attributes->speed), pace,
        static_cast<double>(profile->reach), static_cast<double>(profile->aggro_range),
        static_cast<double>(swing), mob_loop::kTickHz);

    std::mt19937 rng(0x5EED1234u);
    mob_loop::Fight fight;
    fight.health = attributes->health;
    bool has_target = false;
    int32_t anger = 0;
    int32_t notice_tick = -1;
    int32_t blows = 0;
    int32_t swings = 0;
    int32_t swing_tick = -1;
    double player_health = 20.0;
    float mob_x = 0.0f;
    uint64_t hash = block_hash_detail::kOffsetBasis;
    std::vector<LootDrop> loot;

    constexpr int32_t kTicks = 240;
    constexpr int32_t kSwingStart = 150;
    constexpr int32_t kSwingEvery = 5;
    const double per_tick = pace / static_cast<double>(mob_loop::kTickHz);
    int32_t lines = 0;

    int32_t ticks_run = 0;
    for (int32_t tick = 0; tick < kTicks; ++tick) {
        ticks_run = tick + 1;
        const float px = tick >= kSwingStart ? mob_x + 2.0f : player_x(tick);
        const float gap = std::fabs(px - mob_x);

        BehaviorState state;
        state.has_target = has_target;
        state.sees = true;
        state.gap = gap;
        state.away = gap;
        state.dy = 0.0f;
        state.anger_ticks = anger;
        state.was_in_reach = fight.was_in_reach;
        state.follow_range = attributes->follow_range;

        if (!has_target && gap <= profile->aggro_range) {
            has_target = true;
            state.has_target = true;
            notice_tick = tick;
            std::uniform_int_distribution<int32_t> roll(attributes->anger_min_ticks,
                                                        attributes->anger_max_ticks);
            anger = roll(rng);
        }

        const mob_loop::Step step = mob_loop::step(*profile, *attributes, state, fight);
        if (step.hit) {
            player_health -= static_cast<double>(step.hit_damage);
            ++blows;
        }
        if (step.give_up) has_target = false;
        if (anger > 0) --anger;
        if (step.flee) {
            mob_x += px > mob_x ? -static_cast<float>(per_tick) : static_cast<float>(per_tick);
        } else if (step.chase || step.press) {
            mob_x += px > mob_x ? static_cast<float>(per_tick) : -static_cast<float>(per_tick);
        }

        bool swung = false;
        bool died_this_tick = false;
        if (!fight.dead && tick >= kSwingStart && (tick - kSwingStart) % kSwingEvery == 0 &&
            gap <= mob_loop::kPunchReach) {
            const mob_loop::HitResult hit = mob_loop::take_player_hit(fight, swing);
            swung = true;
            died_this_tick = hit.died;
            ++swings;
            if (swing_tick < 0) swing_tick = tick;
        }

        // Every tick folds into the hash; a sampled line prints the same numbers, so a
        // drift anywhere in the 240 ticks shows in the final hash even between samples.
        hash = hash_vec(hash, farlands::Vec3{px, static_cast<float>(tick), mob_x});
        hash = block_hash_detail::mix(hash, static_cast<uint64_t>(step.mode));
        hash = block_hash_detail::mix(hash, step.hit ? 1u : 0u);
        hash = block_hash_detail::mix(hash, bits_of(fight.health));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(player_health)));
        hash = block_hash_detail::mix(hash, fight.dead ? 1u : 0u);
        if (tick % 20 == 0 || tick == kTicks - 1 || died_this_tick) {
            char line[320];
            std::snprintf(line, sizeof(line),
                          "[parity] mob tick=%d px=%.2f gap=%.2f x=%.2f mode=%s chase=%d "
                          "press=%d blow=%d health=%.1f anger=%d player=%.1f swing=%d dead=%d",
                          tick, static_cast<double>(px), static_cast<double>(gap),
                          static_cast<double>(mob_x), mode_name(step.mode), step.chase ? 1 : 0,
                          step.press ? 1 : 0, step.hit ? 1 : 0,
                          static_cast<double>(fight.health), anger, player_health,
                          swung ? 1 : 0, fight.dead ? 1 : 0);
            out += line;
            out += '\n';
            fold_line(hash, line);
            ++lines;
        }

        if (died_this_tick) {
            loot = LootRegistry::get_instance().roll(
                mob_loop::loot_table_for("goblin"), rng);
            break;
        }
    }

    std::string left;
    for (const LootDrop& drop : loot) {
        if (!left.empty()) left += ", ";
        left += drop.item + " x" + std::to_string(drop.count);
    }
    add(out,
        "[parity] mob final ticks=%d notice=%d blows=%d player=%.1f swings=%d "
        "from=%d health=%.1f->%.1f dead=%d loot=[%s] samples=%d hash=%016llx",
        ticks_run, notice_tick, blows, player_health, swings, swing_tick,
        static_cast<double>(attributes->health), static_cast<double>(fight.health),
        fight.dead ? 1 : 0, left.c_str(), lines,
        static_cast<unsigned long long>(hash));
    report.mob_ticks = ticks_run;
    scripted_checks(out, hash);
    add(out, "[parity] mob checks hash=%016llx", static_cast<unsigned long long>(hash));
    return lines;
}

} // namespace parity_detail
} // namespace VoxelEngine
