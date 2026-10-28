# Engine 2.0 (cambc 4.0.0), v22-branch and v41, 2026-10-28

**Naming:** "v22" in this note is the bot on branch `v22-engine2`: v21 plus
the fixes below. It was built before PRs #18-#23 landed and is *not*
`bots/v22` on main. The same fixes on top of v38 are **`bots/v41`**. The
ranked games below were played by the submitted bot, **v38**.

## What changed on the platform

- **cambc 4.0.0 / SDK 4.0.0** (released 2026-10-25), engine patch `2.0.0` on
  every ranked game since 2026-10-26. A local `cambc run` with the old 3.0.x
  CLI plays the old engine, so local results from it no longer match the
  server. Install 4.0.0 from your own terminal:
  `python -m pip install --user --force-reinstall cambc==4.0.0`.
- **Map pool:** 70 maps (was ~50): 14 new `02*` maps and 5 `adgato-gemcombat*`.
  All are now in `maps/`. Games have 3, 4 or 5 picks.
- **Items** (read from the engine with a probe bot):
  - Monster emblem: +10% → **+15%** camp damage.
  - Treasure emblem: +20% → **+10%** gold. Champions earn only ~700 gold a game
    each (Heart of Ruin 725 in a 1714-round game), so Treasure pays back ~70 of
    its 150.
  - New families, each 5 shards → emblem with a passive:
    tribute (0.33), capture (3), prospector (0.25), hunter (50), skirmish
    (0.05), collectors (0.01). Seen in games: **Prospector** raises a
    capture's gems (11 → 12); **Capture** finishes captures ~3 rounds sooner.
    The others showed nothing obvious against an idle opponent.
  - **Greed**: 25 shards → emblem worth 35 stat points (Power gives 30 for the
    same 750 gold). Unreachable at our gold income.
  - `cambc::get_item_enum(family, stat, shard)` builds an item from a family.

## Where we stand (1460 ranked games by v38, 2026-10-26 to 28, `ranked-20261026-28.json`)

- 721-739 (49%), rating 1570 → 1518.
- **By team size: 3 picks 92-165 (36%), 4 picks 154-164 (48%), 5 picks
  475-410 (54%).** Our 3-pick lineup is Heart of Ruin, Vesper Vale, Ryth; the
  top 10 nearly always take Vendetta there (Vesper/HoR/Vendetta, or
  Marcella/Vendetta/X).
- Top 10 drafts (`meta/drafts-20261028-0144.json`): Vesper 83%, Marcella 80%,
  HoR 80%, **Vendetta 77% (+32)**, Ryth 50% (-21).
- Worst maps: 00rows 1-15, 00collision 3-17, 00lost_world 4-15,
  adgato_gemcombat1 7-24, 02arena 4-13, 02guardians 5-16, 02the_pack 6-19.

## Bugs found by playing v21 alone (against zz-idle)

| map | v21 alone | why |
|---|---|---|
| 02guardians | **0 gems** in 2000 rounds | the only altar is ringed by holes and two monoliths; tributing needs a monolith killed and its tile held |
| 02the-pack | **0 gems** | the only altar sits inside one 48-wolf group; two wolves must die to open a path (dead monsters stay dead until the whole group is captured) |
| 00the-line | 806 gems by round 2000 (opponents beat us there at ~910) | never took the 161-gem line of 23 gem clusters: see fixes 1-3 |
| 00packs | — | claims swapped every turn (fix 4) |

v22 fixes 00the-line and 00packs. For the walled-altar maps see gold mode below.

## From 121 match summaries (after `cambc login`)

**Gold tiebreaks decided 70 of our 1460 games, and we went 27-43:**
01boss_battle 19, 02guardians 18, 02the_pack 17, 00contest 14. On
01boss_battle and 02guardians the altar's only open neighbour is a monolith
tile; on 02the_pack a 48-wolf group rings it. Most of these games end 0-0
on gems, so gold earned decides them. v21 and v38 chase gems they can't
bank, and v21, once it held 15, walked at the unreachable altar for the rest
of the game.

**3-champion games are lost in fights, not farming** (62 losses / 26 wins, by
round 600):

