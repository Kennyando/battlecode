#pragma once
// v44 is v42 breaking through the monolith that walls off the altar on
// 02guardians and 01boss_battle, from breach_round.
// v42 is v41 banking by teleport crystal where a wolf ring walls off the
// altar (02the-pack).
// v41 is v38 with v22's fixes for engine 2.0: walking into reach of long
// groups, a claim tie-break, gold mode and a Prospector opening
// (meta/analysis/v22-findings.md).
// v36 is v35 shopping at 150 gold, not 258, and never recalling next to an
// awake camp monster.
// v37 is v36 with v34's travel dash (no enemy in sight) on walks to camps only.
// v38 is v37 giving up after lonely_give_up_turns at a group no teammate
// claims.
// v35 is v31 starting a claimed group before its other claimants arrive
// (bot.cpp: can_take), and waiting next to a dead group, not on its tiles.
// v31 is v28 with the mean settings of tuning run run4
// (meta/tuning/run4/mean_params.h, generation 277), except danger_memory,
// kept at v28's 15.
// Tunable numbers, in one place so scripts/tune.py can rewrite this file for
// each candidate it tests. v22 is v21's code with tuned values: two 8-hour
// runs on v21 (seeds 1 and 2, vs zz-idle, v19 and v20) agreed on 18 of 30
// settings; each is the average of the two runs where they agreed or only
// one moved, and v21's value where they disagreed (contest_radius,
// danger_memory, effort_weight, cautious_rounds) or neither moved.
// In 400 full local games against v21's values: gems by round 100/200/300
// +16/+19/+12%, gold +4-5%, deaths -10%, 136 wins of 200 against 129.
// v21's hand-picked values are in bots/v21/src/params.h.
// v26 is v22 with Focus builds for Marcella and Heart of Ruin and damaging
// dashes used on camps (bot.cpp: build_for, primary_stat, try_dash_on_camp).
// v27 is v26 with dashes landing only on tiles they can reach
// (dash_landing_tiles).
// v28 is v27 with startup fuel cut (short-walk areas computed on demand, one
// sort per group in estimate_needed, a per-tile reachability check) and a
// fuel log (fuel_log, off): champions ran out of fuel 42% less often locally.
#include <cstdint>

