#pragma once
// Tunable numbers, in one place so scripts/tune.py can rewrite this file for
// each candidate it tests. v22 keeps v21's values and adds kill_turns,
// opening_family and draft_mode (local tests only, see each). v21 kept v19's
// values and added gem_weight, first_shop_min, cautious_rounds and
// contest_radius (hand-picked, untuned).
// v19's values come from tuning run2 (163 generations), which by a tuner bug
// played v13's code with these settings, so they were never tuned for v17+.
// v17's hand-picked values are in bots/v17/src/params.h.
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

// v21: score per gem. v19 counted each gem as 1 point against 19 per tile, so
// a 24-gem cluster was worth about one tile and champions took the nearest
// group: in v19's 175 losses to 1600-1650 teams our gem captures paid 9 gems
// against the opponent's 14. At 4, a gem cluster is worth ~5 tiles of walking.
// (v20's value-per-turn score went too far: far groups first, first gem
// capture at round 81 against v19's 45.)
inline constexpr float gem_weight = 4.0f;

// v22: a group takes enough claims to kill it in about this many turns, by
// our live damage, between the fight model's minimum and max_claimants
// (0 = v21: the minimum only). 25-70 farmed no faster with no opponent and
// 40 halved 00the-line's banked gems, so it's off.
inline constexpr int kill_turns = 0;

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
// v21: before this round, only chase an enemy that's below half health or
// that we outnumber around it. v19 died to champions 1.99 times by round 200
// in its losses against the opponent's 1.04; dying less than them by round
// 200 won 51% of games, dying more 22%.
inline constexpr std::uint32_t cautious_rounds = 200;
// v21: don't wake a group with a fighting monster when an enemy was seen
// within this many tiles of it recently (01hooks: we woke the central elk,
// the enemy arrived, and the elk and the enemy killed us together).
inline constexpr int contest_radius = 6;

// Shopping
inline constexpr std::uint32_t shop_gold = 128; // recall to shop with this much gold
// v21: until the first emblem (Treasure, +20% gold, for most builds) is
// done, recall as soon as we can finish it, but not for less than this.
// v19 recalled at 128 gold (4 shards), so Treasure took two trips; by round
// 100 it had spent 60 gold against the opponent's 130.
inline constexpr std::uint32_t first_shop_min = 90;

// v22: emblem family each build opens with, as cambc::item_family
// (3 = Treasure, v21's opening). Engine 2.0 cut Treasure from +20% to +10%
// gold, and champions earn ~700 gold a game, so it pays back ~70 of its 150.
// Prospector (9) adds a gem to each capture (11 -> 12). On 30 maps against
// v21, both sides: Prospector 38/60, Monster (0, +15% camp damage) 37/60,
// Treasure 34/60; with no opponent Prospector finished first (round 1276).
inline constexpr int opening_family = 9;

// v22: draft. 0 = v21's; 1 = the top 10's engine 2.0 drafts; 2 = Marcella
// and Vendetta first. v21's draft went 92-165 in 3-champion games (Heart of
// Ruin, Vesper Vale, Ryth) where the top 10 nearly always take Vendetta, but
// locally 1 went 30/60 against v21 on 30 maps and 2 lost on 3-champion maps
// (8/24), so v22 keeps 0. Worth an unranked test.
inline constexpr int draft_mode = 0;

// v22: farm gold and never head for an altar when none can be reached
// without killing a camp (1 = on, 0 = v21).
inline constexpr int gold_mode = 1;

// Testing only: a nonzero seed adds a tiny tie-break (0-2 points; a tile of
// distance is worth distance_weight) to camp scores. Games are deterministic,
// so the same two bots on a map always replay the same game; different seeds
// give different games to average over (0 = off).
inline constexpr std::uint32_t game_seed = 0;

// Tuning only: resign at this round so a test game ends early (0 = never).
inline constexpr std::uint32_t resign_round = 0;

// Measurement only: 1 counts what each champion does every turn and prints
// the running totals every 100 rounds (scripts/activity.py). 0 = off; it
// changes nothing else the bot does.
inline constexpr int activity_log = 0;

} // namespace params