| | our deaths | their deaths | gems we lose on death | tributes (median bag), us / them |
|---|---|---|---|---|
| losses | 8 (6 to champions) | 3 | 65 | 6 (27) / 15 (15) |
| wins | 4 | 6 | 36 | 8 (28) / 10 (14) |

Gems collected are even (216 vs 282 in losses, 246 vs 213 in wins). Our
champion deaths run at about twice theirs from round 50 on in losses, so
it isn't the round-200 chase rule. Opponents bank small bags often. In
our losses their first emblems are mostly Power (1419 Power emblems against
39 Treasure); ours were all Treasure.

## v22 = v21 plus

1. **Walk into reach of the claimed group's live monsters**, not just onto
   any of its spawn tiles. v21 stood on the end of the line it had cleared,
   with the next live cluster 4 tiles away, and waited for help.
2. Aim for tiles **next to** the monster (not anywhere in attack range), and
   **remember them while bushes hide the group**: from some tiles by the line
   Vesper Vale saw no camp at all and stepped back and forth.
3. Built with a few board operations rather than one per monster (each SDK
   call costs fuel).
4. **Claim tie-break:** keep a claim unless earlier slots fill it. Two
   champions claiming a one-champion group on the same round both dropped
   it; on 00packs this reset their give-up counter every turn.
5. **Prospector opening emblem** instead of Treasure (`opening_family`).
6. **Gold mode** (`gold_mode`): the draft checks whether any altar can be
   reached on foot without killing a camp, and passes the answer to the
   champions in draft memory byte 0. If none can, champions never head for
   an altar and rank camps by gold (gold-only groups included). Against v21
   on 02guardians, 02the-pack and 01boss_battle, both sides: 6/6 with it,
   3/6 without; gold earned on 02the-pack ~7500 against ~300. It runs out of
   fuel about once every 12 rounds there (more farming and shopping).
7. New settings, off by default: `kill_turns` (more claims for big groups;
   no gain), `draft_mode` (1 = top-10 drafts, 2 = Marcella/Vendetta first).

## Local results (engine 2.0)

| test | v21 | v22 |
|---|---|---|
| alone, 20 maps: gems banked by 300 / 1000 | 133 / 544 | 172 / 645 |
| alone, 20 maps: mean end round | 1531 | 1393 |
| alone, 40 unseen maps: banked by 300 / 1000, end | 131 / 614, 1368 | 164 / 678, 1266 |
| vs v21, 40 unseen maps, both sides | 40/80 (v21 clone) | **44/80** |
| vs v21, 30 maps, opening emblem | Treasure 34/60 | Prospector 38/60, Monster 37/60 |
| vs v21, 30 maps, `draft_mode` 1 | — | 30/60 |
| vs v21, all 70 maps, both sides (final v22) | — | **89/140** |

No bot faults. Fuel-outs about the same as v21. Champions still lose their
first 2 turns: `camp_targets()` spends ~290k fuel on round 1 (about 50 SDK
calls of 3-8k each), and the champion is suspended until it finishes.

## Earlier next steps (superseded below)

1. **Altar breach** for 02guardians / 02the-pack / 01boss_battle (gold mode
   only wins the tiebreak; opponents who break through win on gems): when no altar is reachable,
   find the cheapest camp tiles to kill to open a path (draft phase has 100x
   fuel and can hand the result over in draft memory), then send the team.
2. **3-champion games** (18% of games, 36%): we lose fights 2:1. Unranked-test
   `draft_mode = 1` (top-10 lineups with Vendetta) and banking smaller bags
   with 3 champions; local mirror games can't measure fights against other
   teams' bots. Locally v22 still loses both sides on adgato_gemcombat1/2/4.
3. Precompute `camp_targets()` in the draft and pass it in draft memory, so
   champions move on round 1.
4. Unranked games for v22 against the v10/v21 opponent lists, judged by gems
   at rounds 100-300.

## v22 on the server (190 unranked games, 2026-10-28)

Submitted as version 32; 38 groups (`v22-groups.tsv`, results in
`v22-unranked.json`) against teams rated 1470-1660, sides alternated.
**63-127 (33%).** Against v38's ranked games over the same days:

