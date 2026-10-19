// Map probe: prints one line of map stats during the draft (the whole map is
// visible then), then picks a fixed lineup so the match can start.
#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>
#include <iostream>

namespace {

void print_map_stats() {
    using namespace cambc;
    const auto spawn = map::spawn_region(team::ally);
    const auto walls = map::walls() | map::holes() | map::altars() | map::spawn_region(team::enemy);

    distance_field field;
    bitboard visited;
    field.compute(walls, spawn, visited);
    auto dist = [&](vec2 p) { return static_cast<int>(field.get(p)); };
    auto nearest = [&](const bitboard& tiles) {
        int best = 1 << 20;
        for (auto p : tiles.positions()) {
            // Altars/enemy spawn are walls; measure to their walkable neighbours.
            bitboard ring;
            ring.clear();
            ring.draw_chebyshev(p, 1);
            for (auto q : (ring & visited).positions()) best = std::min(best, dist(q));
        }
        return best;
    };

    int wolves = 0, elks = 0, gem_clusters = 0, gold_clusters = 0, monoliths = 0;
    int groups = 0, max_group = 0, gems = 0, gold = 0, gems_near = 0, groups_near = 0;
    long dist_sum = 0;
    for (const auto& group : map::camp_groups()) {
        bool monolith = false;
        int size = 0;
        for (const auto& camp : group.camps()) {
            ++size;
            switch (camp.kind()) {
                case camp_type::wolf: ++wolves; break;
                case camp_type::elk: ++elks; break;
                case camp_type::gem_cluster: ++gem_clusters; break;
                case camp_type::gold_cluster: ++gold_clusters; break;
                case camp_type::monolith: ++monoliths; monolith = true; break;
            }
        }
        if (monolith) continue;
        ++groups;
        max_group = std::max(max_group, size);
        gems += static_cast<int>(group.gem_value());
        gold += static_cast<int>(group.gold_value());
        int d = 1 << 20;
        for (auto p : group.spawn_tiles().positions())
            if (visited.is_set(p)) d = std::min(d, dist(p));
        if (d == 1 << 20) continue; // unreachable on foot
        dist_sum += d;
        if (d <= 20) { gems_near += static_cast<int>(group.gem_value()); ++groups_near; }
    }

    std::cout << "MAPSTATS {"
              << "\"w\":" << map::width() << ",\"h\":" << map::height()
              << ",\"symmetry\":" << static_cast<int>(map::symmetry())
              << ",\"team_size\":" << draft::team_size()
              << ",\"walls\":" << map::walls().count() << ",\"holes\":" << map::holes().count()
              << ",\"bushes\":" << map::bushes().count() << ",\"altars\":" << map::altars().count()
              << ",\"wolves\":" << wolves << ",\"elks\":" << elks << ",\"gem_clusters\":" << gem_clusters
              << ",\"gold_clusters\":" << gold_clusters << ",\"monoliths\":" << monoliths
              << ",\"groups\":" << groups << ",\"max_group\":" << max_group
              << ",\"gems\":" << gems << ",\"gold\":" << gold
              << ",\"gems_within_20\":" << gems_near << ",\"groups_within_20\":" << groups_near
              << ",\"avg_group_dist\":" << (groups ? dist_sum / groups : -1)
              << ",\"altar_dist\":" << nearest(map::altars())
              << ",\"rush_dist\":" << nearest(map::spawn_region(team::enemy))
              << "}" << std::endl;
}

} // namespace

void play_draft() {
    static bool printed = false;
    if (!printed) {
        printed = true;
        print_map_stats();
    }

    static constexpr std::array<cambc::champion_draft, 5> lineup{
        cambc::champion_draft::cassi_and_issac, cambc::champion_draft::varg, cambc::champion_draft::stellar,
        cambc::champion_draft::tavi, cambc::champion_draft::ryth,
    };
    const auto chosen = cambc::draft::current_draft(cambc::team::ally);
    for (auto candidate : lineup)
        if (std::find(chosen.begin(), chosen.end(), candidate) == chosen.end()) {
            cambc::draft::pick(candidate);
            return;
        }
}
