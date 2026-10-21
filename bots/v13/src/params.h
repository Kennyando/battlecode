#pragma once
// Tunable numbers, in one place so scripts/tune.py can rewrite this file for
// each candidate it tests. The values here are v13's hand-picked defaults.
#include <cstdint>

namespace params {

// Banking
inline constexpr std::uint32_t bank_threshold = 40; // gems carried before heading to an altar
inline constexpr float hurt_health = 0.6f;          // below this, a small bag is banked if enemies are near

// Health
inline constexpr float retreat_health = 0.35f;     // retreat to spawn below this fraction
inline constexpr float spawn_heal_health = 0.9f;   // wait on spawn until healed to this fraction

// Fight model: how many champions a camp group needs
inline constexpr float assumed_dps = 70.0f;    // per champion: basic attack plus spells
inline constexpr float assumed_tank = 1100.0f; // per champion health
inline constexpr float safety = 0.75f;         // fraction of pooled health we'll spend on a fight
inline constexpr float focus_weight = 0.25f;   // live damage = strength + focus * this

// Camp choice
inline constexpr int max_claimants = 4;          // champions that may claim one group
inline constexpr std::uint16_t near_walk = 6;    // steps within which an ally counts as nearby
inline constexpr int gold_detour = 6;            // take a gold-only group within this many tiles
inline constexpr int distance_weight = 8;        // score per tile of distance
inline constexpr int claim_bonus = 30;           // score bonus for a group teammates already claim
inline constexpr int give_up_turns = 25;         // wait this long for help at a group
inline constexpr std::uint32_t give_up_cooldown = 40; // then skip that group for this many rounds

// Enemies
inline constexpr int threat_radius = 4; // fight back against enemies this close
inline constexpr int hunt_radius = 8;   // chase enemies this close

// Shopping
inline constexpr std::uint32_t shop_gold = 150; // recall to shop with this much gold

// Tuning only: resign at this round so a test game ends early (0 = never).
inline constexpr std::uint32_t resign_round = 0;

} // namespace params
