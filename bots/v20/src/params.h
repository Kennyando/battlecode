#pragma once
// Tunable numbers, in one place so scripts/tune.py can rewrite this file for
// each candidate it tests. v20 adds camp_score_mode and keeps v18's other values. They come from tuning run2 on v17 (163
// generations, seeded games vs zz-idle, v15 and v16; mean_params.h). Over 168
// seeded full games each: beat v17 94-74, and won 94/168 vs v15 against
// v17's 74/168; gems banked 808 vs 729, deaths 17 vs 20. v17's hand-picked
// values are in bots/v17/src/params.h.
#include <cstdint>

namespace params {

// Banking
inline constexpr std::uint32_t bank_threshold = 15; // gems carried before heading to an altar
inline constexpr float hurt_health = 0.4863f;          // below this, a small bag is banked if enemies are near

// Health
inline constexpr float retreat_health = 0.2035f;     // retreat to spawn below this fraction
inline constexpr float spawn_heal_health = 0.8521f;   // wait on spawn until healed to this fraction

// Fight model: how many champions a camp group needs
inline constexpr float assumed_dps = 46.8572f;    // per champion: basic attack plus spells
inline constexpr float assumed_tank = 972.0725f; // per champion health
inline constexpr float safety = 0.7410f;         // fraction of pooled health we'll spend on a fight
inline constexpr float focus_weight = 0.2709f;   // live damage = strength + focus * this

// Camp choice
inline constexpr int max_claimants = 4;          // champions that may claim one group
inline constexpr std::uint16_t near_walk = 8;    // steps within which an ally counts as nearby
inline constexpr int gold_detour = 6;            // take a gold-only group within this many tiles
inline constexpr int distance_weight = 19;        // score per tile of distance
inline constexpr int claim_bonus = 71;           // score bonus for a group teammates already claim
inline constexpr int give_up_turns = 56;         // wait this long for help at a group
inline constexpr std::uint32_t give_up_cooldown = 38; // then skip that group for this many rounds

// Camp scoring by value and effort (v16). The score already counts each gem
// as 1; these add gold and the group's total health.
inline constexpr float gold_weight = 0.0391f;    // score value of 1 gold, in gems
inline constexpr float effort_weight = 15.6813f;  // score penalty per 1000 health in the group

// Camp scoring mode (v20). 0: v19's distance minus gems (plus gold_weight
// and effort_weight above). 1: value per turn of effort, value = gems +
// gold * gold_value, turns = walk + time to kill (group health over the
// damage of the champions it needs) + 5 to capture; score = -rate_scale *
// value / turns, so claim_bonus and danger_penalty stay on the same scale.
// Gold counts at gold_value_early until our build's opening emblems are
// bought, then at gold_value_late.
inline constexpr int camp_score_mode = 1;
inline constexpr float rate_scale = 1000.0f;
inline constexpr float gold_value_early = 0.15f;
inline constexpr float gold_value_late = 0.02f;

// Capturing (v16): more champions don't speed a capture up, they only split
// the reward, so all but this many leave when no enemy is near.
inline constexpr int capture_stay = 3;

// Vision. ward_mode 0: no wards. 1: v16's ward next to a group we've just
// captured, to watch its respawn (168 seeded games vs v15: same wins as no
// wards, gold by round 1000 -10%, gems banked +6%). 2 (v17): scouting, moving
// the ward ahead to where we're heading every ward_interval rounds, as the
// top teams do (every ~14 rounds; ~174 wards a game).
inline constexpr int ward_mode = 2;
inline constexpr int ward_interval = 17;

// Enemy sightings (v17): what we and our wards see is shared through spare
// shared-memory bytes. Camp groups and altars within danger_radius of an
// enemy seen in the last danger_memory rounds are avoided: groups lose
// danger_penalty score points, and banking picks another altar if one is safe.
inline constexpr int danger_radius = 7;
inline constexpr int danger_memory = 15;
inline constexpr int danger_penalty = 181;

// Enemies
inline constexpr int threat_radius = 4; // fight back against enemies this close
inline constexpr int hunt_radius = 10;   // chase enemies this close

// Shopping
inline constexpr std::uint32_t shop_gold = 128; // recall to shop with this much gold

// Testing only: a nonzero seed adds a tiny tie-break (0-2 points; a tile of
// distance is worth distance_weight) to camp scores. Games are deterministic,
// so the same two bots on a map always replay the same game; different seeds
// give different games to average over (0 = off).
inline constexpr std::uint32_t game_seed = 0;

// Tuning only: resign at this round so a test game ends early (0 = never).
inline constexpr std::uint32_t resign_round = 0;

} // namespace params
