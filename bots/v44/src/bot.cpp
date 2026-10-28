// Champion decisions. main.cpp dispatches here after the draft.
#include <cambc.h>
#include "bot.h"
#include "params.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <deque>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

using cambc::vec2;
using cambc::team;

namespace {

// ---------------------------------------------------------------- per turn

// Reset at the start of every turn. The engine rejects a walking-exclusive
// spell after a normal move (error 126) and a move after such a spell, so we
// track both ourselves instead of finding out via an exception.
bool moved_this_turn = false;
bool cast_exclusive_this_turn = false;

// Snapshot of what we can see, filled by refresh_vision() (defined with the
// camp code below) at the start of each turn and after every move.
struct seen_camp {
    const cambc::camp* camp;
    vec2 position;
    float health, strength;
    bool awake;
    int group; // index into camp_targets(), or -1
};

struct seen_ally {
    vec2 position;
    float strength, focus, health;
};

struct turn_state {
    cambc::bitboard visible;
    std::vector<cambc::camp> camps;
    std::vector<seen_camp> live_camps;
    std::vector<cambc::champion> allies; // includes self
    std::vector<seen_ally> live_allies;
    int self_index = -1; // our entry in live_allies
    std::vector<signed char> takeable;   // per group, -1 = not computed yet
    bool enemy_in_sight = false;         // v34: any enemy off its spawn in our or our ward's vision
} turn;
void refresh_vision(bool allies_too = true);

// ---------------------------------------------------------------- fuel log

// Measurement only (params::fuel_log): fuel spent per section of code. Each
// section is charged only for its own work; nested sections are charged to
// the innermost one, so the sections add up to the whole turn. Printed every
// 100 rounds as "FUEL <round> <champion> turns=<n> heavy=<turns over 90k>
// <section>=<fuel> ..." (scripts/fuel.py reads it).
enum class fsec {
    other, vision, respawns, sightings, enemies, move, choose_camp, engage, can_take, hit, dash,
    bank, shop, ward, capture, claims, support, lock, count
};
constexpr const char* fsec_names[] = {
    "other", "vision", "respawns", "sightings", "enemies", "move", "choose_camp", "engage", "can_take", "hit",
    "dash", "bank", "shop", "ward", "capture", "claims", "support", "lock",
};
static_assert(std::size(fsec_names) == static_cast<std::size_t>(fsec::count));
std::array<std::uint64_t, static_cast<std::size_t>(fsec::count)> fuel_spent{};
fsec fuel_current = fsec::other;
std::uint64_t fuel_mark = 0;

void fuel_charge() {
    const auto now = cambc::fuel_remaining();
    // A suspended turn resumes with a fresh budget: nothing to charge then.
    if (fuel_mark > now) fuel_spent[static_cast<std::size_t>(fuel_current)] += fuel_mark - now;
    fuel_mark = now;
}

struct fuel_scope {
    fsec saved = fsec::other;
    explicit fuel_scope(fsec section) {
        if (!params::fuel_log) return;
        fuel_charge();
        saved = fuel_current;
        fuel_current = section;
    }
    ~fuel_scope() {
        if (!params::fuel_log) return;
        fuel_charge();
        fuel_current = saved;
    }
};

// Run one engine action; a rejected action is logged and skipped instead of
// throwing out of play_turn and forfeiting the rest of the turn.
template <class F>
bool attempt(F&& action) {
    try {
        return action();
    } catch (const std::exception& error) {
        std::cout << "action failed: " << error.what() << '\n';
        return false;
    }
}

int distance(vec2 a, vec2 b) {
    return static_cast<int>(a.chebyshev_distance(b));
}

cambc::bitboard tiles_around(vec2 position, int radius) {
    cambc::bitboard tiles;
    tiles.clear();
    tiles.draw_chebyshev(position, radius);
    return tiles;
}

// Combine terrain and visible occupants using native bitboard operations.
// Terrain never changes, so build it once rather than on every move.
const cambc::bitboard& static_blocked() {
    static const auto terrain = cambc::map::walls() | cambc::map::holes() | cambc::map::altars()
        | cambc::map::spawn_region(team::enemy);
    return terrain;
}

cambc::bitboard blocked_tiles(const cambc::bitboard& camps = cambc::vision::camp_tiles()) {
    auto blocked = static_blocked() | cambc::vision::champion_tiles() | camps | cambc::vision::teleport_tiles();
    blocked.set(cambc::self().position(), false);
    return blocked;
}

// Monolith attack range (SDK: 20,000 health, 200 strength, range 5).
constexpr int monolith_range = 5;

// Tiles an awake monolith can hit (v21). Monsters only attack while someone
// is fighting them, but then they hit the nearest champion: on 00lost_world
// the opponent fights the 228-gem monolith group halfway down the left edge,
// and v19 walked past it, losing two or three champions by round 30.
cambc::bitboard awake_monolith_zone() {
    cambc::bitboard zone;
    zone.clear();
    for (const auto& camp : turn.live_camps)
        if (camp.awake && camp.strength >= 200) zone.draw_chebyshev(camp.position, monolith_range);
    return zone;
}

bool try_dash_travel(const cambc::bitboard& goals);

// travel_dash (v33): first dash along the way if a dash is ready (v37: camp
// walks only).
// v44: set while walking to the monolith we're breaching, whose reach
// move_towards_closest otherwise walks around.
bool breaching = false;

bool move_towards_closest(cambc::bitboard goals, bool travel_dash = false) {
    fuel_scope fuel_{fsec::move};
    auto& me = cambc::self();
    if (cast_exclusive_this_turn || !me.can_move() || goals.is_set(me.position()))
        return false;
    if (travel_dash && try_dash_travel(goals)) {
        if (goals.is_set(me.position()) || cast_exclusive_this_turn || !me.can_move()) return true;
        move_towards_closest(goals);
        return true;
    }

    // Only free goals or occupied camp tiles can seed the field.
    const auto camps = cambc::vision::camp_tiles();
    auto blocked = blocked_tiles(camps);
    // Walk around an awake monolith's reach, unless we're already in it
    // (then every way out would be blocked).
    if (const auto zone = awake_monolith_zone(); !breaching && !zone.is_set(me.position())) blocked |= zone;
    goals &= ~blocked | camps;
    if (goals.is_empty())
        return false;

    bool moved = false;
    if (goals.count() == 1 && !blocked.is_set(goals.positions()[0])) {
        moved = attempt([&] { return me.move_towards(goals.positions()[0]); });
    } else {
        // Expand from the goals until our current tile is reached.
        const auto path_walls = blocked & ~goals;
        cambc::distance_field field;
        cambc::bitboard visited;
        field.compute_to(path_walls, goals, tiles_around(me.position(), 0), visited);

        // Choose a reachable step with a smaller distance to the goal.
        auto step = me.position();
        for (auto tile : blocked.reachable_tiles(step, me.base_stats().base_move_speed).positions())
            if (field.get(tile) < field.get(step)) step = tile;

        moved = step != me.position() && attempt([&] { return me.move_absolute(step); });
    }
    if (moved) {
        moved_this_turn = true;
        refresh_vision(false); // new position, new vision; allies haven't moved
    }
    return moved;
}

// ---------------------------------------------------------------- roles

enum class stat { strength, focus, health };

// Main stat for champions without their own build below.
stat primary_stat(cambc::champion_type type) {
    using t = cambc::champion_type;
    switch (type) {
        case t::marcella: return stat::focus; // v26: the top 20 build her on Focus
        case t::cassi:
        case t::stellar:
        case t::prism:
        case t::tavi:
        case t::ren:
        case t::willow:
        case t::heart_of_ruin: return stat::focus;
        default:          return stat::strength;
    }
}

// Within the team: frontline engages first, damage follows.
std::int32_t priority_for(cambc::champion_type type) {
    using t = cambc::champion_type;
    switch (type) {
        case t::ryth:     return 100;
        case t::varg:     return 90;
        case t::heart_of_ruin: return 85; // melee, hits harder the more it's hurt
        case t::issac:    return 80;
        case t::vendetta: return 70;
        case t::cassi:    return 60;
        default:          return 50;
    }
}

// v42: no altar can be reached on foot, but a teleport crystal (3 tiles,
// ignores terrain, 3-turn channel) from just outside lands in the open
// pocket next to one (02the-pack: the altar sits inside a 48-wolf ring, so
// games there mostly ended 0-0 on gems). The draft finds the launch tile.
struct teleport_bank {
    vec2 launch, altar;
    int pocket_radius;
};
const std::optional<teleport_bank>& teleport_plan() {
    static const auto plan = []() -> std::optional<teleport_bank> {
        if (!params::teleport_banking) return std::nullopt;
        try {
            const auto& m = cambc::draft_memory;
            if (m.size() < 6 || (std::to_integer<int>(m[0]) & 5) != 5) return std::nullopt;
            auto at = [&](std::size_t i) { return std::to_integer<int>(m[i]); };
            return teleport_bank{ { at(1), at(2) }, { at(3), at(4) }, at(5) };
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }();
    return plan;
}

bool in_altar_pocket() {
    const auto& plan = teleport_plan();
    return plan && distance(cambc::self().position(), plan->altar) <= plan->pocket_radius;
}

// ---------------------------------------------------------------- shopping

struct emblem {
    cambc::item_type emblem, shard;
};

// A build is a list of emblems bought in order, then a cycle repeated for
// the rest of the game. Five matching shards combine into an emblem, so each
// step buys shards until we own one more of that emblem.
struct build {
    std::vector<emblem> opening, cycle;
};

emblem power_of(stat s) {
    using i = cambc::item_type;
    switch (s) {
        case stat::focus:  return { i::power_emblem_of_focus, i::power_shard_of_focus };
        case stat::health: return { i::power_emblem_of_health, i::power_shard_of_health };
        default:           return { i::power_emblem_of_strength, i::power_shard_of_strength };
    }
}

// Copied from the top 10 teams' 200 ranked games on engine 1.x
// (meta/drafts-20261021-0827.json, emblem completion order per champion).
// They open with Treasure (+20% gold for the rest of the game) and lean on
// Bruiser (5 of one stat plus 1 of each other, 7 points against Power's 6);
// v14 bought ~90% Power of one stat and earned 72 gold per 100 rounds per
// champion against their 103. Ren now builds Strength: their Ren's later
// emblems are mostly Bruiser Strength, not Focus as on the old engine.
const build& build_for(cambc::champion_type type) {
    using i = cambc::item_type;
    using t = cambc::champion_type;
    const emblem treasure_focus{ i::treasure_emblem_of_focus, i::treasure_shard_of_focus };
    const emblem treasure_health{ i::treasure_emblem_of_health, i::treasure_shard_of_health };
    const emblem jungle_focus{ i::jungle_emblem_of_focus, i::jungle_shard_of_focus };
    const emblem jungle_strength{ i::jungle_emblem_of_strength, i::jungle_shard_of_strength };
    const emblem durability_health{ i::durability_emblem_of_health, i::durability_shard_of_health };
    const emblem bruiser_focus{ i::bruiser_emblem_of_focus, i::bruiser_shard_of_focus };
    const emblem bruiser_health{ i::bruiser_emblem_of_health, i::bruiser_shard_of_health };
    const emblem bruiser_strength{ i::bruiser_emblem_of_strength, i::bruiser_shard_of_strength };
    const emblem power_focus = power_of(stat::focus);
    const emblem power_strength = power_of(stat::strength);

    // Engine 1.x meta as of 2026-10-22 (meta/drafts-20261022-0128.json):
    // Vesper Vale, Marcella, Vendetta and Ryth all open Treasure, Jungle
    // Strength, Bruiser Health, Durability Health, then Bruiser; Heart of Ruin
    // does the same with Focus. Ren, Varg and Stellar keep v15's builds.
    const emblem treasure_strength{ i::treasure_emblem_of_strength, i::treasure_shard_of_strength };
    // v41: engine 2.0 cut Treasure from +20% to +10% gold, so the opening
    // emblem's family is a setting (opening_family; Treasure keeps v38's).
    const auto opening = [](const emblem& e) {
        if (params::opening_family == static_cast<int>(cambc::item_family::treasure)) return e;
        const auto family = static_cast<cambc::item_family>(params::opening_family);
        const auto stat = e.shard == i::treasure_shard_of_strength ? cambc::item_stat::strength
                        : e.shard == i::treasure_shard_of_focus    ? cambc::item_stat::focus
                                                                   : cambc::item_stat::health;
        return emblem{ cambc::get_item_enum(family, stat, false), cambc::get_item_enum(family, stat, true) };
    };
    static const build frontline{ { opening(treasure_health), jungle_strength, bruiser_health, durability_health },
                                  { bruiser_strength } };
    static const build vesper_vale{ { opening(treasure_strength), jungle_strength, bruiser_health, durability_health },
                                    { bruiser_strength } };
    // v26: the top 20 teams' 779 ranked games (2026-10-23) build Marcella and
    // Heart of Ruin on Focus: Marcella's shards 36% Focus (v22: none),
    // Treasure Focus > Durability Health > Bruiser Focus; Heart of Ruin's 60%
    // Focus (v22: 32%), Treasure Focus most often first.
    static const build marcella{ { opening(treasure_focus), durability_health, bruiser_focus },
                                 { bruiser_focus } };
    static const build varg{ { opening(treasure_health), jungle_strength, bruiser_health, durability_health },
                             { bruiser_strength, power_strength } };
    static const build heart_of_ruin{ { opening(treasure_focus), jungle_focus, durability_health, bruiser_focus },
                                      { bruiser_focus, power_focus } };
    static const build stellar{ { opening(treasure_focus), bruiser_focus, durability_health },
                                { power_focus, bruiser_focus } };
    switch (type) {
        case t::ren:
        case t::ryth:
        case t::vendetta:      return frontline;
        case t::vesper_vale:   return vesper_vale;
        case t::marcella:      return marcella;
        case t::varg:          return varg;
        case t::heart_of_ruin: return heart_of_ruin;
        case t::stellar:       return stellar;
        default: break;
    }
    // Everyone else (Tavi, rare picks): v14's build. Two Power emblems of the
    // main stat, one Durability emblem of health, then Power forever.
    static std::deque<std::pair<t, build>> others; // deque: returned references stay valid
    for (const auto& [champion, b] : others)
        if (champion == type) return b;
    const emblem power = power_of(primary_stat(type));
    others.push_back({ type, build{ { power, power, durability_health }, { power } } });
    return others.back().second;
}

// First step of the build we haven't completed: walk the plan counting how
// many of each emblem it calls for so far, and buy a shard of the first one
// we own fewer of.
cambc::item_type next_purchase(cambc::champion_type type, const cambc::enum_map<cambc::item_type>& owned) {
    const auto& b = build_for(type);
    std::vector<std::pair<cambc::item_type, std::uint32_t>> planned;
    for (std::size_t k = 0; k < 200; ++k) {
        const auto& step = k < b.opening.size() ? b.opening[k] : b.cycle[(k - b.opening.size()) % b.cycle.size()];
        auto it = std::find_if(planned.begin(), planned.end(), [&](const auto& p) { return p.first == step.emblem; });
        if (it == planned.end()) it = planned.insert(planned.end(), { step.emblem, 0 });
        if (owned[step.emblem] < ++it->second) return step.shard;
    }
    return b.cycle.back().shard;
}

bool owns_an_emblem(cambc::champion_type type, const cambc::enum_map<cambc::item_type>& owned) {
    const auto& b = build_for(type);
    for (const auto& list : { &b.opening, &b.cycle })
        for (const auto& step : *list)
            if (owned[step.emblem] > 0) return true;
    return false;
}

// Gold worth recalling to spend (v21). Before the first emblem, enough to
// finish it in one trip (at least first_shop_min); after it, shop_gold.
std::uint32_t shop_threshold() {
    auto& me = cambc::self();
    const auto type = me.champion_name();
    const auto owned = me.item_count();
    if (owns_an_emblem(type, owned)) return params::shop_gold;
    const auto shard = next_purchase(type, owned);
    const std::uint32_t left = 5 - std::min<std::uint32_t>(owned[shard], 4);
    return std::max(params::first_shop_min, left * shard.cost());
}

void buy_items() {
    fuel_scope fuel_{fsec::shop};
    auto& me = cambc::self();
    const auto type = me.champion_name();

    // Carry one altar lock (10 gold) once the first emblem is in, to cancel
    // enemy tributes. Consumables can only be bought on spawn or while dead.
    attempt([&] {
        if (!owns_an_emblem(type, me.item_count())) return false;
        if (me.consumables()[cambc::consumable_type::altar_lock].count() > 0) return false;
        if (!me.can_buy(cambc::consumable_type::altar_lock)) return false;
        me.buy(cambc::consumable_type::altar_lock);
        return true;
    });

    // v42: on a teleport-banking map, always carry a crystal into the altar pocket.
    attempt([&] {
        if (!teleport_plan()) return false;
        if (me.consumables()[cambc::consumable_type::tp_crystal].count() > 0) return false;
        if (!me.can_buy(cambc::consumable_type::tp_crystal)) return false;
        me.buy(cambc::consumable_type::tp_crystal);
        return true;
    });

    for (int i = 0; i < 40; ++i) {
        const auto item = next_purchase(type, me.item_count());
        if (me.gold_count() < item.cost() || !me.can_buy(item)) return;
        if (!attempt([&] { me.buy(item); return true; })) return;
    }
}

// ---------------------------------------------------------------- abilities

bool excludes_walking(const cambc::ability& ability) {
    const auto& info = ability.info();
    return info && std::visit([](const auto& p) { return p.exclusive_with_movement; }, *info);
}

bool castable(const cambc::ability& ability) {
    return cambc::self().can_cast() && ability.is_ready() && !(moved_this_turn && excludes_walking(ability));
}

template <class Cast>
bool cast(const cambc::ability& ability, Cast&& action) {
    if (!attempt(action)) return false;
    cast_exclusive_this_turn |= excludes_walking(ability);
    return true;
}

// Damage/CC/AOE on `target` if a slot is ready, in range, and allowed to hit
// this target type. Returns whether our one cast this turn was spent.
template <class Target>
bool try_damage_ability_on(const Target& target) {
    auto& me = cambc::self();
    if (!target.is_visible()) return false;

    constexpr bool is_champion = std::is_same_v<Target, cambc::champion>;
    for (auto& ability : me.abilities()) {
        if (!castable(ability)) continue;
        if (!ability.is_damage() && !ability.is_aoe_damage() && !ability.is_cc()) continue;
        if (is_champion ? !ability.can_target_enemies() : !ability.can_target_camps()) continue;
        if (!ability.valid_tiles().is_set(target.position())) continue;

        if (ability.can_target_ground()) {
            if (cast(ability, [&] { return ability.use(target.position()); })) return true;
        } else if (cast(ability, [&] { return ability.use(target); })) {
            return true;
        }
    }
    return false;
}

// Heal the most hurt *other* visible ally in range (allies exclude self:
// targeting ourselves is engine error 30).
bool try_heal_support() {
    fuel_scope fuel_{fsec::support};
    auto& me = cambc::self();
    const auto& allies = turn.allies;

    for (auto& ability : me.abilities()) {
        if (!ability.is_heal() || !ability.can_target_allies() || !castable(ability)) continue;
        const auto tiles = ability.valid_tiles();

        const cambc::champion* best = nullptr;
        float worst_fraction = 0.8f;
        for (auto& ally : allies) {
            if (ally == me || !ally.is_visible() || !ally.is_alive() || !tiles.is_set(ally.position())) continue;
            const float fraction = ally.health() / ally.max_health();
            if (fraction < worst_fraction) { worst_fraction = fraction; best = &ally; }
        }
        if (best) return cast(ability, [&] { return ability.use(*best); });
    }
    return false;
}

// Self shield when trading or tanking camps.
void try_self_shield() {
    auto& me = cambc::self();
    for (auto& ability : me.abilities())
        if (ability.is_shield() && ability.can_target_self() && castable(ability)) {
            cast(ability, [&] { return ability.use(); });
            return;
        }
}

// v27: tiles a dash can really land on. valid_tiles() is casting range only
// ("does not filter visibility, occupancy or target categories"); a dash
// also needs a path of up to its range that may cross holes but not walls,
// altars, the enemy spawn or units, and can't end on a hole, an occupied
// tile or where it started. v26 picked from valid_tiles() alone: 1,603
// "Forbidden landing tile" errors in 32 local games, and every server game
// flagged as errored.
cambc::bitboard dash_landing_tiles(const cambc::ability& ability) {
    const auto& info = ability.info();
    const auto* dash = info ? std::get_if<cambc::ability_dash>(&*info) : nullptr;
    const auto steps = static_cast<std::uint16_t>(std::max(1, dash ? static_cast<int>(dash->range) : 2));
    const auto blocked = blocked_tiles();
    const auto path_blocked = blocked & ~cambc::map::holes();
    auto landing = ability.valid_tiles() & path_blocked.reachable_tiles(cambc::self().position(), steps) & ~blocked;
    landing.set(cambc::self().position(), false);
    return landing;
}

bool try_dash_toward(const cambc::champion& target) {
    fuel_scope fuel_{fsec::dash};
    auto& me = cambc::self();
    for (auto& ability : me.abilities()) {
        if (!ability.is_dash() || !castable(ability)) continue;
        const auto landing = dash_landing_tiles(ability) & tiles_around(target.position(), me.attack_range());
        if (landing.is_empty()) continue;

        auto best = landing.positions()[0];
        for (auto tile : landing.positions())
            if (distance(me.position(), tile) < distance(me.position(), best)) best = tile;
        if (cast(ability, [&] { return ability.use(best); })) return true;
    }
    return false;
}

// v33: dash toward where we're walking whenever a dash is ready. The top 20
// teams' Vesper Vale and Vendetta dash 7-8 times per 100 turns alive, 81-82%
// of them just to travel, and their Heart of Ruin 9.8 (53% travel); ours
// dashed 1.1, 0.6 and 4.2 times, only at enemies and onto camps (15 traced
// replays each, rounds 1-500). A dash is 2 extra steps, and walking is ~50%
// of our champions' turns. A damaging dash (Heart of Ruin) never lands
// within its radius of a camp, which would wake it, and isn't used while a
// camp is close enough to dash onto instead.
bool try_dash_travel(const cambc::bitboard& goals) {
    fuel_scope fuel_{fsec::dash};
    // v34: keep the dash for fights and escapes while an enemy is in sight.
    // v33 dashed regardless: in 192 ab.py games against v31, gems +10% but
    // deaths +18% (deaths to champions 5.8 -> 7.4 a game).
    if (turn.enemy_in_sight) return false;
    auto& me = cambc::self();
    const auto here = me.position();
    for (auto& ability : me.abilities()) {
        if (!ability.is_dash() || !castable(ability)) continue;
        const auto& info = ability.info();
        const auto* dash = info ? std::get_if<cambc::ability_dash>(&*info) : nullptr;
        if (!dash) continue;
        const int range = std::max(1, static_cast<int>(dash->range));
        const int radius = dash->modifier > 0 ? std::max(1, static_cast<int>(dash->radius)) : 0;
        if (radius && std::any_of(turn.live_camps.begin(), turn.live_camps.end(), [&](const seen_camp& c) {
                return distance(here, c.position) <= range + radius + 1; }))
            continue;
        auto landing = dash_landing_tiles(ability);
        if (const auto zone = awake_monolith_zone(); !zone.is_empty()) landing &= ~zone;
        if (landing.is_empty()) continue;
        // Walking distance to the goals, as move_towards_closest measures it.
        const auto camps = cambc::vision::camp_tiles();
        const auto blocked = blocked_tiles(camps);
        auto targets = goals & (~blocked | camps);
        if (targets.is_empty()) return false;
        // Expanding from the goals until our tile is reached also reaches
        // every landing tile closer than us; the rest stay far.
        cambc::distance_field field;
        cambc::bitboard visited;
        field.compute_to(blocked & ~targets, targets, tiles_around(here, 0), visited);
        std::optional<vec2> best;
        for (auto tile : landing.positions()) {
            if (radius && std::any_of(turn.live_camps.begin(), turn.live_camps.end(), [&](const seen_camp& c) {
                    return distance(tile, c.position) <= radius; }))
                continue;
            if (!best || field.get(tile) < field.get(*best)) best = tile;
        }
        // Worth the cooldown only if it saves at least two steps.
        if (!best || field.get(*best) + 2 > field.get(here)) continue;
        if (cast(ability, [&] { return ability.use(*best); })) {
            moved_this_turn = true;
            refresh_vision(false);
            return true;
        }
    }
    return false;
}

// v26: land a damaging dash (Focus x modifier to everything within its
// radius, often a stun) next to the camp we're fighting. try_damage_ability_on
// only casts damage, area-damage and crowd-control abilities, so no dash had
// ever been cast on a camp: Heart of Ruin, whose damage is mostly its dash,
// dealt 594 monster damage per 100 rounds against the top 20 teams' 1,545.
// Picks the landing tile hitting the most live monsters of the target's
// group, and never one that would also hit a fighting monster of another
// group (that would wake a group we didn't choose).
bool try_dash_on_camp(const cambc::camp& target) {
    fuel_scope fuel_{fsec::dash};
    auto& me = cambc::self();
    const vec2 at = target.position();
    const auto it = std::find_if(turn.live_camps.begin(), turn.live_camps.end(),
                                 [&](const seen_camp& c) { return c.position == at; });
    if (it == turn.live_camps.end()) return false;
    const int group = it->group;
    for (auto& ability : me.abilities()) {
        if (!ability.is_dash() || !castable(ability)) continue;
        const auto& info = ability.info();
        const auto* dash = info ? std::get_if<cambc::ability_dash>(&*info) : nullptr;
        if (!dash || dash->modifier <= 0) continue;
        const int radius = std::max(1, static_cast<int>(dash->radius));
        // Out of reach: skip the landing search (fuel; v27's first build ran
        // Heart of Ruin out of fuel 609 times in 32 games against v22's 84).
        if (distance(me.position(), at) > static_cast<int>(dash->range) + radius) continue;
        const auto landing = dash_landing_tiles(ability) & tiles_around(at, radius);
        std::optional<vec2> best;
        int best_hits = 0;
        for (auto tile : landing.positions()) {
            int hits = 0;
            bool wakes_other = false;
            for (const auto& camp : turn.live_camps) {
                if (distance(camp.position, tile) > radius) continue;
                if (camp.group == group) ++hits;
                else if (camp.strength > 0 && !camp.awake) wakes_other = true;
            }
            if (wakes_other || hits == 0) continue;
            if (!best || hits > best_hits
                || (hits == best_hits && distance(me.position(), tile) < distance(me.position(), *best))) {
                best = tile;
                best_hits = hits;
            }
        }
        if (best && cast(ability, [&] { return ability.use(*best); })) {
            // Monsters don't move during our turn, so only our own position
            // changed: refreshing all vision here re-read every camp's state.
            moved_this_turn = true;
            if (turn.self_index >= 0)
                turn.live_allies[static_cast<std::size_t>(turn.self_index)].position = me.position();
            return true;
        }
    }
    return false;
}

// Dead camps still appear in the vision list with their tile visible, and
// reading their health throws (engine error 98); champions can drop out of
// vision mid-turn (error 97). Treat any failure as "not a valid target".
bool alive_and_visible(const cambc::unit& unit) {
    try {
        return unit.is_visible() && unit.health() > 0;
    } catch (const std::exception&) {
        return false;
    }
}

// Camp state reads have their own visibility rules and can fail even when
// health() succeeds; an unreadable camp counts as not awake.
bool awake(const cambc::camp& camp) {
    try {
        return camp.is_awake();
    } catch (const std::exception&) {
        return false;
    }
}

// Ability, basic attack, then attack-reset for a second hit if our one cast
// wasn't spent on the ability. Every health read re-checks vision first: the
// target can die or slip out of sight mid-turn (engine error 97).
template <class Target>
bool hit_unguarded(const Target& target) {
    fuel_scope fuel_{fsec::hit};
    auto& me = cambc::self();
    bool cast_used = try_damage_ability_on(target);
    if constexpr (std::is_same_v<Target, cambc::camp>)
        if (!cast_used) cast_used = try_dash_on_camp(target);
    bool attacked = false;

    if (alive_and_visible(target) && me.can_attack() && me.attack_tiles().is_set(target.position())) {
        attacked = attempt([&] { me.attack(target); return true; });

        if (attacked && !cast_used && alive_and_visible(target)) {
            for (auto& ability : me.abilities()) {
                if (!ability.is_attack_reset() || !castable(ability)) continue;
                if (cast(ability, [&] { return ability.use(); }) && me.can_attack()
                    && alive_and_visible(target) && me.attack_tiles().is_set(target.position()))
                    attempt([&] { me.attack(target); return true; });
                break;
            }
        }
    }
    if (cast_used || attacked) try_self_shield();
    return cast_used || attacked;
}

// Unit reads can fail mid-turn (a camp dies, a champion leaves vision); lose
// this one action rather than the rest of the turn.
template <class Target>
bool hit(const Target& target) {
    return attempt([&] { return hit_unguarded(target); });
}

template <class Units>
const typename Units::value_type* weakest_within(const Units& units, int radius) {
    const auto here = cambc::self().position();
    const typename Units::value_type* best = nullptr;
    for (auto& unit : units)
        if (alive_and_visible(unit) && distance(here, unit.position()) <= radius
            && (!best || unit.health() < best->health()))
            best = &unit;
    return best;
}

// Enemies standing on their own spawn heal to full every turn and their tiles
// can't be entered, so trading hits with them achieves nothing. On rushbait_v2
// the two spawns touch and v5 spent all 2000 rounds doing exactly that,
// scoring 0 gems. Only enemies off their spawn count as threats or targets.
std::vector<cambc::champion> exposed(const std::vector<cambc::champion>& enemies) {
    fuel_scope fuel_{fsec::enemies};
    const auto& safe = cambc::map::spawn_region(team::enemy);
    std::vector<cambc::champion> result;
    for (const auto& enemy : enemies)
        if (attempt([&] { return enemy.is_visible() && !safe.is_set(enemy.position()); }))
            result.push_back(enemy);
    return result;
}

// ---------------------------------------------------------------- camps

struct monster_stats { float health, strength; };

struct camp_target {
    cambc::map::camp_group group;
    cambc::bitboard spawns;
    std::uint32_t gems;
    bool monolith;
    bool walkable; // reachable on foot from our spawn
    float health, strength; // summed over the group's camps, design values
    std::vector<monster_stats> members; // design stats per camp
    int champions_needed;
    std::vector<vec2> spawn_list; // spawns.positions(), computed once
    vec2 anchor;          // first spawn tile
    int extent;           // furthest spawn tile from the anchor
    std::uint32_t gold;
};

// Fight model: we kill the group's monsters one at a time, and every monster
// still alive hits us each turn, so the damage we take is the sum over
// monsters of (strength still alive) x (turns to kill the next one), killing
// in order of health/strength (clusters last). Count a fraction of pooled
// health as the buffer, since damage lands on whoever is nearest.
// v10 multiplied the group's total health by its total strength, as if
// nothing died until everything did, then clamped the headcount to 4. That
// overstated two elk (4 needed; opponents take them with 2-3) and hid that
// four elk are too many for four (corridors: 44 deaths a game to that pack).
// safety = 0.75 gives 3 for two elk, 4 for three elk, 5 for four elk.
using params::assumed_dps;
using params::assumed_tank;
using params::safety;

// Monster stats from the SDK (engine 1.0.0). camp.base_stats() needs the camp
// in vision (engine error 98), so it can't be used to precompute the whole map.
// Engine 1.0.0 added golems; v10 fell through to the cluster default and
// counted them as harmless, so it fought them with anyone nearby and died to
// them all game (corridors: 4 camps cleared, 44 deaths to camps, 0 wins).
monster_stats stats_of(cambc::camp_type type) {
    switch (type) {
        case cambc::camp_type::wolf:         return { 1350, 20 };
        case cambc::camp_type::elk:          return { 2400, 60 };
        case cambc::camp_type::golem:        return { 5000, 120 };
        case cambc::camp_type::monolith:     return { 20000, 200 };
        case cambc::camp_type::gem_cluster:
        case cambc::camp_type::gold_cluster: return { 120, 0 };
        default:                             return { 5000, 120 }; // unknown: assume dangerous
    }
}

// Damage taken killing `camps` (health may be live) at 1 damage per turn:
// at `dps` it is this / dps, and the kill order doesn't depend on dps. v28:
// estimate_needed sorted and summed the group again for each headcount from
// 1 to 8 (18-23k fuel at startup on 00lanes and 01big-world); now once.
float fight_damage_at_unit_dps(std::vector<monster_stats> camps) {
    // health/strength ascending, without dividing by zero strength
    std::sort(camps.begin(), camps.end(), [](const monster_stats& a, const monster_stats& b) {
        return a.health * b.strength < b.health * a.strength;
    });
    float alive_strength = 0;
    for (const auto& camp : camps) alive_strength += camp.strength;
    float damage = 0;
    for (const auto& camp : camps) {
        if (alive_strength <= 0) break;
        damage += alive_strength * camp.health;
        alive_strength -= camp.strength;
    }
    return damage;
}

// Damage taken killing `camps` (health may be live) at `dps` per turn.
float fight_damage(std::vector<monster_stats> camps, float dps) {
    if (dps <= 0) return 1e9f;
    return fight_damage_at_unit_dps(std::move(camps)) / dps;
}

int estimate_needed(const std::vector<monster_stats>& camps, float dps = assumed_dps, float tank = assumed_tank) {
    if (dps <= 0) return 9;
    const float unit = fight_damage_at_unit_dps(camps);
    for (int n = 1; n <= 8; ++n)
        if (unit / (n * dps) < safety * n * tank) return n;
    return 9;
}

// Claims per group are capped at this many champions. A group needing more
// (corridors' four-elk pack needs ~7 by the model) is never taken on
// headcount alone, only when live stats say we win; v10 clamped the estimate
// to 4 and sent four fresh champions into that pack all game.
using params::max_claimants;
using params::near_walk;

const std::vector<camp_target>& camp_targets() {
    static const auto targets = [] {
        std::vector<camp_target> result;
        // Terrain-only flood from our spawn, done once. On 01islands 38 of 46
        // groups sit on islands ringed by holes, which only dashes and teleport
        // crystals cross; v10 claimed them by straight-line distance, found no
        // path, and stood at spawn all game (0 gems against Lone Oski).
        const auto terrain = cambc::map::walls() | cambc::map::holes() | cambc::map::altars()
            | cambc::map::spawn_region(team::enemy);
        const auto walkable = terrain.reachable_tiles(
            cambc::map::spawn_region(team::ally).positions()[0],
            static_cast<std::uint16_t>(cambc::map::width() * cambc::map::height()));
        for (const auto& group : cambc::map::camp_groups()) {
            bool monolith = false;
            float health = 0, strength = 0;
            std::vector<monster_stats> members;
            for (const auto& camp : group.camps()) {
                monolith |= camp.is_monolith();
                const auto stats = stats_of(camp.kind());
                health += stats.health;
                strength += stats.strength;
                members.push_back(stats);
            }
            const auto spawns = group.spawn_tiles();
            auto spawn_list = spawns.positions();
            const vec2 anchor = spawn_list.empty() ? vec2{ 0, 0 } : spawn_list[0];
            int extent = 0;
            for (auto tile : spawn_list) extent = std::max(extent, static_cast<int>(anchor.chebyshev_distance(tile)));
            // v28: test the few spawn tiles, not a whole-map `spawns & walkable`.
            const bool reachable = std::any_of(spawn_list.begin(), spawn_list.end(),
                                               [&](vec2 tile) { return walkable.is_set(tile); });
            result.push_back({ group, spawns, group.gem_value(), monolith,
                               reachable, health, strength, members, estimate_needed(members),
                               std::move(spawn_list), anchor, extent, group.gold_value() });
        }
        return result;
    }();
    return targets;
}

// Tiles within a short walk (near_walk steps) of a group's spawn tiles.
// "Nearby" by walking, not straight line: on corridors the next lane's camps
// are 4 tiles across a wall but ~34 steps away, so v12 counted allies there
// as help and waited for them. v28: computed the first time a group needs
// it, not for every group at startup: one flood per spawn tile of every group
// was 63-94k fuel on 00corners and 01big-world, so every champion's first
// turn ran out of fuel and finished in round 4-5.
const cambc::bitboard& near_tiles(std::size_t index) {
    fuel_scope fuel_{fsec::can_take};
    static std::vector<std::optional<cambc::bitboard>> cache(camp_targets().size());
    auto& near = cache[index];
    if (!near) {
        cambc::bitboard tiles;
        tiles.clear();
        for (auto tile : camp_targets()[index].spawn_list) tiles |= static_blocked().reachable_tiles(tile, near_walk);
        near = tiles;
    }
    return *near;
}

// Tiles next to a group's spawn tiles but not on them (v35): where to wait
// for a respawn without delaying it.
const cambc::bitboard& waiting_tiles(std::size_t index) {
    static std::vector<std::optional<cambc::bitboard>> cache(camp_targets().size());
    auto& tiles = cache[index];
    if (!tiles) {
        const auto& target = camp_targets()[index];
        cambc::bitboard ring;
        ring.clear();
        for (auto tile : target.spawn_list) ring |= tiles_around(tile, 1);
        tiles = ring & ~(target.spawns | static_blocked());
    }
    return *tiles;
}

// ---------------------------------------------------------------- per-turn snapshot

// Every SDK query costs fuel. v2 re-fetched vision, camps and allies inside
// nested loops and ran out of its 100k per-turn budget hundreds of times a
// game (each time the champion is suspended and effectively skips turns).
// Read everything once per turn, and again only after we move.

// Camp spawn tile -> group index, built once.
int group_at(vec2 tile) {
    static const auto lookup = [] {
        std::vector<int> table(static_cast<std::size_t>(cambc::map::width() * cambc::map::height()), -1);
        const auto& targets = camp_targets();
        for (std::size_t i = 0; i < targets.size(); ++i)
            for (auto spawn : targets[i].spawn_list)
                table[static_cast<std::size_t>(spawn.y * cambc::map::width() + spawn.x)] = static_cast<int>(i);
        return table;
    }();
    if (!cambc::map::is_in_bounds(tile)) return -1;
    return lookup[static_cast<std::size_t>(tile.y * cambc::map::width() + tile.x)];
}

// After our own move, allies haven't moved (it's our turn), so only our own
// entry needs updating; re-reading every ally cost ~3k fuel per move.
void refresh_vision(bool allies_too) {
    fuel_scope fuel_{fsec::vision};
    turn.visible = cambc::vision::visible_tiles();
    turn.camps = cambc::vision::camps();
    turn.live_camps.clear();
    for (const auto& camp : turn.camps)
        attempt([&] {
            float health = 0; // read once: each read is a host call
            try {
                if (camp.is_visible()) health = camp.health();
            } catch (const std::exception&) {
            }
            if (health <= 0) return false;
            turn.live_camps.push_back({ &camp, camp.position(), health, stats_of(camp.kind()).strength,
                                        awake(camp), group_at(camp.spawn_position()) });
            return true;
        });

    if (!allies_too) {
        if (turn.self_index >= 0)
            turn.live_allies[static_cast<std::size_t>(turn.self_index)].position = cambc::self().position();
        turn.takeable.assign(camp_targets().size(), -1);
        return;
    }
    turn.allies = cambc::vision::champions(team::ally);
    turn.live_allies.clear();
    turn.self_index = -1;
    for (const auto& ally : turn.allies)
        attempt([&] {
            if (!ally.is_visible() || !ally.is_alive()) return false;
            if (ally == cambc::self()) turn.self_index = static_cast<int>(turn.live_allies.size());
            turn.live_allies.push_back({ ally.position(), ally.strength(), ally.focus(), ally.health() });
            return true;
        });

    turn.takeable.assign(camp_targets().size(), -1);
}

int distance_to_group(vec2 from, const camp_target& target) {
    int nearest = 1 << 20;
    for (auto tile : target.spawn_list) nearest = std::min(nearest, distance(from, tile));
    return nearest;
}

std::array<std::uint8_t, 8> read_claims();
int my_slot();
int claim_count();

// Can the allies near this group (including us) kill it before the pooled
// health runs out? Uses live stats, so it gets braver as champions buy items.
// Computed at most once per group per snapshot.
bool can_take(std::size_t index) {
    fuel_scope fuel_{fsec::can_take};
    auto& memo = turn.takeable[index];
    if (memo >= 0) return memo;

    const auto& target = camp_targets()[index];
    bool result = [&] {
        if (target.strength <= 0) return true;

        std::vector<monster_stats> camps; // live health where visible
        for (const auto& camp : turn.live_camps) {
            if (camp.group != static_cast<int>(index)) continue;
            if (camp.awake) return true; // fight already started: finish it
            camps.push_back({ camp.health, camp.strength });
        }
        if (camps.empty()) camps = target.members;

        // Allies within 6 tiles: close enough to join within a couple of turns.
        float dps = 0, pooled_health = 0;
        int present = 0;
        const auto& near = near_tiles(index);
        for (const auto& ally : turn.live_allies) {
            if (!near.is_set(ally.position)) continue;
            dps += ally.strength + ally.focus * params::focus_weight;
            pooled_health += ally.health;
            ++present;
        }
        // Trust the claim plan once the planned headcount has arrived.
        if (target.champions_needed <= max_claimants && present >= target.champions_needed) return true;
        if (fight_damage(camps, dps) < safety * pooled_health) return true;
        // v35: or once it's on its way. v31 waited at the group for the rest
        // of its claimants: in 15 traced server games its champions stood
        // idle next to a live camp on 9.6% of their turns (the top 20 teams:
        // 1.0%). Start if we claim the group, enough champions claim it, and
        // what's here can take the group's hits until they arrive.
        if (target.champions_needed > max_claimants) return false;
        const auto claims = read_claims();
        const auto mine = static_cast<std::uint8_t>(index + 1);
        if (claims[static_cast<std::size_t>(my_slot())] != mine) return false;
        int claimants = 0;
        for (int s = 0; s < claim_count(); ++s) claimants += claims[static_cast<std::size_t>(s)] == mine;
        if (claimants < target.champions_needed) return false;
        float strength = 0;
        for (const auto& camp : camps) strength += camp.strength;
        return strength * params::start_ahead_turns < safety * pooled_health;
    }();
    memo = result ? 1 : 0;
    return result;
}

// Round each group is next expected to be farmable, learned whenever we see
// it respawning. Group state is only readable while a spawn tile is in view.
std::vector<std::uint32_t>& ready_round() {
    static std::vector<std::uint32_t> rounds(camp_targets().size(), 0);
    return rounds;
}

// Champions see 8 tiles, and our ward 6 around it, so a group further than
// that from both can't be in view. Checking that first, then only the
// group's own spawn tiles, avoids a full-map bitboard AND per group:
// `spawns & visible` for every group was ~60% of a turn's fuel on lanes.
constexpr int vision_radius = 8;
constexpr int ward_vision = 6;
std::optional<vec2> my_ward; // where we last placed our ward

std::optional<cambc::map::camp_group_state> visible_state(const camp_target& target, vec2 here) {
    // Cheap bound first: one distance to the anchor, not one per spawn tile.
    const bool near_us = distance(here, target.anchor) <= vision_radius + target.extent;
    const bool near_ward = my_ward && distance(*my_ward, target.anchor) <= ward_vision + target.extent;
    if (!near_us && !near_ward) return std::nullopt;
    bool seen = false;
    for (auto tile : target.spawn_list)
        if (turn.visible.is_set(tile)) { seen = true; break; }
    if (!seen) return std::nullopt;
    try {
        return target.group.state();
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

constexpr std::uint32_t respawn_check_interval = 4;

void remember_respawns() {
    fuel_scope fuel_{fsec::respawns};
    const auto& targets = camp_targets();
    const auto now = cambc::round_number();
    const auto here = cambc::self().position();
    // Each group at most every few rounds: respawn timers run 40-60 rounds,
    // and a state query costs more than the rest of this loop together.
    static std::vector<std::uint32_t> last_checked(targets.size(), 0);
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (last_checked[i] && now < last_checked[i] + respawn_check_interval) continue;
        auto state = visible_state(targets[i], here);
        if (!state) continue;
        last_checked[i] = now;
        if (const auto* respawn = std::get_if<cambc::map::camp_group_respawning>(&*state))
            ready_round()[i] = now + static_cast<std::uint32_t>(std::max(respawn->timer, 1));
    }
}

// Standing on a defeated group's spawn tile is a capture in progress; leaving
// or chasing resets the five-round timer.
// Returns the group being captured, if any.
std::optional<std::size_t> capturing() {
    fuel_scope fuel_{fsec::capture};
    const auto here = cambc::self().position();
    const int index = group_at(here);
    if (index < 0) return std::nullopt;
    const auto state = visible_state(camp_targets()[static_cast<std::size_t>(index)], here);
    if (state && std::holds_alternative<cambc::map::camp_group_reward_available>(*state))
        return static_cast<std::size_t>(index);
    return std::nullopt;
}

// More allies don't speed a capture up; they only split the reward. Of the
// allies standing on the group, the first capture_stay (by tile, so every
// champion agrees without talking) hold it and the rest move on. v15 kept
// everyone on it for the five rounds, ~5% of all turns in the opening.
bool should_hold_capture(std::size_t group) {
    fuel_scope fuel_{fsec::capture};
    const auto& spawns = camp_targets()[group].spawns;
    const auto here = cambc::self().position();
    const auto key = [](vec2 p) { return p.y * cambc::map::width() + p.x; };
    int ahead = 0;
    for (const auto& ally : turn.live_allies)
        if (ally.position != here && spawns.is_set(ally.position) && key(ally.position) < key(here)) ++ahead;
    return ahead < params::capture_stay;
}

// Leave our ward next to a group we've just captured (never on its spawn
// tiles: an occupied spawn tile delays the respawn), so remember_respawns
// reads its real timer from afar and we don't walk back to check. Returns
// whether the ward is placed or no longer worth placing.
bool ward_group(std::size_t group) {
    auto& me = cambc::self();
    const auto& target = camp_targets()[group];
    if (my_ward && distance(*my_ward, target.anchor) <= 2 + target.extent) return true; // already watching it
    if (attempt([&] { return me.ward_cooldown() > 0; })) return false;                 // try again next turn
    cambc::bitboard tiles;
    if (!attempt([&] { tiles = me.ward_placement_tiles(); return true; })) return true;
    tiles &= ~(target.spawns | static_blocked() | cambc::vision::ward_tiles(team::ally));
    std::optional<vec2> best;
    for (auto tile : tiles.positions())
        if (!best || distance(tile, target.anchor) < distance(*best, target.anchor)) best = tile;
    if (!best || distance(*best, target.anchor) > target.extent + 3) return true; // walked away already
    if (attempt([&] { return me.place_ward(*best); })) my_ward = *best;
    return true;
}

// ---------------------------------------------------------------- team claims

// Shared memory byte i holds (claimed camp group + 1) for ally slot i, so
// champions spread across camps instead of splitting one reward five ways.
constexpr std::uint8_t no_claim = 0;
constexpr int claim_slots = 8;

int my_slot() {
    static const int slot = [] {
        const auto allies = cambc::champions(team::ally);
        for (std::size_t i = 0; i < allies.size(); ++i)
            if (allies[i] == cambc::self()) return static_cast<int>(i);
        return 0;
    }();
    return slot;
}

// One claim byte per champion; with five or fewer champions the spare bytes
// carry the team's latest enemy sighting (see share_sighting).
int claim_count() {
    static const int count = std::min(claim_slots, static_cast<int>(cambc::champions(team::ally).size()));
    return count;
}

std::array<std::uint8_t, 8> read_claims() {
    fuel_scope fuel_{fsec::claims};
    std::array<std::uint8_t, 8> claims{};
    attempt([&] { cambc::shared_memory.read(0, std::span{claims}); return true; });
    return claims;
}

void write_claim(std::uint8_t value) {
    fuel_scope fuel_{fsec::claims};
    const int slot = my_slot();
    if (slot >= claim_count()) return;
    attempt([&] { cambc::shared_memory.write(slot, std::span{&value, 1}); return true; });
}

// ---------------------------------------------------------------- enemy sightings

// Vision isn't shared, so champions pass on what they (or their wards) see:
// shared memory bytes 5-7 hold the team's latest sighting (x, y, round / 4).
// Each champion also keeps its own short list, adding the shared one each
// turn, so a sighting stays known after a teammate overwrites it.
constexpr std::size_t sighting_offset = 5;

struct sighting {
    vec2 position;
    std::uint32_t round;
};

std::vector<sighting>& sightings() {
    static std::vector<sighting> list;
    return list;
}

bool sightings_enabled() { return claim_count() <= static_cast<int>(sighting_offset); }

void remember_sighting(vec2 position, std::uint32_t round) {
    fuel_scope fuel_{fsec::sightings};
    auto& list = sightings();
    const auto now = cambc::round_number();
    std::erase_if(list, [&](const sighting& s) {
        return s.round + static_cast<std::uint32_t>(params::danger_memory) < now
               || (s.position == position && s.round <= round);
    });
    list.push_back({ position, round });
    if (list.size() > 24) list.erase(list.begin());
}

void share_sighting(vec2 position) {
    fuel_scope fuel_{fsec::sightings};
    const std::array<std::uint8_t, 3> bytes{ static_cast<std::uint8_t>(position.x), static_cast<std::uint8_t>(position.y),
                                             static_cast<std::uint8_t>((cambc::round_number() / 4) & 255u) };
    attempt([&] { cambc::shared_memory.write(sighting_offset, std::span{bytes}); return true; });
}

void read_shared_sighting() {
    fuel_scope fuel_{fsec::sightings};
    std::array<std::uint8_t, 3> bytes{};
    if (!attempt([&] { cambc::shared_memory.read(sighting_offset, std::span{bytes}); return true; })) return;
    if (bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 0) return; // never written
    // The latest round at or before now whose round / 4 matches the stored byte.
    const std::uint32_t quarter = cambc::round_number() / 4;
    const std::uint32_t seen = quarter - ((quarter - bytes[2]) & 255u);
    remember_sighting({ bytes[0], bytes[1] }, seen * 4);
}

// Was an enemy seen within danger_radius of this tile in the last danger_memory rounds?
bool dangerous(vec2 tile) {
    for (const auto& s : sightings())
        if (distance(s.position, tile) <= params::danger_radius
            && s.round + static_cast<std::uint32_t>(params::danger_memory) >= cambc::round_number())
            return true;
    return false;
}

// Same, within contest_radius: too close to start a fight with a monster (v21).
bool contested(vec2 tile) {
    for (const auto& s : sightings())
        if (distance(s.position, tile) <= params::contest_radius
            && s.round + static_cast<std::uint32_t>(params::danger_memory) >= cambc::round_number())
            return true;
    return false;
}

// v41 (from v22): no altar can be reached without killing a camp (the draft checks,
// draft memory byte 0 bit 2). Nobody banks on 02guardians, 02the-pack or
// 01boss_battle unless they break through, so those games mostly end on the
// gold tiebreak (gold earned): v21 went 7-30 in them. It chased gems it
// couldn't bank, then walked at the altar with 15 in hand for the rest of
// the game. In gold mode we farm gold and never head for an altar.
bool altar_walled_off() {
    static const bool on = [] {
        if (!params::gold_mode) return false;
        try {
            return cambc::draft_memory.size() > 0 && (std::to_integer<int>(cambc::draft_memory[0]) & 3) == 3;
        } catch (const std::exception&) {
            return false;
        }
    }();
    return on;
}

// v44: break through instead. On 02guardians and 01boss_battle the altar's
// only open neighbour is a monolith tile (20,000 health, 200 damage a turn).
// Killing it opens the altar until it respawns, its capture pays 200 gems,
// and any tribute beats a 0-0 gold tiebreak (gems are checked first). A
// local test sending champions in one at a time from round 400 killed it by
// round ~1000 after 32-41 deaths, so here the team gathers first.
std::optional<std::size_t> breach_target() {
    if (!params::breach_round || !altar_walled_off()) return std::nullopt;
    static const auto index = []() -> std::optional<std::size_t> {
        const auto& targets = camp_targets();
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (!targets[i].monolith || !targets[i].walkable) continue;
            for (auto altar : cambc::map::altars().positions())
                for (auto tile : targets[i].spawn_list)
                    if (distance(tile, altar) <= 1) return i;
        }
        return std::nullopt;
    }();
    return index;
}

// Last seen state of the breach monolith's group: 0 alive (or never seen),
// 1 dead with its reward waiting, 2 captured and respawning.
int breach_state() {
    static int state = 0;
    const auto index = breach_target();
    if (!index) return 0;
    static std::uint32_t checked = 0;
    if (checked != cambc::round_number()) {
        checked = cambc::round_number();
        if (const auto seen = visible_state(camp_targets()[*index], cambc::self().position()))
            state = std::holds_alternative<cambc::map::camp_group_respawning>(*seen)          ? 2
                  : std::holds_alternative<cambc::map::camp_group_reward_available>(*seen) ? 1
                                                                                           : 0;
    }
    return state;
}

// The monolith group to claim: from breach_round until it's captured.
std::optional<std::size_t> breach_group() {
    const auto index = breach_target();
    if (!index || cambc::round_number() < params::breach_round || breach_state() == 2) return std::nullopt;
    return index;
}

// Every live ally (us included) within breach_gather tiles of the monolith.
bool breach_gathered() {
    const auto index = breach_group();
    if (!index) return false;
    const auto anchor = camp_targets()[*index].anchor;
    for (const auto& ally : turn.live_allies)
        if (distance(ally.position, anchor) > params::breach_gather) return false;
    return true;
}

// Farm gold only while the monolith walls the altar off.
bool gold_mode() {
    return altar_walled_off() && breach_state() == 0;
}

// Nearest farmable group, favouring gems (gem_weight points each, v21) and
// groups teammates are already heading to (so we group up for packs). A group takes claims up to the
// number of champions it needs; clusters get one, elk packs several. Sticks
// with our current claim while it stays valid to avoid oscillating.
std::optional<std::size_t> choose_camp(std::optional<std::size_t> current) {
    fuel_scope fuel_{fsec::choose_camp};
    if (const auto b = breach_group()) return b;
    const auto& targets = camp_targets();
    const auto claims = read_claims();
    const auto now = cambc::round_number();
    const auto here = cambc::self().position();
    const int slot = my_slot();

    auto others_claiming = [&](std::size_t i) {
        int count = 0;
        for (int s = 0; s < claim_count(); ++s)
            if (s != slot && claims[s] == i + 1) ++count;
        return count;
    };
    // Allies with no claim (us included). Dead and banking allies hold no
    // claim either, so this overcounts a little.
    const int free_champions = [&] {
        int busy = 0;
        for (int s = 0; s < claim_count(); ++s)
            if (s != slot && claims[s] != no_claim) ++busy;
        return static_cast<int>(cambc::champions(team::ally).size()) - busy;
    }();
    // Champions like us it would take, by our live stats: shrinks as we buy
    // items, so a pack skipped early comes back into play later.
    const float my_dps = cambc::self().strength() + cambc::self().focus() * params::focus_weight;
    const float my_tank = cambc::self().max_health();
    // Our stats only change when we buy, so keep the estimates until they do:
    // recomputing them every call was ~10k fuel a turn on corridors.
    static std::vector<int> needed_cache;
    static float cached_dps = -1, cached_tank = -1;
    if (my_dps != cached_dps || my_tank != cached_tank) {
        needed_cache.assign(targets.size(), -1);
        cached_dps = my_dps;
        cached_tank = my_tank;
    }
    auto needed = [&](std::size_t i) {
        auto& n = needed_cache[i];
        if (n < 0) n = std::min(targets[i].champions_needed, estimate_needed(targets[i].members, my_dps, my_tank));
        return n;
    };
    std::vector<int> distance_cache(targets.size(), -1);
    auto distance_of = [&](std::size_t i) {
        auto& d = distance_cache[i];
        if (d < 0) d = distance_to_group(here, targets[i]);
        return d;
    };
    // A respawning group counts as available if it will be back by the time
    // we walk there (one tile per turn): on big maps champions spent 40-50% of
    // their turns walking, so leaving only once the timer expires wastes trips.
    auto available = [&](std::size_t i, bool allow_overfill) {
        if (targets[i].monolith || !targets[i].walkable) return false;
        // More than a full claim can cover: no headcount ever arrives, so
        // claiming it only means walking there and waiting. On corridors the
        // four-elk pack is the richest group, so all five champions kept
        // claiming it, waited 25 turns, left and came back (0 gems a game).
        if (needed(i) > max_claimants) return false;
        // Don't start a group the free champions can't fill: v12 sent the two
        // left over after a three-champion claim to a four-champion group,
        // where they waited 25 turns, gave up and walked to the next lane.
        if (!allow_overfill && others_claiming(i) + free_champions < needed(i)) return false;
        if (ready_round()[i] > now + static_cast<std::uint32_t>(distance_of(i))) return false;
        return allow_overfill || others_claiming(i) < std::min(targets[i].champions_needed, max_claimants);
    };

    // v41 (from v22): keep our claim unless champions in earlier slots fill
    // it. Two champions claiming a one-champion group on the same round both
    // saw it full and both dropped it; on 00packs v21's three champions
    // swapped between the two gem blocks every turn (which also reset their
    // give-up count) and banked 32 gems in 2000 rounds with no opponent.
    auto keep = [&](std::size_t i) {
        int earlier = 0;
        for (int s = 0; s < slot && s < claim_count(); ++s)
            if (claims[s] == i + 1) ++earlier;
        return earlier < std::min(targets[i].champions_needed, max_claimants) && available(i, true)
            && others_claiming(i) + free_champions >= needed(i);
    };
    if (current && keep(*current)) return current;

    // Gems win the game; gold-only clusters just buy items. With gems worth
    // only their face value in the score, a gold cluster next door beat a gem
    // group 10 tiles further: on pilgrimage (18 of 23 groups gold-only) the
    // ladder bot cleared 74 gold-only groups a game and 6.5 with gems, against
    // the opponent's 25 and 14, and went 1-21. So gem groups come first; a
    // gold-only group is taken on the way (within 6 tiles) or once every gem
    // group is full or respawning.
    auto gold_only = [&](std::size_t i) { return targets[i].gems == 0; };
    auto pick = [&](bool allow_overfill, bool gems_first) {
        std::optional<std::size_t> best;
        int best_score = 0;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (!available(i, allow_overfill)) continue;
            const int nearest = distance_of(i);
            if (gems_first && !gold_mode() && gold_only(i) && nearest > params::gold_detour) continue;
            // In gold mode a group is worth its gold, at a wolf's 90 gold per 22 gems.
            const float value = gold_mode() ? static_cast<float>(targets[i].gold) * 0.25f : static_cast<float>(targets[i].gems);
            const int score = nearest * params::distance_weight
                - static_cast<int>(params::gem_weight * value)
                - static_cast<int>(params::gold_weight * static_cast<float>(targets[i].gold))
                + static_cast<int>(params::effort_weight * targets[i].health / 1000.0f)
                - params::claim_bonus * std::min(others_claiming(i), 1)
                + (dangerous(targets[i].anchor) ? params::danger_penalty : 0)
                + (params::game_seed ? static_cast<int>((params::game_seed * 2654435761u ^ i * 40503u ^ now / 50) % 3) : 0);
            if (!best || score < best_score) { best = i; best_score = score; }
        }
        return best;
    };
    for (bool allow_overfill : { false, true })
        for (bool gems_first : { true, false })
            if (const auto best = pick(allow_overfill, gems_first)) return best;
    return std::nullopt;
}

// Hit the weakest camp in reach, but never wake a group we can't finish.
bool engage_camp_in_range_unguarded() {
    fuel_scope fuel_{fsec::engage};
    const auto here = cambc::self().position();
    const auto attack_tiles = cambc::self().attack_tiles();
    auto winnable = [](const seen_camp& camp) {
        // v21: an enemy will likely join a fight started next to them, and
        // the monster keeps hitting us while they do.
        if (!camp.awake && camp.strength > 0 && contested(camp.position)) return false;
        if (camp.group < 0) return true;
        const auto index = static_cast<std::size_t>(camp.group);
        if (breach_group() == index) return camp.awake || breach_gathered();
        return !camp_targets()[index].monolith && can_take(index);
    };

    const seen_camp* target = nullptr;
    for (const auto& camp : turn.live_camps)
        if (attack_tiles.is_set(camp.position) && (!target || camp.health < target->health) && winnable(camp))
            target = &camp;
    // Abilities reach 4 tiles, further than most basic attacks.
    if (!target)
        for (const auto& camp : turn.live_camps)
            if (distance(here, camp.position) <= 4 && (!target || camp.health < target->health) && winnable(camp))
                target = &camp;
    return target && hit(*target->camp);
}

bool engage_camp_in_range() {
    return attempt([] { return engage_camp_in_range_unguarded(); });
}

// Awake monsters within reach of us (attack range 3, plus a step): they're hitting us.
bool under_camp_attack() {
    const auto here = cambc::self().position();
    for (const auto& camp : turn.live_camps)
        if (camp.awake && distance(here, camp.position) <= 4) return true;
    return false;
}

// ---------------------------------------------------------------- gems

using params::bank_threshold;

// Enemy altar locks block our tributes (ours don't). v2 skipped any locked
// altar and wandered with a full bag; the ladder team placed 7-11 locks a game.
std::vector<vec2> enemy_lock_positions() {
    std::vector<vec2> result;
    attempt([&] {
        for (const auto& lock : cambc::vision::altar_locks(team::enemy)) result.push_back(lock.position());
        return true;
    });
    return result;
}

// Tribute at an adjacent altar, breaking an enemy lock on it with basic
// attacks (three hits) if needed; otherwise walk to the nearest altar,
// preferring ones we haven't seen locked.
void bank_gems() {
    fuel_scope fuel_{fsec::bank};
    auto& me = cambc::self();
    const auto locks = enemy_lock_positions();
    auto locked = [&](vec2 altar) { return std::find(locks.begin(), locks.end(), altar) != locks.end(); };

    // Altars and the tiles we can tribute from never change: build them once.
    // Rebuilding the rings each turn made a walk to the altar cost ~35k fuel a turn.
    static const auto altars = cambc::map::altars().positions();
    static const auto all_goals = [] {
        cambc::bitboard goals;
        goals.clear();
        for (auto altar : altars) goals |= tiles_around(altar, cambc::constants::submit_gems_range);
        return goals;
    }();

    const auto here = me.position();
    // v42: outside the altar pocket on a teleport-banking map, crystal in:
    // land on any free pocket tile within 3, else walk to the launch tile.
    // No crystal: recall to buy one (recall keeps the gems).
    if (const auto& plan = teleport_plan(); plan && !in_altar_pocket()) {
        const auto& crystal = me.consumables()[cambc::consumable_type::tp_crystal];
        if (attempt([&] { return crystal.count() == 0; })) {
            if (!cambc::map::spawn_region(team::ally).is_set(here)) attempt([&] { me.recall(); return true; });
            return;
        }
        const auto landing = tiles_around(here, 3) & tiles_around(plan->altar, plan->pocket_radius)
            & ~(static_blocked() | cambc::vision::camp_tiles() | cambc::vision::champion_tiles());
        for (auto tile : landing.positions())
            if (attempt([&] { return crystal.use(tile); })) return;
        move_towards_closest(tiles_around(plan->launch, 0));
        return;
    }
    bool any_locked = false;
    for (auto altar : altars) {
        const bool is_locked = locked(altar);
        any_locked |= is_locked;
        if (distance(here, altar) > cambc::constants::submit_gems_range) continue;
        if (!is_locked) {
            if (attempt([&] { me.submit_gems(altar); return true; })) return;
        } else if (me.can_attack()
                   && attempt([&] { me.attack(cambc::vision::altar_lock_at(altar)); return true; })) {
            return;
        }
    }
    // Prefer altars that are neither locked nor near a recent enemy sighting,
    // then any unlocked one, then any.
    bool any_dangerous = false;
    for (auto altar : altars) any_dangerous |= dangerous(altar);
    if (!any_locked && !any_dangerous) {
        move_towards_closest(all_goals);
        return;
    }
    cambc::bitboard safe_goals, open_goals;
    safe_goals.clear();
    open_goals.clear();
    for (auto altar : altars) {
        if (locked(altar)) continue;
        const auto ring = tiles_around(altar, cambc::constants::submit_gems_range);
        open_goals |= ring;
        if (!dangerous(altar)) safe_goals |= ring;
    }
    move_towards_closest(!safe_goals.is_empty() ? safe_goals : !open_goals.is_empty() ? open_goals : all_goals);
}

// Drop our altar lock on an altar where a visible enemy is channelling a
// tribute: placing a lock cancels their channel. Placement range is 2 tiles.
bool try_lock_enemy_tribute(const std::vector<cambc::champion>& enemies) {
    fuel_scope fuel_{fsec::lock};
    auto& me = cambc::self();
    const auto& lock = me.consumables()[cambc::consumable_type::altar_lock];
    if (attempt([&] { return lock.count() == 0; })) return false;

    const auto locks = enemy_lock_positions();
    for (const auto& enemy : enemies) {
        const bool tributing = attempt([&] { return enemy.is_visible() && enemy.is_submitting_gems(); });
        if (!tributing) continue;
        for (auto altar : cambc::map::altars().positions()) {
            if (distance(enemy.position(), altar) > cambc::constants::submit_gems_range) continue;
            if (distance(me.position(), altar) > 2) continue;
            if (attempt([&] { return cambc::vision::has_altar_lock(altar); })) continue;
            if (attempt([&] { return lock.use(altar); })) return true;
        }
    }
    return false;
}

} // namespace

