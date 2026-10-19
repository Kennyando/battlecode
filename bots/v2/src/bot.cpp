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

bool move_towards_closest(cambc::bitboard goals) {
    auto& me = cambc::self();
    if (cast_exclusive_this_turn || !me.can_move() || goals.is_set(me.position()))
        return false;

    // Only free goals or occupied camp tiles can seed the field.
    const auto blocked = blocked_tiles();
    goals &= ~blocked | cambc::vision::camp_tiles();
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
    moved_this_turn |= moved;
    return moved;
}

// ---------------------------------------------------------------- roles

enum class stat { strength, focus, health };

stat primary_stat(cambc::champion_type type) {
    using t = cambc::champion_type;
    switch (type) {
        case t::ryth:
        case t::marcella: return stat::health;
        case t::cassi:
        case t::stellar:
        case t::prism:
        case t::tavi:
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
    cambc::item_type monster_shard, monster_emblem, jungle_shard, jungle_emblem, power_shard;
};

shard_path path_for(stat s) {
    using i = cambc::item_type;
    switch (s) {
        case stat::focus:
            return { i::monster_shard_of_focus, i::monster_emblem_of_focus, i::jungle_shard_of_focus,
                     i::jungle_emblem_of_focus, i::power_shard_of_focus };
        case stat::health:
            return { i::monster_shard_of_health, i::monster_emblem_of_health, i::jungle_shard_of_health,
                     i::jungle_emblem_of_health, i::power_shard_of_health };
        default:
            return { i::monster_shard_of_strength, i::monster_emblem_of_strength, i::jungle_shard_of_strength,
                     i::jungle_emblem_of_strength, i::power_shard_of_strength };
    }
}

// Build order taken from the team that beat us in every ladder match:
// Monster emblem (+10% camp damage), Jungle emblem of our stat and a Jungle
// emblem of health (-30% camp damage taken), then Power shards forever.
cambc::item_type next_purchase(stat s, const cambc::enum_map<cambc::item_type>& owned) {
    const auto path = path_for(s);
    if (owned[path.monster_emblem] == 0) return path.monster_shard;
    if (owned[path.jungle_emblem] == 0) return path.jungle_shard;
    if (s != stat::health && owned[cambc::item_type::jungle_emblem_of_health] == 0)
        return cambc::item_type::jungle_shard_of_health;
    return path.power_shard;
}

void buy_items() {
    auto& me = cambc::self();
    const auto s = primary_stat(me.champion_name());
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
    const auto allies = cambc::vision::champions(team::ally);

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

// ---------------------------------------------------------------- camps

struct camp_target {
    cambc::map::camp_group group;
    cambc::bitboard spawns;
    std::uint32_t gems;
    bool monolith;
    float health, strength; // summed over the group's camps, design values
    int champions_needed;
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
            result.push_back({ group, group.spawn_tiles(), group.gem_value(), monolith,
                               health, strength, estimate_needed(health, strength) });
        }
        return result;
    }();
    return targets;
}

// Can the allies near this group (including us) kill it before the tank dies?
// Uses live stats, so it gets braver as champions buy items.
bool can_take(const camp_target& target) {
    if (target.strength <= 0) return true;

    float camp_health = 0;
    bool any_visible = false;
    for (const auto& camp : cambc::vision::camps()) {
        if (!alive_and_visible(camp) || !target.spawns.is_set(camp.spawn_position())) continue;
        if (awake(camp)) return true; // fight already started: finish it
        camp_health += camp.health();
        any_visible = true;
    }
    if (!any_visible) camp_health = target.health;

    // Allies within 6 tiles: close enough to join within a couple of turns.
    float dps = 0, pooled_health = 0;
    int present = 0;
    for (const auto& ally : cambc::vision::champions(team::ally)) {
        attempt([&] {
            if (!ally.is_visible() || !ally.is_alive()) return false;
            bool near = false;
            for (auto tile : target.spawns.positions()) near |= distance(ally.position(), tile) <= 6;
            if (!near) return false;
            dps += ally.strength() + ally.focus() / 4;
            pooled_health += ally.health();
            ++present;
            return true;
        });
    }
    // Trust the claim plan once the planned headcount has arrived; the live
    // estimate alone was cautious enough to leave packs untouched all game.
    if (present >= target.champions_needed) return true;
    return dps > 0 && camp_health / dps < safety * pooled_health / target.strength;
}

// Round each group is next expected to be farmable, learned whenever we see
// it respawning. Group state is only readable while a spawn tile is in view.
std::vector<std::uint32_t>& ready_round() {
    static std::vector<std::uint32_t> rounds(camp_targets().size(), 0);
    return rounds;
}

std::optional<cambc::map::camp_group_state> visible_state(const camp_target& target) {
    if ((target.spawns & cambc::vision::visible_tiles()).is_empty()) return std::nullopt;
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
    const auto here = cambc::self().position();
    for (const auto& target : camp_targets())
        if (target.spawns.is_set(here))
            if (auto state = visible_state(target))
                return std::holds_alternative<cambc::map::camp_group_reward_available>(*state);
    return false;
}

// ---------------------------------------------------------------- team claims

