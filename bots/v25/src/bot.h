#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

// Role (stats, build, scheduling priority) is derived from champion_name();
// the only per-champion state is the priority flag and our current camp claim.
class Bot {
    bool initialized = false;
    std::optional<std::size_t> claimed_camp;
    int waiting_turns = 0; // turns spent at our claimed camp without engaging
    bool banking = false;  // committed to tributing our carried gems
    std::optional<std::size_t> last_capture; // group we were capturing last turn
    std::optional<std::size_t> pending_ward; // group to ward once we can
    std::uint32_t last_ward_round = 0;       // when we last moved our scouting ward

    void scout_ward();

public:
    // Shop, retreat, heal, fight back, hold captures, bank, chase, farm.
    void play_turn();
};