// Scouting, as the top teams do it (they move each champion's ward every ~14
// rounds; 31% land at camp groups, 29% near altars, 79% on their own half):
// carry the ward ahead to where we're heading, so we see a camp group's
// state and any enemies around it before we arrive.
void Bot::scout_ward() {
    fuel_scope fuel_{fsec::ward};
    if (params::ward_mode != 2) return;
    auto& me = cambc::self();
    const auto now = cambc::round_number();
    if (last_ward_round && now < last_ward_round + static_cast<std::uint32_t>(params::ward_interval)) return;
    // A tribute or recall started this turn allows no other action (engine
    // error 35, v33).
    if (me.is_submitting_gems() || me.is_recalling()) return;

    std::optional<vec2> heading;
    const auto here = me.position();
    if (banking) {
        for (auto altar : cambc::map::altars().positions())
            if (!heading || distance(here, altar) < distance(here, *heading)) heading = altar;
    } else if (claimed_camp) {
        heading = camp_targets()[*claimed_camp].anchor;
    }
    if (!heading) return;
    if (attempt([&] { return me.ward_cooldown() > 0; })) return;

    cambc::bitboard tiles;
    if (!attempt([&] { tiles = me.ward_placement_tiles(); return true; })) return;
    tiles &= ~(static_blocked() | cambc::vision::ward_tiles(team::ally));
    std::optional<vec2> best;
    for (auto tile : tiles.positions()) {
        if (group_at(tile) >= 0) continue; // an occupied spawn tile delays a group's respawn
        if (!best || distance(tile, *heading) < distance(*best, *heading)) best = tile;
    }
    if (!best || distance(*best, *heading) > distance(here, *heading)) return; // only ever ahead of us
    if (my_ward && distance(*my_ward, *best) <= 1) return;                     // already about there
    if (attempt([&] { return me.place_ward(*best); })) {
        my_ward = *best;
        last_ward_round = now;
    }
}