// Shared memory byte i holds (claimed camp group + 1) for ally slot i, so
// champions spread across camps instead of splitting one reward five ways.
constexpr std::uint8_t no_claim = 0;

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
    if (slot >= 8) return;
    attempt([&] { cambc::shared_memory.write(slot, std::span{&value, 1}); return true; });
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
        for (int s = 0; s < 8; ++s)
            if (s != slot && claims[s] == i + 1) ++count;
        return count;
    };
    auto available = [&](std::size_t i, bool allow_overfill) {
        if (targets[i].monolith || ready_round()[i] > now) return false;
        return allow_overfill || others_claiming(i) < targets[i].champions_needed;
    };

    if (current && available(*current, false)) return current;

    for (bool allow_overfill : { false, true }) {
        std::optional<std::size_t> best;
        int best_score = 0;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (!available(i, allow_overfill)) continue;
            int nearest = 1 << 20;
            for (auto tile : targets[i].spawns.positions()) nearest = std::min(nearest, distance(here, tile));
            const int score = nearest * 8 - static_cast<int>(targets[i].gems) - 30 * std::min(others_claiming(i), 1);
            if (!best || score < best_score) { best = i; best_score = score; }
        }
        if (best) return best;
    }
    return std::nullopt;
}

const camp_target* group_of(const cambc::camp& camp) {
    for (const auto& target : camp_targets())
        if (target.spawns.is_set(camp.spawn_position())) return &target;
    return nullptr;
}

// Hit the weakest camp in reach, but never wake a group we can't finish.
bool engage_camp_in_range_unguarded() {
    const auto camps = cambc::vision::camps();
    const auto attack_tiles = cambc::self().attack_tiles();
    auto winnable = [](const cambc::camp& camp) {
        const auto* group = group_of(camp);
        return !group || (!group->monolith && can_take(*group));
    };

    const cambc::camp* target = nullptr;
    for (auto& camp : camps)
        if (alive_and_visible(camp) && attack_tiles.is_set(camp.position()) && winnable(camp)
            && (!target || camp.health() < target->health()))
            target = &camp;
    // Abilities reach 4 tiles, further than most basic attacks.
    if (!target)
        for (auto& camp : camps)
            if (alive_and_visible(camp) && distance(cambc::self().position(), camp.position()) <= 4 && winnable(camp)
                && (!target || camp.health() < target->health()))
                target = &camp;
    return target && hit(*target);
}

bool engage_camp_in_range() {
    return attempt([] { return engage_camp_in_range_unguarded(); });
}

// Awake monsters within their attack range (3) of us: they're hitting us.
bool under_camp_attack() {
    const auto here = cambc::self().position();
    for (const auto& camp : cambc::vision::camps())
        if (alive_and_visible(camp) && awake(camp) && distance(here, camp.position()) <= camp.attack_range() + 1)
            return true;
    return false;
}

// ---------------------------------------------------------------- gems

constexpr std::uint32_t bank_threshold = 40;

void bank_gems() {
    auto& me = cambc::self();
    cambc::bitboard goals;
    goals.clear();
    for (auto altar : cambc::map::altars().positions()) {
        if (cambc::vision::has_altar_lock(altar)) continue;
        if (distance(me.position(), altar) <= cambc::constants::submit_gems_range
            && attempt([&] { me.submit_gems(altar); return true; }))
            return;
        goals |= tiles_around(altar, cambc::constants::submit_gems_range);
    }
    move_towards_closest(goals);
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

    remember_respawns();

    // Leave channels running and skip turns where we cannot act at all.
    if (me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()
        || (!me.can_move() && !me.can_attack() && !me.can_cast()))
        return;

    const auto enemies = cambc::vision::champions(team::enemy);
    const bool at_spawn = cambc::map::spawn_region(team::ally).is_set(me.position());
    const auto* threat = weakest_within(enemies, 4);

    if (at_spawn) {
        buy_items();
        // Spawn heals us; leave topped up instead of walking out half dead.
        if (!threat && me.health() < me.max_health() * 0.9f) return;
    }

    if (!at_spawn && me.health() < me.max_health() * 0.35f) {
        write_claim(no_claim);
        claimed_camp.reset();
        // Damage cancels recall, so first walk out of reach: monsters don't
        // chase, and enemies further than 4 tiles need a turn to re-engage.
        if (threat || under_camp_attack()) {
            if (move_towards_closest(cambc::map::spawn_region(team::ally))) return;
            if (threat) hit(*threat);
            return;
        }
        attempt([&] { me.recall(); return true; });
        return;
    }

    try_heal_support();

    // Fight back against anyone already in reach; never walk away mid-trade.
    if (threat && hit(*threat)) return;

    // Hold an in-progress capture: leaving resets the timer.
    if (capturing()) {
        engage_camp_in_range();
        return;
    }

    // Bank before carrying enough to be worth killing us for.
    const bool hurt = me.health() < me.max_health() * 0.6f;
    if (me.gem_count() >= bank_threshold || (me.gem_count() > 0 && hurt)) {
        write_claim(no_claim);
        bank_gems();
        return;
    }

    // Chase only with numbers on our side, healthy, and nothing to lose.
    if (const auto* target = weakest_within(enemies, 5); target && me.gem_count() == 0 && !hurt) {
        const auto allies = cambc::vision::champions(team::ally);
        const auto near = [&](const auto& units) {
            return std::count_if(units.begin(), units.end(), [&](const auto& unit) {
                return unit.is_visible() && unit.is_alive() && distance(unit.position(), target->position()) <= 5;
            });
        };
        if (near(allies) >= near(enemies)) {
            if (try_dash_toward(*target)) { hit(*target); return; }
            if (move_towards_closest(tiles_around(target->position(), me.attack_range()))) { hit(*target); return; }
        }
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
        if (me.gem_count() > 0) bank_gems();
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
    ++waiting_turns;
    if (waiting_turns > 5 && me.gem_count() > 0) {
        write_claim(no_claim);
        bank_gems();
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
    if (waiting_turns > 25) {
        ready_round()[*claimed_camp] = cambc::round_number() + 40;
        claimed_camp.reset();
        waiting_turns = 0;
    }
}