| | v22 unranked | v38 ranked |
|---|---|---|
| vs 1470-1560 | 41/95 (43%) | 641/1250 (51%) |
| vs 1560-1660 | 22/95 (23%) | 80/210 (38%) |
| 3 / 4 / 5 picks | 36% / 23% / 37% | 36% / 48% / 54% |
| walled-altar maps | 5/9 | 22/69 |

In 4-5 pick games (157 v22 summaries, 100 v38) v22 farms slower from the
start: gold by 100/300/600 200/684/1421 against 259/900/1950, gems by 100
27 against 36, captures by 600 22 against 32, champion deaths by 600 7
against 4. Fuel-outs and bot faults are the same. The gap is there before
any emblem, so it's the movement/claim changes interacting with opponents,
which mirror games didn't show. Different opponents and maps, so a paired
rerun against the same groups (`--source-group`, same maps and sides) is
the next test.

## Paired rerun: v22 is better than v21 after all

v21 (resubmitted as version 33) replayed the same 38 groups with
`--source-group` (same opponent bot versions), the same maps and the same
sides (`v21-paired-groups.tsv`, `v21-paired.json`):

| 190 identical games | v22 | v21 |
|---|---|---|
| wins | **63** | 55 |
| vs 1470-1560 / 1560-1660 | 41 / 22 | 36 / 19 |
| 3 / 4 / 5 picks | 12 / 12 / 39 | 9 / 6 / 40 |
| walled-altar maps | 5 | 0 |

Of the games only one of them won, v22 won 25 and v21 17 (sign test
p ~ 0.28, so not conclusive on its own). The "worse than v21" table above
compared v22 against different, weaker opponents in v38's ranked games:
the test teams were stronger. **Only paired reruns are a fair comparison.**
The farming gap in the summaries is the opponents' strength, not v22.

## v41 = v38 plus the same fixes

