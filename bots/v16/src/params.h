#pragma once
// Tunable numbers, in one place so scripts/tune.py can rewrite this file for
// each candidate it tests. v16 keeps v14/v15's tuned values (tuning run1, 75
// generations, mean_params.h); v13's hand-picked defaults are in
// bots/v13/src/params.h. Full games on all 21 maps vs zz-idle, v12 and v13:
// won 80/105 against the defaults' 66/105, banked 719 gems a game vs 662.
#include <cstdint>

namespace params {

// Banking
inline constexpr std::uint32_t bank_threshold = 17; // gems carried before heading to an altar
inline constexpr float hurt_health = 0.5731f;          // below this, a small bag is banked if enemies are near

// Health
inline constexpr float retreat_health = 0.2961f;     // retreat to spawn below this fraction
inline constexpr float spawn_heal_health = 0.9172f;   // wait on spawn until healed to this fraction

// Fight model: how many champions a camp group needs
inline constexpr float assumed_dps = 59.0718f;    // per champion: basic attack plus spells
inline constexpr float assumed_tank = 1335.2721f; // per champion health
inline constexpr float safety = 0.5329f;         // fraction of pooled health we'll spend on a fight
inline constexpr float focus_weight = 0.2291f;   // live damage = strength + focus * this

// Camp choice
inline constexpr int max_claimants = 4;          // champions that may claim one group
inline constexpr std::uint16_t near_walk = 9;    // steps within which an ally counts as nearby
inline constexpr int gold_detour = 2;            // take a gold-only group within this many tiles
inline constexpr int distance_weight = 18;        // score per tile of distance
inline constexpr int claim_bonus = 88;           // score bonus for a group teammates already claim
inline constexpr int give_up_turns = 37;         // wait this long for help at a group
inline constexpr std::uint32_t give_up_cooldown = 47; // then skip that group for this many rounds

// Camp scoring by value and effort (v16). The score already counts each gem
// as 1; these add gold and the group's total health.
inline constexpr float gold_weight = 0.0f;    // score value of 1 gold, in gems
inline constexpr float effort_weight = 0.0f;  // score penalty per 1000 health in the group

// Capturing (v16): more champions don't speed a capture up, they only split
// the reward, so all but this many leave when no enemy is near.
inline constexpr int capture_stay = 1;

// Vision (v16): drop our ward next to a group we've just captured, to watch
// its respawn timer from afar (0 = never place wards). Over 168 seeded games
// vs v15 (4 game_seeds x 21 maps x both sides) wards on and off both won
// 81: gold by round 1000 -10%, gems banked +6%. An earlier 42-game test
// said wards lost 12 points; that was replayed identical games, i.e. noise.
inline constexpr int ward_enabled = 1;

// Enemies
inline constexpr int threat_radius = 4; // fight back against enemies this close
inline constexpr int hunt_radius = 8;   // chase enemies this close

// Shopping
inline constexpr std::uint32_t shop_gold = 106; // recall to shop with this much gold

// Testing only: a nonzero seed adds a tiny tie-break (0-2 points; a tile of
// distance is worth distance_weight) to camp scores. Games are deterministic,
// so the same two bots on a map always replay the same game; different seeds
// give different games to average over (0 = off).
inline constexpr std::uint32_t game_seed = 0;

// Tuning only: resign at this round so a test game ends early (0 = never).
inline constexpr std::uint32_t resign_round = 0;

} // namespace params
