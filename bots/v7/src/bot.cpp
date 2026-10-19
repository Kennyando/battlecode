// Champion decisions. main.cpp dispatches here after the draft.
#include <cambc.h>
#include "bot.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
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
    float health;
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
    std::vector<signed char> takeable;   // per group, -1 = not computed yet
} turn;
void refresh_vision();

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
cambc::bitboard blocked_tiles() {
    auto blocked = cambc::map::walls() | cambc::map::holes() | cambc::map::altars()
        | cambc::map::spawn_region(team::enemy) | cambc::vision::champion_tiles()
        | cambc::vision::camp_tiles() | cambc::vision::teleport_tiles();
    blocked.set(cambc::self().position(), false);
    return blocked;
}

// `avoid` marks tiles the route must not pass through (but may end on). If
// it cuts us off from every goal, no move is made and the caller can retry
// with a smaller avoid set.
bool move_towards_closest(cambc::bitboard goals, const cambc::bitboard* avoid = nullptr) {
    auto& me = cambc::self();
    if (cast_exclusive_this_turn || !me.can_move() || goals.is_set(me.position()))
        return false;

    // Only free goals or occupied camp tiles can seed the field.
    const auto blocked = blocked_tiles();
    goals &= ~blocked | cambc::vision::camp_tiles();
    if (goals.is_empty())
        return false;

    bool moved = false;
    if (!avoid && goals.count() == 1 && !blocked.is_set(goals.positions()[0])) {
        moved = attempt([&] { return me.move_towards(goals.positions()[0]); });
    } else {
        // Expand from the goals until our current tile is reached.
        auto path_walls = blocked & ~goals;
        if (avoid) {
            path_walls |= *avoid & ~goals;
            path_walls.set(me.position(), false);
        }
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
        refresh_vision(); // new position, new vision
    }
    return moved;
}

// ---------------------------------------------------------------- roles

enum class stat { strength, focus, health };

stat primary_stat(cambc::champion_type type) {
    using t = cambc::champion_type;
    switch (type) {
        // Top-10 teams: Ren buys Focus (his stun and dash-ins scale with it)
        // and Ryth buys Strength; v6 had them the other way round.
        case t::marcella: return stat::health;
        case t::cassi:
        case t::stellar:
        case t::prism:
        case t::tavi:
        case t::ren:
        case t::willow:   return stat::focus;
        default:          return stat::strength;
    }
}

// Within the team: frontline engages first, damage follows.
std::int32_t priority_for(cambc::champion_type type) {
    using t = cambc::champion_type;
    switch (type) {
        case t::ryth:     return 100;
        case t::varg:     return 90;
        case t::issac:    return 80;
        case t::vendetta: return 70;
        case t::cassi:    return 60;
        default:          return 50;
    }
}

// ---------------------------------------------------------------- shopping

struct shard_path {
    cambc::item_type monster_shard, monster_emblem, jungle_shard, jungle_emblem, power_shard, power_emblem;
};

shard_path path_for(stat s) {
    using i = cambc::item_type;
    switch (s) {
        case stat::focus:
            return { i::monster_shard_of_focus, i::monster_emblem_of_focus, i::jungle_shard_of_focus,
                     i::jungle_emblem_of_focus, i::power_shard_of_focus, i::power_emblem_of_focus };
        case stat::health:
            return { i::monster_shard_of_health, i::monster_emblem_of_health, i::jungle_shard_of_health,
                     i::jungle_emblem_of_health, i::power_shard_of_health, i::power_emblem_of_health };
        default:
            return { i::monster_shard_of_strength, i::monster_emblem_of_strength, i::jungle_shard_of_strength,
                     i::jungle_emblem_of_strength, i::power_shard_of_strength, i::power_emblem_of_strength };
    }
}

int power_shards(stat s, const cambc::enum_map<cambc::item_type>& owned) {
    const auto path = path_for(s);
    return static_cast<int>(owned[path.power_shard] + 5 * owned[path.power_emblem]);
}