// ---------------------------------------------------------------- activity log

// What a turn was spent on (params::activity_log). Each branch of play_turn
// sets `activity` before it returns; the recorder counts it at turn end.
enum class activity {
    dead, recalling, tributing, channel, healing, tribute_start, retreat, fight, capture,
    to_altar, chase, shop_recall, hit_camp, to_camp, waiting, wait_recall, no_camp, count
};
constexpr const char* activity_names[] = {
    "dead", "recalling", "tributing", "channel", "healing", "tribute_start", "retreat", "fight", "capture",
    "to_altar", "chase", "shop_recall", "hit_camp", "to_camp", "waiting", "wait_recall", "no_camp",
};
static_assert(std::size(activity_names) == static_cast<std::size_t>(activity::count));

activity current_activity = activity::waiting;

// Counts this turn's activity on destruction; every 100 rounds prints one
// line of running totals: "ACT <round> <champion> <name>=<turns> ...".
struct activity_recorder {
    ~activity_recorder() {
        if (!params::activity_log) return;
        static std::array<std::uint32_t, static_cast<std::size_t>(activity::count)> turns{};
        static std::uint32_t next_print = 100;
        ++turns[static_cast<std::size_t>(current_activity)];
        const auto now = cambc::round_number();
        if (now < next_print) return;
        next_print = (now / 100 + 1) * 100;
        std::cout << "ACT " << now << ' ' << cambc::to_string(cambc::self().champion_name());
        for (std::size_t i = 0; i < turns.size(); ++i) std::cout << ' ' << activity_names[i] << '=' << turns[i];
        std::cout << std::endl;
    }
};

