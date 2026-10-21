#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <iostream>
#include <vector>

// Map-aware draft, fitted to what the top 10 ladder teams picked across the
// map pool (meta/drafts-*.json against meta/maps.json):
//   - Heart of Ruin and Stellar in every draft. On engine 1.x every top-10
//     team drafts Heart of Ruin (60% as first pick) and it is their best
//     farmer (17 gems banked per 100 rounds); Cassi & Issac fell to 14% of
//     their drafts and banks 6 per 100 rounds between the two of them
//     (meta/drafts-20261021-0827.json).
//   - Third pick: Varg when camps are far from spawn (his pick rate tracks
//     camp distance, r = +0.73), Ren on small, close maps.
//   - 4 picks: add Tavi on very spread-out maps (remote shopping saves trips
//     home), Ryth otherwise.
//   - 5 picks: Varg and Ren both, then Ryth when spawns are close enough to
//     fight early, Tavi when they're far apart.
namespace {

using cambc::champion_draft;

constexpr int far_camps = 30;       // average walk to a camp group, tiles
constexpr int very_far_camps = 45;
constexpr int close_spawns = 40;    // walk to the enemy spawn, tiles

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
    std::vector<champion_draft> plan{ champion_draft::heart_of_ruin, champion_draft::stellar };
    const bool far = map.camp_distance >= far_camps;

    if (map.team_size <= 3) {
        plan.push_back(far ? champion_draft::varg : champion_draft::ren);
    } else if (map.team_size == 4) {
        plan.push_back(far ? champion_draft::varg : champion_draft::ren);
        plan.push_back(map.camp_distance >= very_far_camps ? champion_draft::tavi : champion_draft::ryth);
    } else {
        plan.push_back(champion_draft::varg);
        plan.push_back(champion_draft::ren);
        plan.push_back(map.rush_distance <= close_spawns ? champion_draft::ryth : champion_draft::tavi);
    }

    // Backups in case the engine ever asks for more picks than planned.
    for (auto extra : { champion_draft::varg, champion_draft::ren, champion_draft::ryth, champion_draft::tavi })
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
