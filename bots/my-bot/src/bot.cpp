// Champion decisions. main.cpp dispatches here after the draft.
#include <cambc.h>
#include "bot.h"
#include <algorithm>
#include <array>
#include <utility>
#include <variant>
#include <vector>

using cambc::vec2;
using cambc::team;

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
cambc::bitboard blocked_tiles() {
    auto blocked = cambc::map::walls() | cambc::map::holes() | cambc::map::altars()
        | cambc::map::spawn_region(team::enemy) | cambc::vision::champion_tiles()
        | cambc::vision::camp_tiles() | cambc::vision::teleport_tiles();
    blocked.set(cambc::self().position(), false);
    return blocked;
}

bool move_towards_closest(cambc::bitboard goals) {
    auto& me = cambc::self();
    if (!me.can_move() || goals.is_set(me.position()))
        return false;

    // Only free goals or occupied camp tiles can seed the field.
    const auto blocked = blocked_tiles();
    goals &= ~blocked | cambc::vision::camp_tiles();
    if (goals.is_empty())
        return false;
    if (goals.count() == 1 && !blocked.is_set(goals.positions()[0]))
        return me.move_towards(goals.positions()[0]);

    // Expand from the goals until our current tile is reached.
    const auto path_walls = blocked & ~goals;
    cambc::distance_field field;
    cambc::bitboard visited;
    field.compute_to(path_walls, goals, tiles_around(me.position(), 0), visited);

    // Choose a reachable step with a smaller distance to the goal.
    auto step = me.position();
    for (auto tile : blocked.reachable_tiles(step, me.base_stats().base_move_speed).positions())
        if (field.get(tile) < field.get(step)) step = tile;

    return step != me.position() && me.move_absolute(step);
}

// Shard family tuned per champion's kit rather than a random stat:
// - Ryth/Marcella are our frontline; durability health keeps them alive,
//   and Ryth's passive also turns bonus health straight into strength.
// - Vendetta/Stellar are our damage; monster shards speed up camp clears,
//   which both snowballs Vendetta's kill-reset and funds the team earlier.
// - Willow's heal scales with focus, so durability focus keeps her casting
//   through poke rather than dying before she's useful.
cambc::item_type primary_shard_for(cambc::champion_type type) {
    using item = cambc::item_type;
    switch (type) {
        case cambc::champion_type::ryth:     return item::durability_shard_of_health;
        case cambc::champion_type::marcella: return item::durability_shard_of_health;
        case cambc::champion_type::vendetta: return item::monster_shard_of_strength;
        case cambc::champion_type::stellar:  return item::monster_shard_of_focus;
        case cambc::champion_type::willow:   return item::durability_shard_of_focus;
        default:                             return item::power_shard_of_strength;
    }
}

// Turn order within the team: frontline locks a target down first, the
// executioner follows up, ranged burst pokes from range, the healer reacts
// last once it can see what actually needs healing this round.
std::int32_t priority_for(cambc::champion_type type) {
    switch (type) {
        case cambc::champion_type::ryth:
        case cambc::champion_type::marcella: return 100;
        case cambc::champion_type::vendetta: return 70;
        case cambc::champion_type::stellar:  return 50;
        case cambc::champion_type::willow:   return 30;
        default:                             return 50;
    }
}

void buy_items() {
    auto& me = cambc::self();
    const auto item = primary_shard_for(me.champion_name());
    const unsigned count = me.gold_count() / item.cost();
    if (count && me.can_buy(item, count)) me.buy(item, count);
}