void Bot::play_turn() {
    // Tuning games only measure the opening, so end them early (statistics
    // are only written for finished games).
    if (params::resign_round && cambc::round_number() >= params::resign_round) cambc::resign();
    moved_this_turn = false;
    cast_exclusive_this_turn = false;
    auto& me = cambc::self();
    current_activity = activity::waiting;
    // Fuel log: start the turn's accounting; charge and count it at the end
    // (constructed first, so destroyed after every other turn-end guard).
    struct fuel_turn {
        std::uint64_t start = 0;
        fuel_turn() {
            if (!params::fuel_log) return;
            start = fuel_mark = cambc::fuel_remaining();
            fuel_current = fsec::other;
        }
        ~fuel_turn() {
            if (!params::fuel_log) return;
            fuel_charge();
            static std::uint32_t turns = 0, heavy = 0, next_print = 100;
            ++turns;
            if (start > fuel_mark && start - fuel_mark > 90000) ++heavy;
            const auto now = cambc::round_number();
            if (now < next_print) return;
            next_print = (now / 100 + 1) * 100;
            std::cout << "FUEL " << now << ' ' << cambc::to_string(cambc::self().champion_name()) << " turns=" << turns
                      << " heavy=" << heavy;
            for (std::size_t i = 0; i < fuel_spent.size(); ++i) std::cout << ' ' << fsec_names[i] << '=' << fuel_spent[i];
            std::cout << std::endl;
        }
    } record_fuel;
    activity_recorder record_activity;

    // Dead champions still get a turn: spend it shopping.
    if (!me.is_alive()) {
        current_activity = activity::dead;
        write_claim(no_claim);
        claimed_camp.reset();
        buy_items();
        return;
    }

    if (!initialized) {
        attempt([&] { me.set_priority(priority_for(me.champion_name())); return true; });
        initialized = true;
    }

    refresh_vision();
    remember_respawns();

    // Leave channels running and skip turns where we cannot act at all.
    if (me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()
        || (!me.can_move() && !me.can_attack() && !me.can_cast())) {
        current_activity = me.is_recalling() ? activity::recalling
                         : me.is_submitting_gems() ? activity::tributing : activity::channel;
        return;
    }

    // Move our ward ahead once this turn's decisions are made, whichever
    // branch below returns.
    struct at_turn_end {
        Bot* bot;
        ~at_turn_end() { bot->scout_ward(); }
    } scout_after{ this };

    auto enemies = exposed(cambc::vision::champions(team::enemy));
    turn.enemy_in_sight = !enemies.empty(); // before the cut to 8 tiles: our ward's sightings count too
    // Pass the nearest enemy we see (with our own eyes or our ward) to the
    // team, and pick up what teammates saw.
    if (sightings_enabled()) {
        read_shared_sighting();
        std::optional<vec2> nearest;
        for (const auto& enemy : enemies)
            attempt([&] {
                const auto p = enemy.position();
                if (!nearest || distance(me.position(), p) < distance(me.position(), *nearest)) nearest = p;
                return true;
            });
        if (nearest) {
            remember_sighting(*nearest, cambc::round_number());
            share_sighting(*nearest);
        }
    }
    // Enemies seen only through our ward are far away; they shouldn't stop us
    // shopping, banking or capturing.
    std::erase_if(enemies, [&](const cambc::champion& enemy) {
        return !attempt([&] { return distance(me.position(), enemy.position()) <= vision_radius; });
    });
    const bool at_spawn = cambc::map::spawn_region(team::ally).is_set(me.position());
    const auto* threat = weakest_within(enemies, params::threat_radius);

    // Tavi's passive lets him buy shards anywhere on the map.
    if (!at_spawn && me.passive() == cambc::passive_type::remote_shop) buy_items();

    if (at_spawn) {
        buy_items();
        // Spawn heals us; leave topped up instead of walking out half dead.
        if (!threat && me.health() < me.max_health() * params::spawn_heal_health) { current_activity = activity::healing; return; }
    }

    const float health_fraction = me.health() / me.max_health();

    // Damage doesn't interrupt a tribute (only stuns, death or a new lock do),
    // so with gems in hand next to an altar, start the channel before anything
    // else: retreating from a contested altar loses the trip and often the bag.
    if (me.gem_count() > 0 && me.can_attack()) {
        const auto locks = enemy_lock_positions();
        for (auto altar : cambc::map::altars().positions())
            if (distance(me.position(), altar) <= cambc::constants::submit_gems_range
                && std::find(locks.begin(), locks.end(), altar) == locks.end()
                && attempt([&] { me.submit_gems(altar); return true; })) {
                current_activity = activity::tribute_start;
                write_claim(no_claim);
                return;
            }
    }

    // Retreat only when badly hurt. v4 also backed off whenever it looked
    // outmatched; the teams beating it on the ladder just keep fighting, and a
    // local bot playing their way beat v4 24 of 34 games.
    if (!at_spawn && health_fraction < params::retreat_health) {
        current_activity = activity::retreat;
        write_claim(no_claim);
        claimed_camp.reset();
        // Damage cancels recall, so first walk out of reach: monsters don't
        // chase, and enemies further than 4 tiles need a turn to re-engage.
        if (threat || under_camp_attack()) {
            if (move_towards_closest(cambc::map::spawn_region(team::ally))) return;
            if (threat) hit(*threat);
            return;
        }
        if (health_fraction < 0.7f) attempt([&] { me.recall(); return true; });
        else move_towards_closest(cambc::map::spawn_region(team::ally));
        return;
    }

    try_heal_support();
    try_lock_enemy_tribute(enemies);

    // Fight back against anyone already in reach.
    if (threat && hit(*threat)) { current_activity = activity::fight; return; }

    // Hold an in-progress capture: leaving resets the timer. Once our capture
    // ends (reward claimed), ward the group to watch its respawn.
    const auto capture = capturing();
    if (params::ward_mode == 1 && last_capture && capture != last_capture) pending_ward = last_capture;
    last_capture = capture;
    if (pending_ward && ward_group(*pending_ward)) pending_ward.reset();
    if (capture) {
        if (!enemies.empty() || should_hold_capture(*capture)) {
            current_activity = activity::capture;
            engage_camp_in_range();
            return;
        }
        // An ally holds it: move on. It isn't farmable again until it
        // respawns, and the holder wards it, not us.
        last_capture.reset();
        ready_round()[*capture] = cambc::round_number() + 6;
        claimed_camp.reset();
        write_claim(no_claim);
        waiting_turns = 0;
    }

    // Bank before carrying enough to be worth killing us for. Once we decide
    // to bank we stay committed until the bag is empty: in v3, a champion that
    // stepped toward an altar was pulled back to its camp claim next turn, and
    // shuffled between the two all game with gems in hand.
    // Hurt with a small bag, bank only if someone could take it from us.
    // v8 banked on any gems once below 60% health: in the first 80 rounds
    // (no enemies around yet) that started 34 altar trips across 12 maps with
    // a median bag of 22 gems, 9% of all opening turns plus the walks back.
    // Low health on its own is handled by the retreat at 35%.
    const bool hurt = me.health() < me.max_health() * params::hurt_health;
    // v42: a teleport trip (walk, 3-turn channel, recall home) costs more
    // than a walk, so bank bigger bags.
    const std::uint32_t threshold = teleport_plan() ? std::max<std::uint32_t>(bank_threshold, params::teleport_bank_gems)
                                                    : bank_threshold;
    const bool small_bag = me.gem_count() < threshold; // one wolf group pays 22
    if (me.gem_count() == 0) banking = false;
    if (me.gem_count() >= threshold || (me.gem_count() > 0 && hurt && (!small_bag || !enemies.empty())))
        banking = true;
    if (gold_mode()) banking = false;
    if (banking) {
        current_activity = activity::to_altar;
        write_claim(no_claim);
        claimed_camp.reset();
        waiting_turns = 0;
        bank_gems();
        return;
    }
    // v42: tributed inside the altar pocket; there's no way out on foot.
    if (in_altar_pocket()) {
        current_activity = activity::recalling;
        attempt([&] { me.recall(); return true; });
        return;
    }

    // Hunt: go after the weakest enemy within 8 tiles. (v4 only chased with a
    // clear power edge; guarding against bad odds tested no better than this.)
    // v21: in the opening, chase only a weakened enemy or one we outnumber.
    auto worth_chasing = [&](const cambc::champion& target) {
        if (cambc::round_number() >= params::cautious_rounds) return true;
        return attempt([&] {
            if (target.health() < target.max_health() * 0.5f) return true;
            const auto at = target.position();
            int ours = 0, theirs = 0;
            for (const auto& ally : turn.live_allies)
                if (distance(ally.position, at) <= params::threat_radius + 2) ++ours;
            for (const auto& enemy : enemies)
                if (distance(enemy.position(), at) <= params::threat_radius + 2) ++theirs;
            return ours > theirs;
        });
    };
    if (const auto* target = weakest_within(enemies, params::hunt_radius); target && worth_chasing(*target)) {
        if (try_dash_toward(*target)) { current_activity = activity::chase; hit(*target); return; }
        if (move_towards_closest(tiles_around(target->position(), me.attack_range()))) { current_activity = activity::chase; hit(*target); return; }
    }

    // Go shopping once a full emblem's worth of gold is waiting. Recall keeps
    // carried gems, so a small bag doesn't wait (v19 recalled only with none;
    // a full bag is banked above first).
    // v36: not with a camp monster awake next to us; finish it, capture, then go.
    if (!at_spawn && me.gold_count() >= shop_threshold() && enemies.empty() && !under_camp_attack()) {
        current_activity = activity::shop_recall;
        write_claim(no_claim);
        claimed_camp.reset();
        attempt([&] { me.recall(); return true; });
        return;
    }

    if (engage_camp_in_range()) { current_activity = activity::hit_camp; waiting_turns = 0; return; }


    const auto previous = claimed_camp;
    claimed_camp = choose_camp(claimed_camp);
    if (claimed_camp != previous) waiting_turns = 0;
    if (!claimed_camp) {
        current_activity = activity::no_camp;
        write_claim(no_claim);
        if (me.gem_count() > 0 && !gold_mode()) { current_activity = activity::to_altar; banking = true; bank_gems(); }
        return;
    }
    write_claim(static_cast<std::uint8_t>(*claimed_camp + 1));

    const auto& target = camp_targets()[*claimed_camp];
    // v35: an occupied spawn tile delays the whole group's respawn, so while
    // the group is respawning wait next to it, not on it. v31 walked onto the
    // tiles and waited there: 46% of its waiting turns in 6 local games were
    // at a group with no live monster, often until give_up_turns ran out.
    // (A defeated group still holding its reward is captured by standing on
    // its tiles, so only a respawning one counts.)
    const bool no_monster = std::none_of(turn.live_camps.begin(), turn.live_camps.end(),
                                         [&](const seen_camp& c) { return c.group == static_cast<int>(*claimed_camp); });
    const auto state = no_monster ? visible_state(target, me.position()) : std::nullopt;
    const bool respawning = state && std::holds_alternative<cambc::map::camp_group_respawning>(*state);
    // v44: wait for the team just outside the breach monolith's reach, then
    // go in together (it hits the nearest champion).
    breaching = false;
    if (breach_group() == claimed_camp && breach_state() == 0) {
        const bool awake = std::any_of(turn.live_camps.begin(), turn.live_camps.end(), [&](const seen_camp& c) {
            return c.group == static_cast<int>(*claimed_camp) && c.awake;
        });
        if (!awake && !breach_gathered()) {
            const auto ring = tiles_around(target.anchor, params::breach_gather)
                & ~tiles_around(target.anchor, monolith_range) & ~static_blocked();
            current_activity = activity::waiting;
            if (!ring.is_set(me.position())) move_towards_closest(ring, true);
            return;
        }
        breaching = true;
    }
    // v41 (from v22): walk next to the group's live monsters we can see, and
    // to its spawn tiles only when we see none (to find it, or to capture).
    // Standing on a spawn tile isn't being in reach of the whole group: on
    // 00the-line (23 gem clusters in a row) v21 cleared the end it reached,
    // stood there with the next live cluster 4 tiles away and waited for
    // help. Next to the monster rather than anywhere in range, and remembered
    // while bushes hide it: from some tiles by the line we see no camp at all.
    // A few board operations, not one per monster (each SDK call costs fuel).
    cambc::bitboard reach;
    reach.clear();
    static cambc::bitboard last_reach = reach;
    static cambc::bitboard last_monsters = reach;
    static std::optional<std::size_t> last_reach_for;
    if (!respawning) {
        const auto occupied = cambc::vision::camp_tiles();
        const auto monsters = target.spawns & occupied;
        static cambc::distance_field one_step;
        one_step.compute(static_blocked(), monsters, reach, 1);
        reach &= ~occupied; // inside a pack, the next wolf's neighbours are wolves
        if (!reach.is_empty()) {
            last_reach = reach;
            last_monsters = monsters;
            last_reach_for = claimed_camp;
        } else if (last_reach_for == claimed_camp && (last_monsters & turn.visible).is_empty()) {
            reach = last_reach;
        } else {
            last_reach_for.reset();
        }
    }
    // No path into reach (or none seen): head for the spawn tiles as v38 did.
    if ((!reach.is_empty() && move_towards_closest(reach, true))
        || (!reach.is_set(me.position()) && move_towards_closest(respawning ? waiting_tiles(*claimed_camp) : target.spawns, true))) {
        current_activity = activity::to_camp;
        engage_camp_in_range();
        return;
    }

    // Arrived but the group is too strong for who's here. Don't idle: bank
    // what we carry, or go heal and shop, while the rest of the claimants walk
    // over. Give the group up for a while if they still don't show.
    // The give-up check comes first: in v3 it sat after the bank branch's
    // return and never ran, so champions waited at one camp for 200+ turns.
    // v38: give up sooner when no teammate claims the group. choose_camp counts
    // every claim-less ally (dead, banking, recalling too) as free to come, so
    // a lone champion claimed groups nobody joined: in a server game on
    // 00reverse_spiral Marcella stood 34 rounds at a two-wolf group alone.
    const bool alone = !respawning && [&] {
        const auto claims = read_claims();
        for (int s = 0; s < claim_count(); ++s)
            if (s != my_slot() && claims[static_cast<std::size_t>(s)] == *claimed_camp + 1) return false;
        return true;
    }();
    if (++waiting_turns > (alone ? params::lonely_give_up_turns : params::give_up_turns)) {
        ready_round()[*claimed_camp] = cambc::round_number() + params::give_up_cooldown;
        claimed_camp.reset();
        waiting_turns = 0;
        write_claim(no_claim);
        return;
    }
    if (waiting_turns > 5 && me.gem_count() >= bank_threshold && !gold_mode()) {
        current_activity = activity::to_altar;
        banking = true;
        write_claim(no_claim);
        claimed_camp.reset();
        waiting_turns = 0;
        bank_gems();
        return;
    }
    if (waiting_turns > 5 && enemies.empty()
        && (me.health() < me.max_health() * 0.8f || me.gold_count() >= shop_threshold())) {
        current_activity = activity::wait_recall;
        write_claim(no_claim);
        claimed_camp.reset();
        waiting_turns = 0;
        attempt([&] { me.recall(); return true; });
        return;
    }
}