// Power shards of our main stat straight away (an emblem's worth counts as
// 6), one Durability emblem of health (-10% damage taken) after the first
// ten, then Power forever. Top-10 teams buy almost exactly this (Stellar:
// 16 Power Focus a game, ~2 Durability); v6 spent its first 300 gold on
// Monster and Durability emblems and dealt ~25% less damage to camps.
cambc::item_type next_purchase(stat s, const cambc::enum_map<cambc::item_type>& owned) {
    const auto path = path_for(s);
    if (power_shards(s, owned) >= 10 && owned[cambc::item_type::durability_emblem_of_health] == 0)
        return cambc::item_type::durability_shard_of_health;
    return path.power_shard;
}

void buy_items() {
    auto& me = cambc::self();
    const auto s = primary_stat(me.champion_name());

    // Carry one altar lock (10 gold) once the first emblem's worth of shards
    // is in, to cancel enemy tributes. Consumables can only be bought on spawn
    // or while dead.
    attempt([&] {
        if (power_shards(s, me.item_count()) < 5) return false;
        if (me.consumables()[cambc::consumable_type::altar_lock].count() > 0) return false;
        if (!me.can_buy(cambc::consumable_type::altar_lock)) return false;
        me.buy(cambc::consumable_type::altar_lock);
        return true;
    });

    for (int i = 0; i < 40; ++i) {
        const auto item = next_purchase(s, me.item_count());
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

bool try_dash_toward(const cambc::champion& target) {
    auto& me = cambc::self();
    for (auto& ability : me.abilities()) {
        if (!ability.is_dash() || !castable(ability)) continue;
        const auto landing = ability.valid_tiles() & tiles_around(target.position(), me.attack_range()) & ~blocked_tiles();
        if (landing.is_empty()) continue;

        auto best = landing.positions()[0];
        for (auto tile : landing.positions())
            if (distance(me.position(), tile) < distance(me.position(), best)) best = tile;
        if (cast(ability, [&] { return ability.use(best); })) return true;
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
    auto& me = cambc::self();
    const bool cast_used = try_damage_ability_on(target);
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
    const auto& safe = cambc::map::spawn_region(team::enemy);
    std::vector<cambc::champion> result;
    for (const auto& enemy : enemies)
        if (attempt([&] { return enemy.is_visible() && !safe.is_set(enemy.position()); }))
            result.push_back(enemy);
    return result;
}

// ---------------------------------------------------------------- camps

struct camp_target {
    cambc::map::camp_group group;
    cambc::bitboard spawns;
    std::uint32_t gems;
    bool monolith;
    float health, strength; // summed over the group's camps, design values
    int champions_needed;
    std::vector<vec2> spawn_list; // spawns.positions(), computed once
};

// Rough fight model: each monster hits its own nearest champion, so incoming
// damage spreads over everyone present; count a fraction of pooled health as
// the buffer. A group is winnable when it dies before that buffer runs out.
constexpr float assumed_dps = 70.0f;   // per champion: basic attack plus spells
constexpr float assumed_tank = 1100.0f;
constexpr float safety = 0.6f;         // damage won't spread perfectly evenly

// Monster stats from the rules table. camp.base_stats() needs the camp in
// vision (engine error 98), so it can't be used to precompute the whole map.
struct monster_stats { float health, strength; };

monster_stats stats_of(cambc::camp_type type) {
    switch (type) {
        case cambc::camp_type::wolf:     return { 1350, 20 };
        case cambc::camp_type::elk:      return { 2400, 60 };
        case cambc::camp_type::monolith: return { 20000, 200 };
        default:                         return { 500, 0 }; // gem / gold clusters
    }
}

int estimate_needed(float health, float strength) {
    if (strength <= 0) return 1;
    // n champions: kill time health/(n*dps) < buffer safety*n*tank/strength.
    const float needed = std::sqrt(health * strength / (assumed_tank * assumed_dps * safety));
    return std::clamp(static_cast<int>(std::ceil(needed)), 1, 4);
}

int team_count() {
    static const int count = static_cast<int>(cambc::champions(team::ally).size());
    return count;
}

// A monolith (20,000 health, 200 damage a turn, 200 gems) is the only gem
// source on contest, and v5 never touched one. Go for it once the whole team
// could kill it before its hits use up everyone's health. Allies' stats
// aren't visible from afar, so assume the team is built like us; this turns
// true mid-game, after enough shards.
bool monolith_ready() {
    const auto& me = cambc::self();
    const auto monolith = stats_of(cambc::camp_type::monolith);
    const float team = static_cast<float>(team_count());
    const float dps = (me.strength() + me.focus() / 4) * team;
    const float pooled_health = me.max_health() * team;
    return monolith.health / dps < safety * pooled_health / monolith.strength;
}

const std::vector<camp_target>& camp_targets() {
    static const auto targets = [] {
        std::vector<camp_target> result;
        for (const auto& group : cambc::map::camp_groups()) {
            bool monolith = false;
            float health = 0, strength = 0;
            for (const auto& camp : group.camps()) {
                monolith |= camp.is_monolith();
                const auto stats = stats_of(camp.kind());
                health += stats.health;
                strength += stats.strength;
            }
            const auto spawns = group.spawn_tiles();
            // Monoliths take the whole team, so every champion claims them.
            const int needed = monolith ? team_count() : estimate_needed(health, strength);
            result.push_back({ group, spawns, group.gem_value(), monolith,
                               health, strength, needed, spawns.positions() });
        }
        return result;
    }();
    return targets;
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

void refresh_vision() {
    turn.visible = cambc::vision::visible_tiles();
    turn.camps = cambc::vision::camps();
    turn.live_camps.clear();
    for (const auto& camp : turn.camps)
        attempt([&] {
            if (!alive_and_visible(camp)) return false;
            turn.live_camps.push_back({ &camp, camp.position(), camp.health(), awake(camp), group_at(camp.spawn_position()) });
            return true;
        });

    turn.allies = cambc::vision::champions(team::ally);
    turn.live_allies.clear();
    for (const auto& ally : turn.allies)
        attempt([&] {
            if (!ally.is_visible() || !ally.is_alive()) return false;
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

// Can the allies near this group (including us) kill it before the pooled
// health runs out? Uses live stats, so it gets braver as champions buy items.
// Computed at most once per group per snapshot.
bool can_take(std::size_t index) {
    auto& memo = turn.takeable[index];
    if (memo >= 0) return memo;

    const auto& target = camp_targets()[index];
    bool result = [&] {
        if (target.strength <= 0) return true;

        float camp_health = 0;
        bool any_visible = false;
        for (const auto& camp : turn.live_camps) {
            if (camp.group != static_cast<int>(index)) continue;
            // Fight already started: finish it. Not for a monolith, which
            // would happily eat champions one by one.
            if (camp.awake && !target.monolith) return true;
            camp_health += camp.health;
            any_visible = true;
        }
        if (!any_visible) camp_health = target.health;

        // Allies within 6 tiles: close enough to join within a couple of turns.
        float dps = 0, pooled_health = 0;
        int present = 0;
        for (const auto& ally : turn.live_allies) {
            if (distance_to_group(ally.position, target) > 6) continue;
            dps += ally.strength + ally.focus / 4;
            pooled_health += ally.health;
            ++present;
        }
        // Trust the claim plan once the planned headcount has arrived; a
        // monolith always gets the live stat check.
        if (!target.monolith && present >= target.champions_needed) return true;
        return dps > 0 && camp_health / dps < safety * pooled_health / target.strength;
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

std::optional<cambc::map::camp_group_state> visible_state(const camp_target& target) {
    if ((target.spawns & turn.visible).is_empty()) return std::nullopt;
    try {
        return target.group.state();
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void remember_respawns() {
    const auto& targets = camp_targets();
    const auto now = cambc::round_number();
    for (std::size_t i = 0; i < targets.size(); ++i)
        if (auto state = visible_state(targets[i]))
            if (const auto* respawn = std::get_if<cambc::map::camp_group_respawning>(&*state))
                ready_round()[i] = now + static_cast<std::uint32_t>(std::max(respawn->timer, 1));
}

// Standing on a defeated group's spawn tile is a capture in progress; leaving
// or chasing resets the five-round timer.
bool capturing() {
    const int index = group_at(cambc::self().position());
    if (index < 0) return false;
    const auto state = visible_state(camp_targets()[static_cast<std::size_t>(index)]);
    return state && std::holds_alternative<cambc::map::camp_group_reward_available>(*state);
}

// ---------------------------------------------------------------- team claims

// Shared memory byte i holds (claimed camp group + 1) for ally slot i, so
// champions spread across camps instead of splitting one reward five ways.
constexpr std::uint8_t no_claim = 0;
constexpr int claim_slots = 7; // at most 6 bodies (Cassi & Issac count twice)

// A champion carrying a big bag sets its claim byte to escort_me and puts the
// altar it's heading for (index + 1) in the last byte, so teammates come and
// guard the tribute.
constexpr std::uint8_t escort_me = 0xFF;
constexpr int escort_altar_byte = 7;

int my_slot() {
    static const int slot = [] {
        const auto allies = cambc::champions(team::ally);
        for (std::size_t i = 0; i < allies.size(); ++i)
            if (allies[i] == cambc::self()) return static_cast<int>(i);
        return 0;
    }();
    return slot;
}

std::array<std::uint8_t, 8> read_claims() {
    std::array<std::uint8_t, 8> claims{};
    attempt([&] { cambc::shared_memory.read(0, std::span{claims}); return true; });
    return claims;
}

void write_claim(std::uint8_t value) {
    const int slot = my_slot();
    if (slot >= claim_slots) return;
    attempt([&] { cambc::shared_memory.write(slot, std::span{&value, 1}); return true; });
}

void call_escort(vec2 altar) {
    const auto altars = cambc::map::altars().positions();
    const auto found = std::find(altars.begin(), altars.end(), altar);
    if (found == altars.end()) return;
    const auto index = static_cast<std::uint8_t>(found - altars.begin() + 1);
    write_claim(escort_me);
    attempt([&] { cambc::shared_memory.write(escort_altar_byte, std::span{&index, 1}); return true; });
}

// The altar a teammate wants guarded, if any.
std::optional<vec2> escort_request() {
    const auto claims = read_claims();
    const int slot = my_slot();
    for (int s = 0; s < claim_slots; ++s) {
        if (s == slot || claims[s] != escort_me) continue;
        const auto altars = cambc::map::altars().positions();
        const int index = claims[escort_altar_byte] - 1;
        if (index >= 0 && index < static_cast<int>(altars.size())) return altars[static_cast<std::size_t>(index)];
    }
    return std::nullopt;
}

// Nearest farmable group, favouring gems and groups teammates are already
// heading to (so we group up for packs). A group takes claims up to the
// number of champions it needs; clusters get one, elk packs several. Sticks
// with our current claim while it stays valid to avoid oscillating.
std::optional<std::size_t> choose_camp(std::optional<std::size_t> current) {
    const auto& targets = camp_targets();
    const auto claims = read_claims();
    const auto now = cambc::round_number();
    const auto here = cambc::self().position();
    const int slot = my_slot();

    auto others_claiming = [&](std::size_t i) {
        int count = 0;
        for (int s = 0; s < claim_slots; ++s)
            if (s != slot && claims[s] == i + 1) ++count;
        return count;
    };
    // A respawning group counts as available if it will be back by the time
    // we walk there (one tile per turn): on big maps champions spent 40-50% of
    // their turns walking, so leaving only once the timer expires wastes trips.
    const bool monoliths_ok = monolith_ready();
    auto available = [&](std::size_t i, bool allow_overfill) {
        if (targets[i].monolith && !monoliths_ok) return false;
        if (ready_round()[i] > now + static_cast<std::uint32_t>(distance_to_group(here, targets[i]))) return false;
        return allow_overfill || others_claiming(i) < targets[i].champions_needed;
    };

    if (current && available(*current, false)) return current;

    for (bool allow_overfill : { false, true }) {
        std::optional<std::size_t> best;
        int best_score = 0;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (!available(i, allow_overfill)) continue;
            const int nearest = distance_to_group(here, targets[i]);
            const int score = nearest * 8 - static_cast<int>(targets[i].gems) - 30 * std::min(others_claiming(i), 1);
            if (!best || score < best_score) { best = i; best_score = score; }
        }
        if (best) return best;
    }
    return std::nullopt;
}

// Hit the weakest camp in reach, but never wake a group we can't finish.
bool engage_camp_in_range_unguarded() {
    const auto here = cambc::self().position();
    const auto attack_tiles = cambc::self().attack_tiles();
    auto winnable = [](const seen_camp& camp) {
        if (camp.group < 0) return true;
        const auto index = static_cast<std::size_t>(camp.group);
        return can_take(index);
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

constexpr std::uint32_t bank_threshold = 40;

// A bag this big (a monolith pays 200 to the one champion on its tile) is
// worth more than any fight: carriers stop trading hits and head for an altar.
// At 80 ordinary elk bags and kill steals qualified too, and pulling the team
// off its farming to escort them lost more games than it saved (18-16 vs
// 21-13 against v5). 150 only catches monolith bags.
constexpr std::uint32_t big_bag = 150;

// Route around the enemies we can see: first keeping 4 tiles away (ranged
// attack 3 plus a step, spells reach 4), then 2, then the direct path if
// nothing else gets us closer. On contest v6 lost its first monolith bag to a
// champion waiting between the monolith and the altar.
bool move_safely(const cambc::bitboard& goals, const std::vector<cambc::champion>& enemies) {
    if (!enemies.empty())
        for (int radius : { 4, 2 }) {
            cambc::bitboard danger;
            danger.clear();
            for (const auto& enemy : enemies)
                attempt([&] { danger.draw_chebyshev(enemy.position(), radius); return true; });
            if (move_towards_closest(goals, &danger)) return true;
        }
    return move_towards_closest(goals);
}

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
// preferring ones we haven't seen locked, and routing around visible enemies.
// Returns whether we did anything.
bool bank_gems(const std::vector<cambc::champion>& enemies) {
    auto& me = cambc::self();
    const auto locks = enemy_lock_positions();
    auto locked = [&](vec2 altar) { return std::find(locks.begin(), locks.end(), altar) != locks.end(); };

    cambc::bitboard open_goals, all_goals;
    open_goals.clear();
    all_goals.clear();
    for (auto altar : cambc::map::altars().positions()) {
        if (distance(me.position(), altar) <= cambc::constants::submit_gems_range) {
            if (!locked(altar)) {
                if (attempt([&] { me.submit_gems(altar); return true; })) return true;
            } else if (me.can_attack()
                       && attempt([&] { me.attack(cambc::vision::altar_lock_at(altar)); return true; })) {
                return true;
            }
        }
        const auto ring = tiles_around(altar, cambc::constants::submit_gems_range);
        all_goals |= ring;
        if (!locked(altar)) open_goals |= ring;
    }
    const auto& goals = open_goals.is_empty() ? all_goals : open_goals;
    // Detours cost turns, so only big bags take the safe route.
    if (me.gem_count() >= big_bag) return move_safely(goals, enemies);
    return move_towards_closest(goals);
}

// Drop our altar lock on an altar where a visible enemy is channelling a
// tribute: placing a lock cancels their channel. Placement range is 2 tiles.
bool try_lock_enemy_tribute(const std::vector<cambc::champion>& enemies) {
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

void Bot::play_turn() {
    moved_this_turn = false;
    cast_exclusive_this_turn = false;
    auto& me = cambc::self();

    // Dead champions still get a turn: spend it shopping.
    if (!me.is_alive()) {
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
        || (!me.can_move() && !me.can_attack() && !me.can_cast()))
        return;

    const auto enemies = exposed(cambc::vision::champions(team::enemy));
    const bool at_spawn = cambc::map::spawn_region(team::ally).is_set(me.position());
    const auto* threat = weakest_within(enemies, 4);

    // Tavi's passive lets him buy shards anywhere on the map.
    if (!at_spawn && me.passive() == cambc::passive_type::remote_shop) buy_items();

    if (at_spawn) {
        buy_items();
        // Spawn heals us; leave topped up instead of walking out half dead.
        if (!threat && me.health() < me.max_health() * 0.9f) return;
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
                if (me.gem_count() >= big_bag) call_escort(altar);
                else write_claim(no_claim);
                return;
            }
    }

    // Retreat only when badly hurt. v4 also backed off whenever it looked
    // outmatched; the teams beating it on the ladder just keep fighting, and a
    // local bot playing their way beat v4 24 of 34 games.
    if (!at_spawn && health_fraction < 0.35f) {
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

    // Fight back against anyone already in reach, unless we're carrying a bag
    // too valuable to risk: then keep walking it to an altar (below).
    const bool carrying = me.gem_count() >= big_bag;
    if (threat && !carrying && hit(*threat)) return;

    // Hold an in-progress capture: leaving resets the timer.
    if (capturing()) {
        engage_camp_in_range();
        return;
    }

    // Bank before carrying enough to be worth killing us for. Once we decide
    // to bank we stay committed until the bag is empty: in v3, a champion that
    // stepped toward an altar was pulled back to its camp claim next turn, and
    // shuffled between the two all game with gems in hand.
    const bool hurt = me.health() < me.max_health() * 0.6f;
    if (me.gem_count() == 0) banking = false;
    if (me.gem_count() >= bank_threshold || (me.gem_count() > 0 && hurt)) banking = true;
    if (banking) {
        if (carrying) {
            auto altars = cambc::map::altars().positions();
            const auto here = me.position();
            std::sort(altars.begin(), altars.end(),
                      [&](vec2 a, vec2 b) { return distance(here, a) < distance(here, b); });
            if (!altars.empty()) call_escort(altars.front());
        } else {
            write_claim(no_claim);
        }
        claimed_camp.reset();
        waiting_turns = 0;
        // Cornered carrier: if there's no way to move, hit back after all.
        if (!bank_gems(enemies) && threat) hit(*threat);
        return;
    }

    // Hunt: go after the weakest enemy within 8 tiles. (v4 only chased with a
    // clear power edge; guarding against bad odds tested no better than this.)
    if (const auto* target = weakest_within(enemies, 8); target) {
        if (try_dash_toward(*target)) { hit(*target); return; }
        if (move_towards_closest(tiles_around(target->position(), me.attack_range()))) { hit(*target); return; }
    }

    // Guard a teammate carrying a big bag. A 200-gem tribute takes 20 turns,
    // and on contest both altars sit in the middle where the teams fight: v6's
    // lone carriers reached the altar and died there mid-tribute. Fight what
    // shows up (the threat and hunt checks above); otherwise hold near it.
    if (const auto altar = escort_request(); altar && me.gem_count() == 0) {
        write_claim(no_claim);
        claimed_camp.reset();
        if (distance(me.position(), *altar) > 2) move_towards_closest(tiles_around(*altar, 2));
        else engage_camp_in_range();
        return;
    }

    // Go shopping once a full emblem's worth of gold is waiting.
    if (!at_spawn && me.gold_count() >= 150 && me.gem_count() == 0 && enemies.empty()) {
        write_claim(no_claim);
        claimed_camp.reset();
        attempt([&] { me.recall(); return true; });
        return;
    }

    if (engage_camp_in_range()) { waiting_turns = 0; return; }


    const auto previous = claimed_camp;
    claimed_camp = choose_camp(claimed_camp);
    if (claimed_camp != previous) waiting_turns = 0;
    if (!claimed_camp) {
        write_claim(no_claim);
        if (me.gem_count() > 0) { banking = true; bank_gems(enemies); }
        return;
    }
    write_claim(static_cast<std::uint8_t>(*claimed_camp + 1));

    const auto& target = camp_targets()[*claimed_camp];
    if (move_towards_closest(target.spawns)) {
        engage_camp_in_range();
        return;
    }

    // Arrived but the group is too strong for who's here. Don't idle: bank
    // what we carry, or go heal and shop, while the rest of the claimants walk
    // over. Give the group up for a while if they still don't show.
    // The give-up check comes first: in v3 it sat after the bank branch's
    // return and never ran, so champions waited at one camp for 200+ turns.
    if (++waiting_turns > 25) {
        ready_round()[*claimed_camp] = cambc::round_number() + 40;
        claimed_camp.reset();
        waiting_turns = 0;
        write_claim(no_claim);
        return;
    }
    if (waiting_turns > 5 && me.gem_count() > 0) {
        banking = true;
        write_claim(no_claim);
        claimed_camp.reset();
        waiting_turns = 0;
        bank_gems(enemies);
        return;
    }
    if (waiting_turns > 5 && enemies.empty()
        && (me.health() < me.max_health() * 0.8f || me.gold_count() >= 150)) {
        write_claim(no_claim);
        claimed_camp.reset();
        waiting_turns = 0;
        attempt([&] { me.recall(); return true; });
        return;
    }
}