`bots/v41` is v38 (the submitted bot) with the reach fix and its bush
memory, the claim tie-break, gold mode and the Prospector opening
(`opening_family = 9`, `gold_mode = 1`, `draft_mode = 0`: v38's draft). The
reach fix keeps v35's "wait beside a respawning group" and v37's travel
dashes.

Local, engine 2.0:

| alone vs zz-idle (end round / gems banked) | v38 | v41 |
|---|---|---|
| 00the-line | 1511 / 978 | 581 / 794 (won) |
| 01concentrated-wealth | 2000 / 894 | 1603 / 945 |
| 02harvest | 1395 / 923 | 1193 / 985 |
| 00anvil | 1418 / 986 | 1133 / 994 |
| 02guardians / 02the-pack / 01boss_battle gold | 386 / 320 / 2232 | 4328 / 8841 / 11208 |

Against v38 on all 70 maps, both sides: **80/140**. Fuel-outs are higher
(~25 a game), mostly on gold-mode maps where it farms and shops far more.
## v42 = v41 plus teleport banking

On 02the-pack the only altar sits inside a 48-wolf ring two tiles thick,
with open tiles next to the altar. A teleport crystal (10 gold, 3 tiles,
ignores terrain, 3-turn channel) from just outside lands inside. The draft
finds the launch tile nearest our spawn and passes it in draft memory bytes
1-5 (flag 4 in byte 0; gold mode is then off). Champions carry a crystal,
bank bags of 40+ by teleporting in, and recall home after tributing.
02guardians and 01boss_battle have no open tile next to the altar, so they
stay in gold mode.

Alone on 02the-pack: v41 banks 0 gems, v42 964 by round 1076. Against v41
and v38 there, both sides: 4/4, all by reaching ~1000 gems.

## Paired server results: v38 is the strongest base

v38 (restored as version 35) replayed the same 38 groups (`v38-paired-groups.tsv`,
`v38-paired.json`). On the identical 190 games:

| | wins | vs 1470-1560 / 1560-1660 | 3 / 4 / 5 picks | walled-altar maps |
|---|---|---|---|---|
| **v38** | **76** | 51 / 25 | 14 / 10 / 52 | 2 |
| v22 (branch) | 63 | 41 / 22 | 12 / 12 / 39 | 5 |
| v21 | 55 | 36 / 19 | 9 / 6 / 40 | 0 |

Of the games only one of them won, v38 beat the v22 branch 28-15. So the
fixes belong on v38, which is what v41/v42 are.

## v42 beats v38 on the server

v42 (version 36) replayed the same 38 groups (`v42-paired-groups.tsv`,
`v42-paired.json`). On the identical 190 games:

| | wins | vs 1470-1560 / 1560-1660 | 3 / 4 / 5 picks | walled-altar maps |
|---|---|---|---|---|
| **v42** | **83** | 54 / 29 | 14 / 14 / 55 | 6 |
| v38 | 76 | 51 / 25 | 14 / 10 / 52 | 2 |

Of the games only one of them won, v42 won 25 and v38 18. On the walled
maps v42 won 3 gold tiebreaks v38 lost and one 02the-pack game on gems. No
bot faults. **v42 is the submitted bot (version 36).**

## v43: the top 10's drafts lose (paired)

v43 is v42 with `draft_mode = 1` (Vesper Vale, Heart of Ruin, Vendetta for
3 picks; Vesper, Vendetta, HoR, Marcella for 4; the same five champions in
a different order for 5). Version 37, the same 38 groups
(`v43-paired-groups.tsv`, `v43-paired.json`):

| | wins | 3 / 4 / 5 picks |
|---|---|---|
| v43 | 65 | 13 / 10 / 42 |
| **v42** | **83** | 14 / 14 / 55 |

Of the games only one of them won, v42 won 32 and v43 14. Even 5-pick games
dropped (55 to 42) with the same five champions, so **pick order alone
matters** (turn order, claim slots). Copying the top teams' drafts doesn't
transfer to our bot. v42 was resubmitted (version 38).

## v44 = v42 plus a monolith breach

On 02guardians and 01boss_battle the altar's only open neighbour is a
monolith tile (20,000 health, 200 damage a turn). From `breach_round`
(500) v44's champions claim that monolith, wait just outside its reach
until every live teammate is within `breach_gather` (7) tiles, then attack
together. While its reward waits they capture it (200 gems); while it's
dead or respawning the altar is open, so gold mode is off and they bank
normally. Any tribute beats a 0-0 gold tiebreak, since gems are checked
first.

A first try without gathering (champions in one at a time from round 400)
killed it by round ~1000 after 32-41 deaths. With gathering, locally:

| | alone vs zz-idle | vs v42, both sides |
|---|---|---|
| 02guardians | 989 gems banked, 17 deaths | 2/2, 400 gems each |
| 01boss_battle | 897 by round 1037, 7 deaths | 2/2, ~970 gems each |

Elsewhere v44 plays the same games as v42.

### On the server: no better than v42

10 groups against the first 10 paired opponents, each 02guardians,
01boss_battle, 02the_pack, 00contest and 00ambush with sides alternated:
v44 (version 39) first, then v42 (version 40) replaying them with
`--source-group` (`v44-walled*.{tsv,json}`, `v42-walled*.{tsv,json}`).

| | v44 | v42 |
|---|---|---|
| 01boss_battle | **8/10** | 6/10 |
| 02guardians | 5/10 | **7/10** |
| 02the_pack, 00contest, 00ambush (identical code) | 24/30 | 24/30 |

The control maps came out identical, so the pairing holds. On the two
monolith maps it's 13/20 each. Breaking through opens the altar for both
teams (the freed tile is reachable from either side on both maps):
against v42, which stays in gold mode, opponents mostly scored 0; against
v44 they tributed through our opening (e.g. 230-459 and 200-203 gem
tiebreaks lost on 02guardians). **v42 stays the submitted bot** (version
40). A breach would need to hold the freed tile so only we can use it.

## Next steps

1. **Monolith breach**: v44 above; only worth retrying if the freed tile
   can be held so opponents can't tribute through it. for 02guardians and 01boss_battle: gold mode wins the
   gold tiebreak, but opponents who kill the monolith next to the altar win
   on gems.
2. **3-champion games**: still 14/33 for both v42 and v38; we lose fights
   2:1 there. Paired-test `draft_mode = 1` (top-10 drafts with Vendetta).
3. **Opening fuel**: champions lose their first 2 turns to `camp_targets()`
   (~290k fuel); it could be computed in the draft and passed in draft memory.
