# Follow-ups: where the bot stands and what to try next

Written 2026-10-27 for whoever picks this up. `meta/analysis/1600-findings.md` has the full story for v19–v40 and every number below, so read it next.

## Where things stand

- **Submitted bot: `bots/v38`** (since 2026-10-25). Start from it.
- **How v38 was built**, each version on top of the last:

  | version | change |
  |---|---|
  | v19 | the top teams' draft |
  | v22 | tuned camp scoring |
  | v26/v27 | Focus builds for Marcella and Heart of Ruin, dashes on camps |
  | v28 | fuel cuts |
  | v31 | tuning run4's farming numbers |
  | v35 | starts claimed camps early, waits beside respawning groups |
  | v36 | shops at 150 gold |
  | v37 | travel dashes on walks to camps, only with no enemy in sight |
  | v38 | gives up after 6 turns at a group no teammate claims |

  v39 and v40 were worse than v38.
- **Results against the same 50 teams rated 1600–1650** (250 unranked games per batch):

  | v19 | v22 | v25 | v26 | v27 | v28 | v31 | v35 |
  |---|---|---|---|---|---|---|---|
  | 30% | 30% | 22% | 35% | 27% | 27% | 30% | 28% |

  v36–v38 were only tested locally with `scripts/ab.py`. **v38 has no server batch yet**, so queueing one is a cheap first job.
- **Diagnosis:** we're about even with 1600-level teams for the first ~100–200 rounds, then fall behind on gold, gems and deaths. Against the top 20 (30 replays traced with `scripts/replay_trace/`), the gap is speed, not draft:

  | share of champion turns, rounds 1–500 | top 20 | v31 |
  |---|---|---|
  | hitting camps | 20% | 13% |
  | idle / waiting | 7% | 16% |
  | dead | 7% | 20% |

  They also farm their own half more (77% of camp hits against our 58%), kill camps ~15% faster per champion, and cast about twice as many abilities.

## 1. Redo the draft and builds for the new patch (do this first)

`draft.cpp` and `build_for()` are the same in v28 and v38. Both were copied from the top teams' games on 22–24 Oct, so a balance patch probably makes some of it wrong.