// Damage/CC/AOE abilities only: cast on `target` if a slot is ready, in
// range, and allowed to hit this target type. Ground-targeted abilities
// (area stun, area damage) land on the target's tile; unit-targeted ones
// cast directly on it. Returns whether our one cast this turn was spent.
template <class Target>
bool try_damage_ability_on(const Target& target) {
    auto& me = cambc::self();
    if (!me.can_cast() || !target.is_visible() || target.health() <= 0) return false;

    constexpr bool is_champion = std::is_same_v<Target, cambc::champion>;
    for (auto& ability : me.abilities()) {
        if (!ability.is_ready()) continue;
        if (!ability.is_damage() && !ability.is_aoe_damage() && !ability.is_cc()) continue;
        if (is_champion ? !ability.can_target_enemies() : !ability.can_target_camps()) continue;
        if (!ability.valid_tiles().is_set(target.position())) continue;

        if (ability.can_target_ground()) {
            if (ability.use(target.position())) return true;
        } else if (ability.use(target)) {
            return true;
        }
    }
    return false;
}

// Heal the most hurt visible ally in range, if any ability slot can.
bool try_heal_support() {
    auto& me = cambc::self();
    if (!me.can_cast()) return false;

    // Named so `best` stays valid after the inner loop: a pointer into a
    // temporary bound only to a range-for would dangle once that loop ends.
    const auto allies = cambc::vision::champions(team::ally);

    for (auto& ability : me.abilities()) {
        if (!ability.is_ready() || !ability.is_heal() || !ability.can_target_allies()) continue;
        const auto tiles = ability.valid_tiles();

        const cambc::champion* best = nullptr;
        float worst_fraction = 0.8f; // only bother healing below 80% health
        for (auto& ally : allies) {
            if (!ally.is_visible() || !ally.is_alive() || !tiles.is_set(ally.position())) continue;
            const float fraction = ally.health() / ally.max_health();
            if (fraction < worst_fraction) { worst_fraction = fraction; best = &ally; }
        }
        if (best) return ability.use(*best);
    }
    return false;
}

// Dash onto a tile within our basic attack range of `target`, if a ready
// dash slot can reach one. Picks the closest such tile to avoid overshooting
// past support or into the enemy's own attack range.
bool try_dash_toward(const cambc::champion& target) {
    auto& me = cambc::self();
    if (!me.can_cast()) return false;

    for (auto& ability : me.abilities()) {
        if (!ability.is_ready() || !ability.is_dash()) continue;
        const auto landing = ability.valid_tiles() & tiles_around(target.position(), me.attack_range()) & ~blocked_tiles();
        if (landing.is_empty()) continue;

        auto best = landing.positions()[0];
        for (auto tile : landing.positions())
            if (distance(me.position(), tile) < distance(me.position(), best)) best = tile;
        if (ability.use(best)) return true;
    }
    return false;
}

// Fight the lowest-health visible enemy champion instead of whichever one
// happened to be first. Order per turn: ability burst, then basic attack,
// then (only if the cast above wasn't used) an attack-reset for a second
// hit — abilities and attacks are independent allowances, but both slots
// share a single successful cast. If nothing is in range, dash or step
// toward the target, unless we're hurt and alone, in which case don't chase.
bool engage_enemies() {
    auto& me = cambc::self();
    const auto enemies = cambc::vision::champions(team::enemy);

    const cambc::champion* target = nullptr;
    for (auto& enemy : enemies)
        if (enemy.is_visible() && enemy.is_alive() && (!target || enemy.health() < target->health()))
            target = &enemy;
    if (!target) return false;

    const bool cast_used = try_damage_ability_on(*target);
    const auto attack_tiles = me.attack_tiles();

    if (me.can_attack() && attack_tiles.is_set(target->position())) {
        me.attack(*target);

        if (!cast_used && target->health() > 0) {
            for (auto& ability : me.abilities()) {
                if (!ability.is_ready() || !ability.is_attack_reset() || !me.can_cast()) continue;
                ability.use();
                if (me.can_attack() && target->is_visible() && attack_tiles.is_set(target->position()) && target->health() > 0)
                    me.attack(*target);
                break;
            }
        }
        return true;
    }

    if (cast_used) return true;

    if (try_dash_toward(*target)) {
        if (me.can_attack() && me.attack_tiles().is_set(target->position()) && target->health() > 0)
            me.attack(*target);
        return true;
    }

    // Don't commit to closing distance while hurt without backup nearby.
    const auto allies = cambc::vision::champions(team::ally);
    const bool allies_nearby = std::any_of(allies.begin(), allies.end(),
        [&](auto& ally) { return ally.is_alive() && distance(ally.position(), target->position()) <= 5; });
    if (me.health() < me.max_health() * 0.6f && !allies_nearby) return false;

    move_towards_closest(tiles_around(target->position(), me.attack_range()));
    return true;
}

