#include <cambc.h>
#include "draft.h"
#include <algorithm>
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
    return profile;
}

std::vector<champion_draft> plan_for(const map_profile& map) {
    std::vector<champion_draft> plan{ champion_draft::heart_of_ruin, champion_draft::vesper_vale };
    if (map.team_size <= 3) {
        plan.push_back(champion_draft::ryth);
    } else {
        plan.push_back(champion_draft::marcella);
        plan.push_back(champion_draft::ryth);
        plan.push_back(champion_draft::vendetta);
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
    // 10x fuel, so profile the map once up front.
    static const auto plan = [] {
        const auto map = profile_map();
        auto result = plan_for(map);
        std::cout << "draft: team_size=" << map.team_size << " camp_distance=" << map.camp_distance
                  << " rush_distance=" << map.rush_distance << " plan=";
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