1. **Find out what changed.** Re-export the rules into `GameRules.md` and diff them against git. Look most closely at:
   - champion numbers, especially ability damage, ranges and dashes
   - item and emblem stats (Treasure's +20% gold especially: every build opens with it)
   - monster stats and respawn timers
2. **Update the numbers the bot hardcodes.** A patch can break these without any error:
   - `stats_of()` in `bots/v38/src/bot.cpp`: monster health and strength per camp type, copied from the SDK for engine 1.0.0. The fight model (`estimate_needed`, `can_take`) depends on them.
   - Monolith stats and range, used by `awake_monolith_zone()`.
   - `assumed_dps` and `assumed_tank` in `params.h`: a fresh champion's damage and health.
   - `primary_stat()` and `priority_for()`, if a champion's role changed.
   - The SDK and cambc version, if a new one ships. Install cambc from your own terminal, not from inside the Claude app (`HANDOVER.md`, Gotchas).
3. **Rescrape the top 20 once the patch has been live for a day or two:**
   ```
   python scripts/scrape_drafts.py --top 20 --matches 40 --summaries
   ```
   Then run `scripts/builds.py` on the result. It prints drafts by team size and per-champion builds: shards by stat, emblem order, and emblem timing. For comparison, `meta/analysis/top20-builds-20261024.txt` is the pre-patch run against v31.
   - **Draft:** we play Heart of Ruin, Vesper Vale, Marcella, Ryth and Vendetta, dropping Vendetta for 4 picks. For 3 picks we take HoR, Vesper and Ryth, but the top 20 took HoR, Marcella and Vesper even before the patch, so that's worth changing anyway. Tavi was rising (23% of drafts).
   - **Builds:** before the patch our emblem order already matched theirs. The difference was volume: by round 500 their Vesper Vale had 4.9 emblems to our 2.1. That's a farming problem, not a build problem.
4. **Copy the top 20, not the 1600–1650 teams.** v25 copied the 1600-level damage builds and dropped from 30% to 22%.
5. **Check that every champion uses its abilities.** `scripts/replay_trace/report.py` reports casts per ability. Heart of Ruin's dash was never cast on camps until v26, and a reworked or newly popular champion could have the same gap.
   - `try_damage_ability_on()` only casts on targets whose own tile is valid.
   - Dashes have their own code: `try_dash_on_camp()` and `try_dash_travel()`.
   - Anything else (cones, lines, buffs, summons) probably needs new code.

## 2. Farm faster (most of the remaining gap)

Where the time goes:
- **Idle turns:** 16% for us against 7% for the top 20. v35 and v38 cut some of this.
- **Dead turns:** 20% against 7%.
- **Hitting camps:** 13% against 20%.

Ideas, roughly in order of promise:

1. **Plan rotations instead of choosing greedily.** `choose_camp()` scores every available group (distance, gems, gold, effort, claims, danger) and picks the best one *right now*. Nothing plans the next 2–3 groups, so champions cross the map once the nearby ones are on cooldown. Options:
   - **Routes:** each champion loops through nearby groups, timed to arrive as each respawns. `ready_round()` and `remember_respawns()` already track the timers.
   - **Territories:** split our half's groups between champions at the start. The top 20 put 77% of their camp hits on their own half.
   - **Pre-positioning:** walk to a group that respawns in N rounds when it's N tiles away. `available()` allows this, but the score doesn't favour it.

   Measure with `meta/analysis/halves.py`. It reports how many rounds a respawned group waits for its next clear: 49 rounds for v35 in rounds 0–200, against the opponent's 48. It also reports own-half utilisation after round 200: 19% for both sides, and higher for the top 20.
2. **Count teammates as free only when they really are.** `choose_camp()` counts dead, banking and recalling allies as free to come. That's why v38 needed its lonely give-up rule. Fixing the count itself would cut waiting at groups that never fill.
3. **Die less without going passive.** We die about twice as often as 1600-level opponents (`scripts/deaths.py`):
   - 57% of our deaths are to 3–4 champions.
   - 78% happen while retreating, and 91% below 30% health.
   - Retreating at 40% health with an enemy near cut deaths by 10% but cost ~7% of gems locally. That fix was never tried on the server, where opponents gang up more.

   Don't just make the bot cautious, though. v9 and v23 farmed better that way and still lost more.
4. **Make shopping and banking cheaper.**
   - v38 still carries v36's `shop_gold = 150`, which cost ~11 gems on its own. **v38 with 258 is untested.**
   - The top 20 go home 17.6 times a game to our 7.7. They can afford it because they earn twice the gold, so don't copy their trip count; shorten the trips instead. Shop on every death and spawn visit (buying Health on spawn heals).
   - We tribute ~5 times a game, with the first at round ~370. Opponents tribute ~8.5 times, the first at ~350, with smaller bags. Try a lower `bank_threshold` after round 200.
5. **Kill camps faster per hit.** Check:
   - focus-fire order against the fight model's order
   - the attack-reset second hit in `hit_unguarded`
   - whether ranged champions hit from max range
6. **Use dashes in more situations.** Travel dashes (v37) were the first change in this series with a positive tuner score. The top 20's Vesper Vale and Vendetta dash ~7 times per 100 turns alive. Ours still dash less, because v37 only allows it on walks to camps with no enemy in sight. Dashing toward altars or home raised deaths in v33 and v34, so test any extension with `ab.py`.
7. **Retune after big changes.** `scripts/tune.py` now scores gold, gems and deaths up to round 400. It gave v31 its numbers (run4). Check any tuned result with `ab.py`, and then on the server.
8. **Fuel.** Set `fuel_log = 1` in `params.h` and run `scripts/fuel.py` to find expensive code sections. Champions that run out of fuel skip turns.

## 3. Mid and late game (lower priority)

- **Contest without chasing.** v23 stopped chasing and lost 6 points, because kills are zero-sum and chases also cost the opponent. Look for cheap fights: low or outnumbered enemies, or ones carrying big bags (the killer takes the bag). We trade a kill back only 5% of the time, against their 10%.
- **Steal respawns on the enemy half** once our own half is on cooldown, starting with groups near the middle.
- **Monoliths:** opponents use them on the maps that have them; we never kill one. v6's attempt failed because it pulled everyone off farming. A late attempt with the whole team, only when we're ahead on items, might work in ~2,000-round games.
- **Altar locks:** we carry one and use it to cancel enemy tributes (`try_lock_enemy_tribute`). Nobody has measured whether it's worth it.
- **Tiebreaks:** about half the games reach round 2,000 and are decided by tributed gems, then lifetime gold. Bank everything before the end, and don't die carrying a full bag in the last ~100 rounds.

## How to test (please keep doing it this way)

1. **Local A/B first:** `python scripts/ab.py`. It plays paired seeded games against a base version and reports differences with standard errors, which is about 5× less noise than comparing averages. Games are deterministic, so seeds (`game_seed`) give distinct games.
2. **Local results don't predict the server**, especially for deaths: our older bots don't gang up the way 1600-level teams do. Use local games to reject changes and to check that a bot has no faults and few `fuelExhausted` events.
3. **Server batch against the same 50 teams:**
   1. Submit the bot. Unranked games use whatever is currently submitted.
   2. Queue one group per opponent with `cambc match-groups create <team id>`, using the teams in `meta/analysis/1600-groups.tsv`. You can queue 50 groups an hour, 5 games each.
   3. Fetch the results with `meta/analysis/fetch_groups.py`.
   4. Download summaries with `scripts/scrape_drafts.py`. This needs `cambc login`, so run it from your own terminal.
   5. Analyse with `batch.py`, `opponents.py`, `halves.py`, `camps.py` and `scripts/deaths.py`.
4. **Expect noise.** A batch varies by about ±3 points, and opponents update their bots between batches (v26's 35% was never reproduced). Judge changes by our gold, gem and death rates, not only by win rate.
5. **Change one thing per version.** When v21 changed three things at once, nobody could tell which one hurt.

## Don't repeat these (tested, and they lost)

- Pack farming (the whole team on one group).
- Monolith fights and escorting gem carriers (v6).
- Fight caution, either fixed retreat thresholds or "only fight if we'd win" (v9, v23).
- Value-per-turn camp scoring that goes for big, far groups first (v20): the first gem capture came at round 81 instead of 45.
- The 1600–1650 teams' damage builds without Treasure (v25).
- Hitting back while retreating, or not chasing below 50% health (v28 death fixes).
- Dashing whenever ready, including to altars (v33, v34): +12–18% deaths.
- A bigger penalty for camps near enemy sightings (v39), or leaving a lonely group at once (v40).
- Choosing camps by walking distance instead of straight-line distance: no gain, and more fuel.