// Ability burst + basic attack on a camp already in range, same priority
// as champion combat: ability first, then attack, lowest-health target.
bool engage_camp_in_range() {
    auto& me = cambc::self();
    const auto attack_tiles = me.attack_tiles();

    // Named so `target` stays valid below: a pointer into a temporary bound
    // only to this range-for would dangle once the loop ends.
    const auto camps = cambc::vision::camps();
    const cambc::camp* target = nullptr;
    for (auto& camp : camps)
        if (camp.is_visible() && camp.health() > 0 && attack_tiles.is_set(camp.position())
            && (!target || camp.health() < target->health()))
            target = &camp;
    if (!target) return false;

    try_damage_ability_on(*target);
    if (me.can_attack() && attack_tiles.is_set(target->position())) me.attack(*target);
    return true;
}

void farm_camps() {
    if (engage_camp_in_range()) return;

    // Cache fixed spawn locations; only visible respawn state changes each turn.
    static const auto camp_groups = [] {
        std::vector<std::pair<cambc::map::camp_group, cambc::bitboard>> groups;
        for (const auto& group : cambc::map::camp_groups()) groups.emplace_back(group, group.spawn_tiles());
        return groups;
    }();
    static const auto camp_spawns = [] {
        cambc::bitboard tiles;
        tiles.clear();
        for (const auto& [group, spawns] : camp_groups) tiles |= spawns;
        return tiles;
    }();
    auto goals = camp_spawns;
    const auto visible = cambc::vision::visible_tiles();
    for (const auto& [group, spawns] : camp_groups)
        if (!(spawns & visible).is_empty()
            && std::holds_alternative<cambc::map::camp_group_respawning>(group.state()))
            goals &= ~spawns;

    // Fresh vision after movement may reveal a camp already in range.
    if (move_towards_closest(goals))
        engage_camp_in_range();
}

void Bot::play_turn() {
    auto& me = cambc::self();

    if (!initialized) {
        me.set_priority(priority_for(me.champion_name()));
        initialized = true;
    }

    // Leave channels running and skip turns where we cannot act at all.
    if (!me.is_alive() || me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()
        || (!me.can_move() && !me.can_attack() && !me.can_cast()))
        return;

    // Shop before leaving spawn.
    const bool at_spawn = cambc::map::spawn_region(team::ally).is_set(me.position());
    if (at_spawn)
        buy_items();

    // Recall immediately when badly hurt away from spawn.
    if (!at_spawn && me.health() < me.max_health() * 0.35f) {
        me.recall();
        return;
    }

    // Support action first (doesn't consume the attack allowance).
    if (try_heal_support()) return;

    // Fight anything visible before farming or banking.
    if (engage_enemies()) return;

    // Bank any carried gems before farming.
    if (me.gem_count() > 0) {
        // Union all altar approach tiles: the field chooses the nearest reachable altar.
        cambc::bitboard goals;
        goals.clear();
        for (auto altar : cambc::map::altars().positions()) {
            if (distance(me.position(), altar) <= cambc::constants::submit_gems_range
                && !cambc::vision::has_altar_lock(altar)) {
                    me.submit_gems(altar);
                    return;
                }
            if (!cambc::vision::has_altar_lock(altar)) goals |= tiles_around(altar, cambc::constants::submit_gems_range);
        }
        move_towards_closest(goals);
        return;
    }

    farm_camps();
}
