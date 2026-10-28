#include <cambc.h>
#include "draft.h"
#include "params.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

// Draft copied from the top 10 ladder teams on 2026-10-22
// (meta/drafts-20261022-0128.json). The meta moved to economy champions:
// Vesper Vale (+33% gold) went from 40% to 78% of their drafts and Marcella
// (gold per gem tributed) from 55% to 75%, while Stellar fell to 11%, Ren
// to 18% and Varg to 6%. Their most common lineup is Heart of Ruin, Vesper
// Vale, Marcella, Ryth, Vendetta (procless #1, EMPEROR Tung, Zarzorki), and
// they draft by team size, not by map: 3 picks HoR, Vesper, Ryth.
namespace {

using cambc::champion_draft;


struct map_profile {
    int team_size = 5;
    int camp_distance = 0; // average walk from our spawn to a camp group
    int rush_distance = 0; // walk from our spawn to the enemy spawn
    bool altar_reachable = true; // some altar can be reached on foot without killing a camp
};

map_profile profile_map() {
    using namespace cambc;
    map_profile profile;
    profile.team_size = static_cast<int>(draft::team_size());

    const auto walls = map::walls() | map::holes() | map::altars() | map::spawn_region(team::enemy);
    distance_field field;
    bitboard visited;
    field.compute(walls, map::spawn_region(team::ally), visited);

    long total = 0;
    int groups = 0;
    for (const auto& group : map::camp_groups()) {
        bool monolith = false;
        for (const auto& camp : group.camps()) monolith |= camp.is_monolith();
        if (monolith) continue; // nobody farms these early
        int nearest = 1 << 20;
        for (auto tile : group.spawn_tiles().positions())
            if (visited.is_set(tile)) nearest = std::min(nearest, static_cast<int>(field.get(tile)));
        if (nearest == 1 << 20) continue; // unreachable on foot
        total += nearest;
        ++groups;
    }
    profile.camp_distance = groups ? static_cast<int>(total / groups) : 0;

    // The enemy spawn is a wall to us; measure to its walkable neighbours.
    int rush = 1 << 20;
    for (auto tile : map::spawn_region(team::enemy).positions()) {
        bitboard ring;
        ring.clear();
        ring.draw_chebyshev(tile, 1);
        for (auto neighbour : (ring & visited).positions())
            rush = std::min(rush, static_cast<int>(field.get(neighbour)));
    }
    profile.rush_distance = rush == 1 << 20 ? 0 : rush;

    // v22: can we reach an altar without killing a camp first? On
    // 02guardians and 01boss_battle the altar's only open neighbours are
    // monolith tiles, and on 02the-pack a 48-wolf group rings it.
    bitboard camps;
    camps.clear();
    for (const auto& group : map::camp_groups()) camps |= group.spawn_tiles();
    distance_field around_camps;
    bitboard open;
    around_camps.compute(walls | camps, map::spawn_region(team::ally), open);
    profile.altar_reachable = false;
    for (auto altar : map::altars().positions()) {
        bitboard next_to;
        next_to.clear();
        next_to.draw_chebyshev(altar, 1);
        if (!(next_to & open).is_empty()) profile.altar_reachable = true;
    }
    return profile;
}

std::vector<champion_draft> plan_for(const map_profile& map) {
    using c = champion_draft;
    std::vector<champion_draft> plan;
    if (params::draft_mode == 0) {
        // v21's draft.
        plan = { c::heart_of_ruin, c::vesper_vale };
        if (map.team_size <= 3) {
            plan.push_back(c::ryth);
        } else {
            plan.push_back(c::marcella);
            plan.push_back(c::ryth);
            plan.push_back(c::vendetta);
        }
    } else if (params::draft_mode == 1) {
        // v22: the top 10's engine 2.0 drafts (meta/drafts-20261028-0144.json).
        // Vendetta went from 45% to 77% of their drafts and Ryth from 71% to
        // 50%; they take Vendetta in nearly every 3- and 4-pick game, where
        // v21 (Heart of Ruin, Vesper Vale, Ryth) went 92-165.
        if (map.team_size <= 3) plan = { c::vesper_vale, c::heart_of_ruin, c::vendetta };
        else if (map.team_size == 4) plan = { c::vesper_vale, c::vendetta, c::heart_of_ruin, c::marcella };
        else plan = { c::vesper_vale, c::heart_of_ruin, c::vendetta, c::ryth, c::marcella };
    } else {
        // Marcella-first (Trzy Kwaterki, #4): Marcella, Vendetta, then
        // Heart of Ruin and Vesper Vale.
        if (map.team_size <= 3) plan = { c::marcella, c::vendetta, c::heart_of_ruin };
        else plan = { c::marcella, c::vendetta, c::heart_of_ruin, c::vesper_vale, c::ryth };
    }

    // Backups in case the engine ever asks for more picks than planned.
    for (auto extra : { champion_draft::ryth, champion_draft::marcella, champion_draft::vendetta,
                        champion_draft::stellar, champion_draft::ren })
        if (std::find(plan.begin(), plan.end(), extra) == plan.end()) plan.push_back(extra);
    return plan;
}

} // namespace

void play_draft() {
    // The whole map is visible during the draft and the first draft turn gets
    // 100x fuel, so profile the map once up front.
    static const auto plan = [] {
        const auto map = profile_map();
        auto result = plan_for(map);
        // Tell the champions (draft memory byte 0: 1 = set, | 2 = no altar
        // reachable without killing a camp).
        cambc::draft_memory = std::array<std::uint8_t, 1>{ static_cast<std::uint8_t>(1 | (map.altar_reachable ? 0 : 2)) };
        std::cout << "draft: team_size=" << map.team_size << " camp_distance=" << map.camp_distance
                  << " rush_distance=" << map.rush_distance << " altar_reachable=" << map.altar_reachable << " plan=";
        for (std::size_t i = 0; i < static_cast<std::size_t>(map.team_size) && i < result.size(); ++i)
            std::cout << (i ? "," : "") << cambc::to_string(result[i]);
        std::cout << std::endl;
        return result;
    }();

    const auto chosen = cambc::draft::current_draft(cambc::team::ally);
    for (auto candidate : plan) {
        if (std::find(chosen.begin(), chosen.end(), candidate) == chosen.end()) {
            cambc::draft::pick(candidate);
            return;
        }
    }

    // Plan exhausted: take whatever's left rather than yielding the pick to
    // the random fallback.
    for (int i = 0; i <= static_cast<int>(champion_draft::heart_of_ruin); ++i) {
        auto candidate = static_cast<champion_draft>(i);
        if (std::find(chosen.begin(), chosen.end(), candidate) == chosen.end()) {
            cambc::draft::pick(candidate);
            return;
        }
    }
}
