# Silent Fog Walkers: Cambridge Battlecode 2026

Our bot and tooling for [Cambridge Battlecode 2026](https://2026a.battlecode.co.uk/game/home) (event `cambc2026a`), from 2026-10-19 to 2026-10-28.

**The game:**
- Each team drafts 3–5 champions.
- Champions clear monster camps for gold and gems, buy items with the gold, and tribute gems at altars.
- The first team to tribute 1,000 gems wins. Otherwise, at round 2,000 the most gems tributed wins, then lifetime gold, then kills.

**How bots run:**
- Each champion is its own C++ process, compiled to WebAssembly.
- Each has a 100k-instruction fuel budget per turn.
- Champions can't see each other's vision; they share only a few bytes of memory.

Full rules: [GameRules.md](GameRules.md). API: [BotAPICpp.md](BotAPICpp.md).

**Result:** we went from about rank 480 to a peak of **rank 245 of 790+ teams**. The submitted bot is **`bots/v42`**.

## Quick start

1. Install the CLI:
   ```
   python -m pip install --user --force-reinstall cambc==4.0.0
   ```
2. Build a bot: `cambc build bots/v42 --release`. `cambc --help` lists the other commands (run, run-batch, submit, matches, match-groups).
3. Maps live in `maps/`. If `cambc maps pull` fails with HTTP 303, use `python scripts/pull_maps.py`.

## Repository layout

| Path | What it is |
|---|---|
| `bots/v1` … `bots/v42` | Every bot version, each a complete copy. `bots/my-bot` is v5, the original. |
| `bots/v*/src/bot.cpp` | Champion logic: camp choice, fight model, abilities, shopping, banking, wards, team claims. |
| `bots/v*/src/draft.cpp` | The draft: which champions to pick, from a profile of the map. |
| `bots/v*/src/params.h` | All tunable numbers (v13 onwards), with the reason for each value. |
| `bots/zz-idle`, `bots/map-probe` | An idle opponent (for measuring farming speed alone) and a bot that prints map stats. |
| `scripts/` | Testing and analysis tools (see [Tools](#tools)). |
| `meta/analysis/` | Batch results, reports and findings. Start with `1600-findings.md` and `engine2-findings.md`. |
| `meta/drafts-*.json` | Snapshots of the top teams' recent ranked games (drafts, scores, summary ids). |
| `FOLLOW-UPS.md` | What to try next. Written for v38; see [Next steps](#next-steps) for what's changed since. |

## How the bot plays (v42)

- **Draft** (`draft.cpp`): copied from the top teams.
  - 5 picks: Heart of Ruin, Vesper Vale, Marcella, Ryth, Vendetta.
  - 4 picks: the same without Vendetta.
  - The draft also checks whether an altar can be reached without killing a camp, and passes the result to the champions in draft memory.
- **Camp choice** (`choose_camp`): scores every camp group by distance, gems, gold, the effort to kill it, teammates' claims, and recent enemy sightings. Claims go through shared memory, so champions spread out and mostly capture alone.
- **Fight model** (`estimate_needed`, `can_take`): estimates how many champions a group needs from the monsters' health and damage. A champion starts a group early if it can take the hits until help arrives.
- **Abilities:** dashes are cast on camps (where they hit the most monsters) and, with no enemy in sight, to travel faster.
- **Shopping** (`build_for`): emblem builds per champion, copied from the top 20 teams' games. Since engine 2.0 the builds open with Prospector instead of Treasure.
- **Banking** (`bank_gems`): tribute at about 27 gems, preferring altars away from recent enemy sightings. Champions carry an altar lock to cancel enemy tributes.
  - **Gold mode:** on maps where no altar can be reached on foot, champions farm gold for the tiebreak instead.
  - **Teleport banking** (v42): on 02the-pack, champions use a teleport crystal to reach the altar.
- **Wards** scout ahead, and enemy sightings are shared so champions avoid camps and altars near enemies.

## Version history

Win rates are from unranked batches: 250 games against the same 50 teams rated 1600–1650, unless noted otherwise.

| Version | Change | Result |
|---|---|---|
| v1–v5 | First bots. v5 (`my-bot`): fixed draft, gem and camp farming | 55–30 on the ladder vs teams under 1450 |
| v6–v10 | Map-aware draft, ignore enemies on their own spawn, gem groups first, no early altar trips with small bags | v10: 46% vs teams around 1418–1550 |
| v12–v18 | Reachable camps, per-monster fight model, Heart of Ruin support, fuel cuts, parameter tuner, top-team builds, wards, shared sightings | Steady gains in local farming |
| v19 | The top teams' new draft and builds | 30% |
| v20–v21 | Value-per-turn camp scoring; gem weight, shopping and caution changes | 28%, 26% (v20 started too slowly) |
| v22 | v21 with tuned settings | 30%; even with these teams for the first 200 rounds |
| v23–v25 | No chasing, own-half preference, the 1600-level teams' damage builds | 24%, 30%, 22%: none kept |
| v26–v28 | Focus builds for Marcella and Heart of Ruin, dashes on camps (never cast before), dash and fuel fixes | 35%, 27%, 27% |
| v31 | Tuner run4's farming numbers | 30% |
| v35 | Start claimed camps early, wait beside respawning groups, not on them | 28%, with a faster opening |
| v36–v40 | Shopping, travel dashes on camp walks, give up on groups no teammate claims | v38 best in local A/B tests |
| v41 | v38 plus engine 2.0 fixes: walk to live monsters, keep claims, gold mode, Prospector opening | 80 of 140 locally vs v38 on all 70 maps |
| **v42** | v41 plus teleport banking | **83 wins vs v38's 76** on the same 190 server games |
| v43 | v42 with the top 10 teams' drafts | 65 wins vs v42's 83 on the same games: rejected |
| v44 | v42 breaking through the monolith that walls off the altar on 02guardians and 01boss_battle | Tied v42 on those maps (the opened altar helps opponents too): rejected |

The details and the data behind every row are in `meta/analysis/1600-findings.md` (v19–v40), `meta/analysis/engine2-findings.md` (v41–v42) and `HANDOVER.md` (v6–v10, not in git).

## What we learned

- **Early farming decides games, and the gap snowballs.** Losses are even on deaths for a long time while the gold gap grows. So judge a change by gold and gems per 100 rounds, not only by win rate.
- **The top teams win on speed, not on draft or builds.** From 30 traced replays, their champions spend 20% of turns hitting camps (ours: 13%), 7% idle (ours: 16%) and 7% dead (ours: 20%).
- **Look for abilities that are never cast.** Heart of Ruin's dash was never cast on camps until v26. Fixing that nearly doubled its camp damage on the server.
- **Being passive loses.** v9 and v23 died less and farmed more, but the opponent, no longer chased, farmed even more. Kills are zero-sum.
- **Copy the very top, not the teams just above us.** v25 copied the 1600-level teams' damage builds and fell from 30% to 22%. The top 20 played builds much like ours.
- **Local games don't predict the server.** Our own older bots don't gang up the way real opponents do. Use local games to reject changes and catch faults, then confirm on the server.

## Testing

1. **Local A/B test:** `python scripts/ab.py --bots v41 v42`. It plays paired seeded games from both sides and reports differences with standard errors. Games are deterministic, so `game_seed` in `params.h` gives distinct games.
2. **Server batch:**
   1. Submit the bot. Unranked games use the submitted bot.
   2. Queue groups against a fixed list of opponents with `cambc match-groups create <team id>`. Each group is 5 games, and you can queue 50 groups an hour.
   3. Fetch results with `meta/analysis/fetch_groups.py`.
   4. Download match summaries with `scripts/scrape_drafts.py`. This needs `cambc login`.
3. **Paired reruns** (engine 2.0): replay the same groups with another bot (`v38-paired-groups.tsv`, `v42-paired-groups.tsv`). This compares versions on identical opponents, maps and sides, and removes most of the ±3-point noise between batches.

## Parameter tuning with CMA-ES

The bot's behaviour depends on about 30 numbers in `params.h`: how much a gem is worth against a tile of walking, when to bank, when to give up on a camp, and so on. They interact: `gem_weight` only means something relative to `distance_weight`. Setting them by hand stopped working well, so `scripts/tune.py` learns them from self-play.

### Why CMA-ES

- **A black-box problem.** The input is a vector of 16–30 numbers. The output is how well the bot farms, measured by playing games. There's no gradient: a game is a simulation, not a differentiable function.
- **Noisy and non-convex.** Small changes can flip camp choices, and the same settings score differently on different maps.
- **Mid-sized.** Too many parameters for a grid search, and too few for gradient-based or large-scale methods.

CMA-ES (Covariance Matrix Adaptation Evolution Strategy) is a standard choice for this kind of problem. We use the **separable** variant (Ros & Hansen, 2008). It learns one scale per parameter instead of a full covariance matrix, which needs far fewer evaluations to learn: our budget was a few thousand games per run. It's written from scratch in about 60 lines, with no dependencies (`SepCMA` in `tune.py`).

### How it learns

CMA-ES doesn't remember individual candidates. It keeps a probability distribution over good settings and updates it after each generation:
- **`mean`**: the current best guess.
- **`sigma`**: the overall step size.
- **`diag`**: a scale per parameter.
- **Evolution paths:** running averages of recent moves.

Each generation:

1. **Ask:** sample 12 candidates (4 + 3·ln n, for n = 16 parameters) from mean + sigma · √diag · N(0, 1). Parameters are scaled to [0, 1] within their ranges and rounded where they're integers.
2. **Evaluate:** write each candidate into a copy of the bot (`bots/tune-c00` …), build it, and play it in parallel. The unchanged bot plays the same games as a baseline (`bots/tune-base`).
3. **Score** each candidate relative to the baseline on the same games, with 0 meaning "as good as the defaults":
   - gold collected by rounds 100, 200 and 400 (total weight 2.0)
   - gems collected by the same rounds (3.0)
   - gems banked (1.0)
   - minus deaths, as a ratio to the baseline's (3.0)
4. **Tell:** rank the candidates and keep the top half. Only the ranking is used, not the raw scores, which makes the update robust to noise and scaling.
   - Move the mean toward the winners, weighted by rank.
   - **Grow sigma** if recent moves keep pointing the same way, and **shrink it** if they cancel out.
   - Widen or narrow each parameter's scale by how spread out the winners were.

After every generation the state is saved, so an 8-hour run can stop and resume, and every candidate is logged:

| File in `meta/tuning/<run>/` | Contents |
|---|---|
| `log.csv` | every candidate, its metrics and its score |
| `mean_params.h` | the distribution's centre: an average of many winners, so the safer pick |
| `best_params.h` | the single best-scoring candidate, which may just have been lucky |
| `state.json` | mean, sigma, scales and paths, for resuming |

### Dealing with noise

- **Common random numbers:** each generation, the baseline and every candidate play exactly the same maps, opponents and seed. Games are deterministic, so differences come from the settings, not luck.
  - `game_seed` adds a tiny tie-break to camp scores, so each generation gets fresh games and the search can't overfit one set.
  - Maps rotate through the pool from one generation to the next.
- **Cheap evaluations:** candidates resign at round 400, which makes a game ~4× faster. That's still enough, because early farming decides games.
- **Several runs on two machines:** `--seed` gives each person different candidates and games. For v22, two independent 8-hour runs agreed on 18 of 30 parameters, and the final values were their average.
- **Separate validation:** a run's result is never trusted on its own score. `tune.py --export` turns it into a bot, `scripts/ab.py` A/B tests it against its parent over 128–192 paired games with standard errors, and then it's tested on the server.

### Results and lessons

| Run | Tuned | Outcome |
|---|---|---|
| run1 + run2 | v21, all 30 numbers | **v22**: gems by round 100/200/300 +16/+19/+12%, gold +4–5%, deaths −10% (400 local games); server win rate 26% → 30% |
| run3 | v28, 16 farming numbers, old score | Tuner score +0.23, but in A/B tests gems +3% (noise), gold −8%, deaths +20%: **rejected** |
| run4 | v28, 16 farming numbers, new score | **v31**: monster damage +11%, deaths −11% locally; server win rate 27% → 30%, with more camp clears |

- **The objective matters more than the optimiser.** run3 optimised its score well, but the score let deaths cost too little, ignored gold after round 300, and included games against an idle bot that rewarded reckless farming. Rewriting the score (deaths as a ratio, weighed as heavily as gold and gems together) fixed it for run4.
- **Validate outside the training setup.** Local opponents are our own older bots, which don't gang up the way real teams do. So every tuned bot was A/B tested and then checked on the server, where the gains were smaller than locally.

## Tools

| Script | What it does |
|---|---|
| `scripts/scrape_drafts.py` | The top teams' recent ranked games; `--summaries` also downloads the match summaries |
| `scripts/builds.py` | Drafts and per-champion builds (shards by stat, emblem order and timing) for a set of games |
| `scripts/tune.py` | A CMA-ES tuner for `params.h` over local games, scored on gold, gems and deaths to round 400. Resumable; `--export` turns a run into a bot |
| `scripts/ab.py` | Paired local A/B test of bot versions |
| `scripts/deaths.py` | How our champions die: attackers, round, half of the map, kills traded back |
| `scripts/activity.py`, `scripts/fuel.py` | What each champion does per turn, and fuel per code section (turn on `activity_log` / `fuel_log` in `params.h`) |
| `scripts/replay_trace/` | Traces server replays through the visualiser's engine for turn-by-turn data: positions, casts, kill speed |
| `meta/analysis/batch.py`, `opponents.py`, `halves.py`, `camps.py`, `compare.py` | Analyse a server batch: by map and rating, us against the opponent per champion, own-half farming, camp choice, us against the top teams |

## Next steps

`FOLLOW-UPS.md` has the full list. It was written for v38, so the newest priorities, from `engine2-findings.md`, are:

1. **3-champion games:** 14 wins out of 33 for both v42 and v38. Copying the top 10's drafts (v43) lost, so the fix is more likely in how three champions fight than in who they are.
2. **Opening fuel:** `camp_targets()` costs ~290k fuel, so champions lose their first two turns. Compute it during the draft and pass it in draft memory.
3. **Farm faster:** plan respawn-timed routes instead of choosing greedily, cut idle and dead turns, and check every champion's ability use after each patch.

The monolith breach (v44) was tried and only tied v42.

Team: Kennyando (Kennan Neo) and Zhou Yuhang.