namespace params {

// Banking
inline constexpr std::uint32_t bank_threshold = 27; // gems carried before heading to an altar
inline constexpr float hurt_health = 0.3511f;          // below this, a small bag is banked if enemies are near

// Health
inline constexpr float retreat_health = 0.2414f;     // retreat to spawn below this fraction
inline constexpr float spawn_heal_health = 0.9112f;   // wait on spawn until healed to this fraction

// Fight model: how many champions a camp group needs
inline constexpr float assumed_dps = 46.8572f;    // per champion: basic attack plus spells
inline constexpr float assumed_tank = 972.0725f; // per champion health
inline constexpr float safety = 0.4738f;         // fraction of pooled health we'll spend on a fight
inline constexpr float focus_weight = 0.3493f;   // live damage = strength + focus * this
// v35: start a group alone if its other claimants are coming and we can take
// the monsters' hits for this many turns.
inline constexpr int start_ahead_turns = 10;

// Camp choice
inline constexpr int max_claimants = 3;          // champions that may claim one group
inline constexpr std::uint16_t near_walk = 5;    // steps within which an ally counts as nearby
inline constexpr int gold_detour = 14;            // take a gold-only group within this many tiles
inline constexpr int distance_weight = 8;        // score per tile of distance
inline constexpr int claim_bonus = 44;           // score bonus for a group teammates already claim
inline constexpr int give_up_turns = 48;         // wait this long for help at a group
inline constexpr int lonely_give_up_turns = 6;   // v38: ...when no teammate claims it
inline constexpr std::uint32_t give_up_cooldown = 92; // then skip that group for this many rounds

// Camp scoring by value and effort (v16). The score already counts each gem
// as 1; these add gold and the group's total health.
inline constexpr float gold_weight = 0.0027f;    // score value of 1 gold, in gems
inline constexpr float effort_weight = 6.9862f;  // score penalty per 1000 health in the group

// v21: score per gem. v19 counted each gem as 1 point against 19 per tile, so
// a 24-gem cluster was worth about one tile and champions took the nearest
// group: in v19's 175 losses to 1600-1650 teams our gem captures paid 9 gems
// against the opponent's 14. v22: tuned to ~4.9 with distance_weight 6, so a
// gem is worth ~0.8 tiles of walking (v21: 0.2).
// (v20's value-per-turn score went too far: far groups first, first gem
// capture at round 81 against v19's 45.)
inline constexpr float gem_weight = 3.6396f;

// Capturing (v16): more champions don't speed a capture up, they only split
// the reward, so all but this many leave when no enemy is near.
inline constexpr int capture_stay = 4;

// Vision. ward_mode 0: no wards. 1: v16's ward next to a group we've just
// captured, to watch its respawn (168 seeded games vs v15: same wins as no
// wards, gold by round 1000 -10%, gems banked +6%). 2 (v17): scouting, moving
// the ward ahead to where we're heading every ward_interval rounds, as the
// top teams do (every ~14 rounds; ~174 wards a game).
inline constexpr int ward_mode = 2;
inline constexpr int ward_interval = 21;

// Enemy sightings (v17): what we and our wards see is shared through spare
// shared-memory bytes. Camp groups and altars within danger_radius of an
// enemy seen in the last danger_memory rounds are avoided: groups lose
// danger_penalty score points, and banking picks another altar if one is safe.
inline constexpr int danger_radius = 4;
inline constexpr int danger_memory = 15; // v28's: run4 wanted 1, which nearly ignores sightings
inline constexpr int danger_penalty = 27;

// Enemies
inline constexpr int threat_radius = 4; // fight back against enemies this close
inline constexpr int hunt_radius = 6;   // chase enemies this close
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
// v36: 150 (v35: 258). The top 20 teams go home 17.6 times a game to v31's
// 7.7 (15 traced replays each), buying smaller batches more often.
inline constexpr std::uint32_t shop_gold = 150; // recall to shop with this much gold
// v21: until the first emblem (Treasure, +20% gold, for most builds) is
// done, recall as soon as we can finish it, but not for less than this.
// v19 recalled at 128 gold (4 shards), so Treasure took two trips; by round
// 100 it had spent 60 gold against the opponent's 130.
inline constexpr std::uint32_t first_shop_min = 113;

// v41 (from v22): emblem family each build opens with, as
// cambc::item_family (3 = Treasure, v38's opening). Engine 2.0 cut Treasure
// from +20% to +10% gold; Prospector (9) adds a gem to each capture.
inline constexpr int opening_family = 9;

// v41 (from v22): farm gold and never head for an altar when none can be
// reached without killing a camp (1 = on, 0 = v38).
inline constexpr int gold_mode = 1;

// v41 (from v22): draft. 0 = v38's; 1 = the top 10's engine 2.0 drafts;
// 2 = Marcella and Vendetta first.
inline constexpr int draft_mode = 0;

// v42: bank by teleport crystal when no altar can be reached on foot but a
// crystal lands next to one (1 = on, 0 = v41), with bags of at least
// teleport_bank_gems.
inline constexpr int teleport_banking = 1;
inline constexpr std::uint32_t teleport_bank_gems = 40;

// v44: on maps where a monolith walls off the altar (gold mode), break
// through from this round (0 = never): the team gathers within
// breach_gather tiles, out of the monolith's reach, then attacks together.
inline constexpr std::uint32_t breach_round = 500;
inline constexpr int breach_gather = 7;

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

// Measurement only: 1 charges each turn's fuel to the section of code that
// spent it and prints the running totals every 100 rounds (scripts/fuel.py).
// 0 = off.
inline constexpr int fuel_log = 0;

} // namespace params
