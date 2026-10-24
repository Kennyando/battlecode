# Why v19 lost to 1600-1650 teams (250 unranked games, 2026-10-22)

v19 went 75-175 (30%), every game on side A. Data: `1600-unranked.json`,
`1600-report.txt` (`batch.py`), camp breakdown from `camps.py`. All numbers
are by round 200 unless stated.

## 1. Our gem captures are small

In losses we capture gem groups as often as the opponent (median 4 vs 5),
but each capture pays **9 gems against their 14**. In wins it's 8 vs 7.
Gold-only clears are rare early (1 vs 0), so the problem is choosing small gem
groups over big ones, not farming gold. This is what v20's camp score
(value per turn of effort) targets.

Worst cases: 00packs (8 vs 28 gems per capture, 0-7), 01concentrated_wealth
(4 vs 8, 0-6), 00corners (4 vs 12, 0-6), 00expanse (4 vs 9).

## 2. We lose more early fights

| | our champion deaths by 200 | theirs |
|---|---|---|
| wins (75) | 1.32 | 2.07 |
| losses (175) | 1.99 | 1.04 |

Win rate when we died to champions less than them by round 200: 29 of 57
(51%); equal: 23 of 89 (26%); more: 23 of 104 (22%). Part of this is being
behind already (fewer items), so not all of it is the fights' fault. Deaths
to camp monsters are lower than the opponent's (219 vs 280 in total).

Maps with the most early deaths (per game by round 60, us/them): 01hooks
3.1/1.2, 00gem_fields 2.8/1.4, 00contest 2.0/0.3, 01starfish 1.5/0.9.

## 3. Maps where we barely farm early

- **00lost_world (0-4):** 2 gem clears by round 200 against their 24. In one
  game three of our champions died to camp monsters in rounds 21-27.
- **01hooks:** first gem capture at round 218 against their 124.
- **00ambush, 01starvation:** first gem capture ~60-80 rounds later than the
  opponent.
- 00contest, 00stampede and 01elk_arena have only 1-2 gem groups, so 0 gems
  early there is expected, not a bug.

# v20 against the same 50 opponents (250 games, sides alternated)

v20 went 69-181 (28%) against v19's 75-175 (30%): no better (noise is about
±3 points). Its gem captures did get bigger, as intended (median 14 gems
against v19's 8), but **it starts much slower**:

| median, us | v19 | v20 |
|---|---|---|
| first gem capture (round) | 45 | 81 |
| gold by round 50 / 100 | 99 / 240 | 40 / 120 |
| gems by round 100 | 21 | 8 |
| gem captures by round 200 | 4 | 2 |
| gems by round 200 | 50 | 45 |

It walks to big, far groups (and waits for the helpers they need) instead of
taking the nearby ones first, so its first items come late and the snowball
goes the wrong way. Data: `v20-1600-groups.tsv`, `v20-1600-unranked.json`,
`v20-1600-report.txt`. 4 summaries failed to download.

# v21 against the same 50 opponents (250 games, sides alternated, 2026-10-23)

v21 went 65-185 (26%), against v19's 30% and v20's 28%. Per 100 rounds, our
share of the opponent's rate:

| | v19 gold | v19 gems | v21 gold | v21 gems |
|---|---|---|---|---|
| rounds 0-100 | 85% | 75% | 79% | **90%** |
| 100-200 | 81% | 67% | 69% | 62% |
| 200-300 | 89% | 77% | 66% | 60% |
| 300-500 | 84% | 62% | 64% | 58% |

What each change did:
- **gem_weight:** gems by round 100 went up (median 28 against v19's 21,
  ahead of the opponent's 24), but captures stayed small (8 gems each, as
  v19), and after round 100 the gem rate fell back to ~60%.
- **Shopping:** gold spent by round 100 fell to 45 (v19 60, opponent 130):
  waiting to finish Treasure in one trip (150 gold) delays the first trip.
- **cautious_rounds:** our deaths to champions by round 200 didn't fall
  (1.87 against v19's 1.79), but we killed fewer of them (0.94 against
  1.35): fewer kills and kill gold, same deaths.
- Gold falls from 85% to 64-69% of the opponent's after round 100.

Data: `v21-1600-groups.tsv`, `v21-1600-unranked.json`, `v21-1600-report.txt`.
The opponents' bots may have changed since v19's batch a day earlier.

# v22 (v21 + tuned settings) against the same 50 opponents (2026-10-23)

v22 went 76-174 (30%), level with v19 (30%), ahead of v21 (26%) and v20
(28%). Our share of the opponent's rate per 100 rounds:

| | v19 gold | v19 gems | v22 gold | v22 gems |
|---|---|---|---|---|
| rounds 0-100 | 85% | 75% | 86% | **106%** |
| 100-200 | 81% | 67% | 74% | **97%** |
| 200-300 | 89% | 77% | 64% | 74% |
| 300-500 | 84% | 62% | 64% | 68% |

- **The first 200 rounds are now even**: median gems by round 200 68 against
  their 67, gold by round 100 279 against 266. Gem captures pay 11 (v19 8),
  deaths to monsters by round 200 halved (0.52 against v19's 0.88).
- **After round 200 we fall behind**: gold drops to 64% of theirs, gems to
  68-74%. Deaths to champions by round 200 are still 1.86 against 1.13.

Data: `v22-1600-groups.tsv`, `v22-1600-unranked.json`, `v22-1600-report.txt`.

## Why v22 falls behind after round 200 (server games + activity log)

Per game per 100 rounds, us / them (server, 250 games):

| | 0-200 | 200-300 | 300-500 |
|---|---|---|---|
| monster damage | 5,628 / 6,047 | 4,660 / 6,425 | 4,678 / 7,076 |
| camp clears | 4.0 / 3.7 | 3.5 / 4.0 | 3.1 / 4.0 |
| deaths to champions | 0.9 / 0.6 | 1.2 / 0.6 | 1.4 / 0.8 |
| kills | 0.5 / 0.9 | 0.5 / 1.2 | 0.7 / 1.4 |
| emblems finished | 0.8 / 1.1 | 1.5 / 2.5 | 1.9 / 3.0 |
| gems per gem capture | 16.1 / 14.0 | 14.6 / 15.5 | 15.9 / 17.2 |

1. **We hit monsters less after round 200** (-17%) while they hit more
   (+6%, then +17%). v19 stayed flat (~5,400). In the local activity log v22
   walks to camps on 38% of turns (v21: 33%) and hits camps on 15% (v21:
   17%): with distance_weight 6 it crosses the map for gem groups once the
   nearby ones are on cooldown.
2. **We lose the mid-game fights about 2 to 1**: 1.2-1.4 deaths to
   champions per 100 rounds against their 0.6-0.8, and half their kills.
   Fighting and chasing rise from 6% of turns before 200 to 9-11% after.
3. **The item gap follows from the gold gap**: both sides spend ~95% of what
   they earn after 200; they finish 2.5-3 emblems per 100 rounds to our
   1.5-1.9.

Gem capture size is now even, so that problem is solved.

# v23 (v22 + no lone chases all game, earlier lone retreat, late distance and grouping) (2026-10-23)

v23 went 60-190 (24%) against v22's 76-174 (30%); worse than v22 against
19 opponents, better against 10. Per game per 100 rounds after round 200,
us / them:

| | v22 200-300 | v23 200-300 | v22 300-500 | v23 300-500 |
|---|---|---|---|---|
| monster damage | 4,660 / 6,425 | 5,326 / 6,418 | 4,678 / 7,076 | 5,304 / 7,283 |
| deaths to champions | 1.2 / 0.6 | 0.9 / 0.5 | 1.4 / 0.8 | 1.1 / 0.5 |
| kills | 0.5 / 1.2 | 0.5 / 0.9 | 0.7 / 1.4 | 0.4 / 1.1 |
| gems collected | 34.9 / 47.5 | 40.3 / 51.0 | 38.0 / 55.8 | 39.7 / 61.6 |
| gems banked | 30.9 / 37.6 | 29.2 / 40.9 | 27.9 / 43.2 | 28.7 / 51.8 |

Our own farming improved as intended (monster damage +13-14%, fewer
deaths, more gems collected), but the opponent's improved more: with us no
longer chasing, they died less (0.5 a window against 0.6-0.8) and banked
far more (51.8 against 43.2 per 100 rounds late). Kills are zero-sum: the
chases v22 made cost us deaths but also cost the opponent deaths, gems and
farming time. Being passive gave that up.

Data: `v23-1600-groups.tsv`, `v23-1600-unranked.json`, `v23-1600-report.txt`.

# v24 (v22 + own-half preference and costlier walking after round 200) (2026-10-23)

v24 went 75-175 (30%), the same as v22 (76-174) and v19; better than v22
against 17 opponents, worse against 16. After round 200 (server, us / them):

| per 100 rounds | v22 200-300 | v24 200-300 | v22 300-500 | v24 300-500 |
|---|---|---|---|---|
| monster damage | 4,660 / 6,425 | 4,809 / 5,956 | 4,678 / 7,076 | 5,192 / 7,157 |
| camp clears | 3.5 / 4.0 | 3.6 / 3.9 | 3.1 / 4.0 | 3.5 / 4.3 |
| deaths to champions | 1.2 / 0.6 | 1.0 / 0.6 | 1.4 / 0.8 | 1.2 / 0.6 |
| gems banked | 30.9 / 37.6 | 27.0 / 37.8 | 27.9 / 43.2 | 28.6 / 48.1 |

Own half, rounds 200-500 (halves.py): gems from our half 19.9 (v22 18.9)
against the opponent's 27.2 from theirs; the opponent took 7.2 from ours (v22
6.0). Our share of clears on our own half barely moved (67% against 65%):
on the server we already farm mostly our half. Locally (against v19/v20) it
went 47% -> 58%, so the local test overstated the change.

# How the 1600-1650 teams farm differently (1,496 games, v19-v24 batches)

`opponents.py` (report: `opponents-report.txt`). Rounds 0-500, us / them.

**The same champion farms much better on their side**, per 100 rounds:

| champion | gold | gems | monster damage | deaths | kills |
|---|---|---|---|---|---|
| Ryth | 57 / 87 | 7 / 11 | 1,265 / 1,461 | 0.33 / 0.18 | 0.10 / 0.25 |
| Vesper Vale | 83 / 135 | 8 / 12 | 1,522 / 1,644 | 0.31 / 0.16 | 0.15 / 0.33 |
| Heart of Ruin | 54 / 97 | 7 / 12 | 594 / 1,296 | 0.33 / 0.18 | 0.13 / 0.23 |
| Marcella | 78 / 106 | 8 / 11 | 1,108 / 1,355 | 0.27 / 0.17 | 0.13 / 0.29 |
| Vendetta | 56 / 102 | 7 / 13 | 1,110 / 1,681 | 0.29 / 0.18 | 0.10 / 0.27 |

So it's not the draft (they also play these five, 29-65% of games; their
other picks win no more often), it's how the champions are built and played.

**Builds are the clearest difference.** Shards bought by round 500:
- Ours: ~70% Health for Ryth, Heart of Ruin, Marcella and Vendetta; emblems
  are Treasure (41-54%), Jungle, Bruiser Health, Durability Health.
- Theirs: mostly damage (Strength 48-75%, Heart of Ruin Focus 43%); Power
  (an emblem worth 6 shards of one stat) is among their most common
  emblems, Treasure only 10-16% (Vesper Vale 34% first).
- Their usual order: Jungle (30% less camp damage) first, Durability Health
  second, then Power of the main stat from the third or fourth emblem.
- Their first emblem comes earlier: median round 312 per champion against
  our 346.

Other differences:
- **Captures:** both sides capture alone ~90% of the time, but their solo
  captures pay a median 7 gems against our 4: stronger champions solo
  bigger groups.
- **Banking:** they tribute 7.9 times a game with a median bag of 18 gems;
  we tribute 5.2 times with 21. Smaller, more frequent tributes lose fewer
  gems to deaths.
- **Deaths:** every one of our champions dies about twice as often as their
  version of it, and gets about half the kills.
- **Wards:** we place 117 a game against their 69; not a gap.

# v25 (v22 with the 1600-1650 teams' damage builds) (2026-10-23)

v25 went 54-196 (22%) against v22's 30%; worse against 23 opponents, better
against 10. Without Treasure most champions earned less gold at every stage
(250 against v22's 283 per 100 rounds by round 200). Heart of Ruin's monster
damage didn't change (596 against 594) on a Focus build.

# How the top 20 teams play (779 ranked games, 2026-10-23)

`meta/drafts-20261023-0710.json`, `top20-games.json`, `top20-report.txt`.

- **Same champions as ours:** Vesper Vale 94% of games, Marcella 88%,
  Heart of Ruin 78%, Ryth 72%, Vendetta 55%.
- **Same builds as ours for Vesper Vale, Ryth and Vendetta** (Treasure >
  Jungle > Bruiser/Durability). The 1600-1650 teams' damage builds were
  the wrong thing to copy.
- **Different for Marcella and Heart of Ruin**: their Marcella goes Treasure
  Focus > Durability Health > Bruiser Focus (36% of shards Focus; ours 0%,
  and our code sets her main stat to Health); their Heart of Ruin's shards
  are 60% Focus (ours 68% Health).
- **Their champions farm ~1.5-2.6x more and die a third as often**, per 100
  rounds by round 500 (top / v19-v24 pooled):

| champion | gold | gems | monster damage | deaths |
|---|---|---|---|---|
| Vesper Vale | 153 / 83 | 15 / 8 | 2,193 / 1,522 | 0.10 / 0.31 |
| Marcella | 138 / 78 | 16 / 8 | 1,639 / 1,108 | 0.11 / 0.27 |
| Heart of Ruin | 92 / 54 | 12 / 7 | 1,545 / 594 | 0.14 / 0.33 |
| Ryth | 71 / 57 | 10 / 7 | 1,590 / 1,265 | 0.15 / 0.33 |
| Vendetta | 107 / 56 | 15 / 7 | 2,019 / 1,110 | 0.13 / 0.29 |

- **Not spread differently**: ~65% of their clears are on their own half,
  like ours; 95% of their gem captures are by one champion.
- **Faster**: after round 200, 4.8 clears per 100 rounds (v22 3.2); 36 gems
  per 100 rounds from their own half (v22 19); a respawned group waits a
  median 37 rounds for them (v22 57-65). First emblem per champion at
  median round 262 (ours 346; their Vesper Vale's at 187).
- **Banking**: 7.6 tributes a game, median bag 22 gems.

Heart of Ruin hits camps on 15.5% of its turns (v22 local activity log),
like our other champions, so its low damage is per hit. It's a melee
champion with a self-shield and a Focus-scaled stunning area dash. Our
try_damage_ability_on only casts on a camp whose own tile is a valid
target, which a dash's landing tile never is, and try_dash_toward is only
used to chase champions: the dash is probably never used on camps.

# v26 (v22 + Focus Marcella and Heart of Ruin, dashes on camps) (2026-10-23)

v26 went 87-163 (35%), the best against these 50 teams (v19, v22, v24:
30%); better than v22 against 20 opponents, worse against 15. 245 of its 250
games were flagged as errored: its camp dash picked landing tiles from the
casting range only, and failed with "Forbidden landing tile" (1,603 times in
32 local games); v27 fixes that.

Per champion, per 100 rounds to round 500 (server, v22 -> v26):

| champion | monster damage | gold | gems | deaths |
|---|---|---|---|---|
| Heart of Ruin | 582 -> 1,046 (opponents' Heart of Ruin: 1,135) | 58 -> 63 | 8 -> 9 | 0.33 -> 0.37 |
| Marcella | 1,078 -> 1,254 | 85 -> 102 | 10 -> 11 | 0.29 -> 0.25 |
| Ryth | 1,265 -> 1,228 | 61 -> 59 | 8 -> 8 | 0.32 -> 0.32 |
| Vesper Vale | 1,604 -> 1,497 | 79 -> 75 | 8 -> 7 | 0.31 -> 0.32 |
| Vendetta | 1,131 -> 1,092 | 56 -> 59 | 8 -> 8 | 0.29 -> 0.30 |

Team, per 100 rounds (v22 -> v26, us / them):

| | 0-200 | 200-300 | 300-500 |
|---|---|---|---|
| monster damage | 5,628 -> 5,993 (opp 5,997) | 4,660 -> 4,989 | 4,678 -> 5,376 |
| gold earned | 283 -> 289 | 292 -> 307 (opp 458 -> 417) | 328 -> 361 (opp 512 -> 478) |
| gems banked | 20.7 -> 20.6 | 30.9 -> 28.5 | 27.9 -> 32.3 (opp 43.2 -> 46.6) |

Our gold reached 75% of the opponent's in rounds 300-500 (v22: 64%), and the
opponent earned less, as our champions contest more. Deaths and kills are
unchanged; own-half gems 20.1 (v22 18.9), the opponent took 5.6 (6.0).

v27 (v26 + reachable dash landings, and no full vision refresh after a dash,
which had run Heart of Ruin out of fuel), 32 local games against v22's:
0 bot faults (v26 84), Heart of Ruin out of fuel 70 times (v22 84, v26 317),
Heart of Ruin monster damage 7,790 per game (v22 3,685), team gold +8%,
gems +17%, monster damage +11%, deaths unchanged.

# v27 (v26 with the dash fixes) (2026-10-23)

v27 went 68-182 (27%), no errored games, against v26's 87-163 (35%) and
v22's 30%. But our own play matched v26's almost exactly (per 100 rounds,
us v27 / v26: gold 288/289, 325/307, 348/361; gems collected 36/36, 38/39,
41/40; monster damage within 3%), and Heart of Ruin improved further
(monster damage 1,312 against 1,046, gold 79 against 63).

The difference is the opponent: against v27 they earned 367/440/522 gold
per 100 rounds (v26's batch: 336/417/478, v22's: 357/458/512), collected
9-16% more gems and banked 52.6 against 46.6 late, tributing 8.5 times a
game (7.5). v26's batch looks like the outlier, with weaker opponent
farming; v27's opponents look like v22's. A batch of 250 games has about
+-3 points of noise, and opponents may update their bots between batches.

# v28 (v27 with the startup fuel cuts) (2026-10-23)

v28 went 67-183 (27%), no errored games, the same as v27 (68-182). Data:
`v28-1600-groups.tsv`, `v28-1600-unranked.json`, `v28-1600-report.txt`.
The fuel cuts didn't change how we farm.

Per champion, per 100 rounds to round 500 (server, v27 -> v28, us / them):

| champion | gold | gems | deaths | opponent's gold |
|---|---|---|---|---|
| Heart of Ruin | 79 -> 67 | 10 -> 10 | 0.39 -> 0.39 | 110 -> 98 |
| Marcella | 98 -> 88 | 10 -> 9 | 0.29 -> 0.28 | 116 -> 115 |
| Ryth | 56 -> 60 | 8 -> 8 | 0.34 -> 0.32 | 98 -> 87 |
| Vesper Vale | 73 -> 69 | 7 -> 7 | 0.35 -> 0.30 | 136 -> 125 |
| Vendetta | 54 -> 62 | 7 -> 9 | 0.34 -> 0.29 | 112 -> 110 |

This batch's opponents farmed less than v27's, close to v26's (opponent
gold per champion v26: Ryth 87, Vesper Vale 123, Heart of Ruin 91, Marcella
105, Vendetta 101), and we still won only 27%. So v26's 35% is not just
weaker opponents. The 8-point gap is still bigger than a batch's noise
(+-3 points), and our farming in v26, v27 and v28 is nearly the same, so it
may come from what the opponents' bots did that batch, not how they farmed.

Where the games are lost is unchanged:
- Gold is even at round 100 (median 270/270), then falls behind: 369/468 at
  round 150, 507/630 at 200 (losses: 333/486, 463/679).
- Our champions die about twice as often (0.28-0.39 against 0.14-0.19 per
  100 rounds) and get a third of their kills (0.09-0.16 against 0.25-0.31).
- Own half (halves.py): a respawned group waits a median 71 rounds for its
  next clear in rounds 0-200 (them 48); after round 200 we use 15% of the
  respawn maximum (them 19%) and clear 3.3 groups per 100 rounds (them 4.1).
- Banking: 4.7 tributes a game, bag 28, first tribute round 406 (them 8.3,
  19, round 348).
- Side B 30-94 (24%), side A 37-88 (30%).

Worst maps: 01islands 0-8, 00swirl 0-7, 00corners 0-6, 01starvation 0-6,
00ambush 0-5, 01boss_battle 1-9. 00contest, 01starvation and 00ambush are
in this batch but not v27's, and we won none of their 14 games.

# Why our champions die twice as often (v28, 2026-10-23)

`scripts/deaths.py` on v28's batch, deaths to enemy champions by round 500
(attackers: the killer plus champions credited with an assist on the same
victim in the same round):

| | us | them |
|---|---|---|
| deaths per game | 5.74 | 3.01 |
| killed by 3-4 champions | 57% | 44% |
| killed 1 on 1 | 12% | 28% |
| died on the enemy's half | 37% | 20% |
| traded a kill back within 3 rounds | 5% | 10% |
| gems lost per death | 4.9 | 4.3 |

Deaths are spread evenly over rounds 0-500 (14-23% per 100 rounds). We get
caught by groups and rarely take anyone with us.

A death log on our last live turn (v28 copy, 32 local games vs v22 and v27,
250 deaths): 78% happened while retreating, 10% in a channel, 6% fighting;
91% were below 30% health on that turn. Retreat starts at 24% health
(retreat_health) and walks to spawn while the enemy keeps hitting.

Locally v28 dies less than v22 and v27 (6.8 against 9.1 a game), and the
attacker counts look like the server's (57% by 3-4 champions), but our own
older bots don't gang up as the 1600-1650 teams do, so local games test
how a change plays, not the server's 2-to-1 gap.

Fixes tried, `scripts/ab.py` (128 games each, 4 seeds x 8 maps x v22/v27 x
both sides, to round 500; mean difference per game against v28 +- standard
error), none kept:

| variant | gems | gold | deaths to champions | kills |
|---|---|---|---|---|
| melee champions hit back while retreating, then walk | -19 +- 11 | -149 +- 86 | 6.8 -> 7.2 | -0.7 +- 0.4 |
| retreat at 40% health with an enemy within threat_radius | -23 +- 11 | -73 +- 87 | 6.8 -> 6.1 | -0.5 +- 0.4 |
| the same, and no chasing below 50% health | -54 +- 11 | -452 +- 97 | 6.8 -> 7.8 | -2.4 +- 0.4 |

- Hitting back while retreating gets more champions killed.
- Retreating earlier is the only one that cut deaths (-10%, and more of
  them on our own half: 53% against 38%), but cost ~7% of gems. Against
  opponents who gang up more it could still come out ahead; only a server
  batch can tell.
- Not chasing when hurt lost a quarter of our kills: many kills are hurt
  champions finishing weakened enemies.

# Tuning v28's farming numbers: run3, run4 and v31 (2026-10-24)

`scripts/tune.py` now tunes v28's 16 farming numbers (camp choice, banking,
ward interval, enemy avoidance) and `--export` turns a run into a bot;
`scripts/ab.py` checks it against v28 over 192 paired local games (6 seeds
x 8 maps x v22/v27 x both sides, to round 500).

- **run3** (old score, zz-idle in a fifth of the games, 245 generations):
  centre +0.23 on its own games. As v30 in ab.py: gems +10 +- 9, gold
  -196 +- 74 (-8%), deaths +1.6 +- 0.3 (+20%). The old score charged ~0.1
  for 20% more deaths, never counted gold after round 300, and the idle
  games rewarded risky farming. Not submitted.
- **New score** (`tune.py`, score 2): gold 2.0 and gems 3.0 by rounds
  100/200/400, banked 1.0, deaths 3.0 as a ratio to the baseline's; no
  zz-idle. It gives v30's A/B games -0.545.
- **run4** (new score, 277 generations): centre about +0.58. Its biggest
  moves: gold_weight 0.147 -> 0.003, gold_detour 2 -> 14, capture_stay
  1 -> 4, effort_weight 15.7 -> 7.0, distance_weight 6 -> 8, claim_bonus
  88 -> 44, max_claimants 4 -> 3, ward_interval 12 -> 21, danger_memory
  15 -> 1, danger_penalty 108 -> 27.
- **v31** is run4's centre with danger_memory kept at 15 (1 nearly ignores
  sightings). ab.py against v28: deaths -0.9 +- 0.4 (-11%), gems banked
  -26 +- 11, gold +92 +- 103, gems collected -10 +- 10, monster damage
  +11%. Of the banked gap, ~4 gems are still carried at round 500 and
  ~12 more are lost on death (+12 +- 3). With danger_memory 1 deaths were
  -0.4. v32 (v31 with capture_stay back to 1) was worse on everything
  (banked -42, lost +17, deaths +0.8), so capture_stay 4 helps as part of
  run4's set.

## v31's batch

v31 went 75-175 (30%), no errored games, against v28's 67-183 (27%):
within the +-3 points a batch varies. Data: `v31-1600-groups.tsv`,
`v31-1600-unranked.json`, `v31-1600-report.txt`.

| | v31 | v28 |
|---|---|---|
| camp clears per game per 100 rounds, 0-200 (them) | 4.8 (4.0) | 4.2 (3.7) |
| camp clears, 200-500 (them) | 4.1 (4.3) | 3.3 (4.1) |
| own-half utilisation after 200 (them) | 19% (20%) | 15% (19%) |
| a respawned group waits for its next clear, 0-200 (them) | 56 (48) rounds | 71 (48) |
| median gold by 200, us/them | 563/694 | 507/630 |
| median gems by 200, us/them | 60/73 | 66/72 |
| tributes per game (them) | 5.0 (8.5) | 4.7 (8.3) |
| first tribute / first emblem per champion | 369 / 289 | 406 / 333 |
| deaths to champions per game | 5.71 | 5.74 |
| gems lost per death | 5.4 | 4.9 |

Farming moved the right way: after round 200 we now clear about as many
groups as the opponent, and Vesper Vale earns 88 gold per 100 rounds
(v28: 69). But gems by round 200 fell; gold_detour 14 makes gold-only
groups easy detours, which may explain gold up and gems down (not checked
clear by clear). Deaths didn't move on the server (locally -11%), and kills
traded back are still 5%. The opponents also farmed ~10% more gold than in v28's
batch, so part of the comparison is the opponents.

# The top 20's drafts and builds (800 ranked games, 2026-10-24)

`scripts/scrape_drafts.py --top 20 --matches 40` (`meta/drafts-20261024-1427.json`),
`scripts/builds.py` (`top20-builds-20261024.txt`, against v31's batch).

- Drafts: their most common line-ups by team size are ours for 5 picks
  (HoR, Marcella, Ryth, Vendetta, Vesper Vale, 37%) and 4 picks (no
  Vendetta, 34%); for 3 picks theirs is HoR + Marcella + Vesper Vale (35%),
  ours HoR + Ryth + Vesper Vale. Tavi is up to 23% of drafts (+9).
- Builds: Vesper Vale, Ryth and Vendetta open as ours. Per emblem slot,
  their most common Marcella (Treasure Focus > Durability Health > Bruiser
  Focus) and a top-3 Heart of Ruin are ours too; Health-first openings are
  close behind. The difference is volume: by round 500 their Vesper Vale
  has 4.9 emblems to our 2.1, and they buy several shards at a time.

# How the top teams farm, turn by turn (30 replays, 2026-10-24)

`scripts/replay_trace/` reads server replays through the visualiser's
engine (positions every round, every move, attack and cast). Games:
Intercontinental Fish vs Univardisty of Shingtonwash, Mite vs procless,
willow best girl vs prism best girl (15 games, both sides), and 15 of
v31's batch games on similar maps (`replay-trace-20261024/`). Rounds 1-500.

| share of champion turns | top 20 | v31 | v31's opponents |
|---|---|---|---|
| hitting camps | 20% | 13% | 16% |
| walking | 56% | 45% | 49% |
| idle / waiting | 7% | 16% | 14% |
| dead | 7% | 20% | 13% |

- Splitting is the same: ~4 champions out in 2.5 clusters, split 3+ ways
  44-47% of rounds, about half of clears solo.
- They farm their own half: 77% of camp hits (v31 58%; middle 19% / 35%).
- They kill camps ~15% faster per champion (68 health per round per
  helper against 59) and clear 23 groups a game to our 19.5.
- They dash to travel. Casts per 100 turns alive: Vesper Vale's dash 7.1
  (ours 1.1), Vendetta's 7.8 (0.6), 81-82% of them away from enemies and
  camp fights; Heart of Ruin's 9.8 (4.2), 53% travel (ours 82% onto camps).
  Overall they cast 246 abilities a game, we 120.
- Mite and willow best girl start a recall on most turns and still act.

## Travel dashes: v33 and v34 (not kept)

ab.py, 192 games each against v31 (difference per game):

| | v33 (dash when ready) | v34 (only with no enemy in sight) |
|---|---|---|
| gems collected | +29 +- 9 | +23 +- 10 |
| gems banked | +21 +- 10 | +16 +- 11 |
| gold | +169 +- 88 | +126 +- 79 |
| deaths | +1.3 +- 0.3 (+18%) | +0.9 +- 0.3 (+12.5%) |
| deaths to champions per game (v31 5.8) | 7.4 | 6.7 |
| tune.py score | -0.03 | -0.06 |

Both farm more and die more; neither beats v31 once deaths count. v34
never dashes with an enemy in view and still dies more, so the dash being
on cooldown in a fight is only part of it (arriving at contested camps
sooner is a guess, not checked). v33 and v34 also stop scout_ward acting
on a turn a tribute or recall starts (engine error 35, 4 a game with
dashes).

# v35 (v31 starting camps early, waiting beside respawns) (2026-10-25)

In the 15 traced server games v31's champions stood idle next to a live
camp on 9.6% of their turns (top 20 teams: 1.0%) and next to a dead one
on 7.9% (3.5%). A log of why each waiting turn waited, 6 local games
against v27, 451 turns: no live monster at the group 46%, too strong for
who's here 32%, an enemy seen near it 12%, takeable but not hit 10%.

- **Start first**: a champion that claims a group starts it before the
  rest arrive if enough champions claim it and those already there can
  take the monsters' hits for start_ahead_turns (10) rounds (can_take).
- **Don't block respawns**: an occupied spawn tile delays a group's
  respawn, and v31 waited on the tiles of respawning groups until
  give_up_turns ran out. v35 waits next to a group the game reports as
  respawning. (A first version also kept off defeated groups whose reward
  was still to capture, which needs standing on them: waiting turns rose
  to 2,819.)
- Also stops scout_ward acting on a turn a tribute or recall starts
  (engine error 35, as in v33).

Waiting turns in the same 6 games: 371 (-18%). ab.py, 192 games against
v31: gold +118 +- 72, gems +1.7 +- 7.6, banked +0.5 +- 8.8, deaths
+0.2 +- 0.3 (tune.py score -0.12, from deaths +4%): even locally, where
waiting is ~5% of turns.

## v35's batch

v35 went 70-180 (28%), no errored games: between v28's 27% and v31's 30%,
within a batch's +-3 points. Data: `v35-1600-groups.tsv`,
`v35-1600-unranked.json`, `v35-1600-report.txt`.

| | v35 | v31 |
|---|---|---|
| median gold by 50 / 200, us/them | 146/130, 582/720 | 106/120, 563/694 |
| median gems by 50 / 200, us/them | 14/8, 53/68 | 12/8, 60/73 |
| clears per 100 rounds, 0-200 / 200-500 | 5.0 / 4.0 | 4.8 / 4.1 |
| own-half utilisation, 0-200 / 200-500 | 25% / 19% | 22% / 19% |
| a respawned group waits for its next clear, 0-200 | 49 rounds | 56 |
| deaths to champions per game | 5.85 | 5.71 |
| tributes per game, first tribute | 4.9, round 369 | 5.0, round 371 |

The opening is quicker (gold by round 50 +38%, more of our half farmed in
rounds 0-200, respawned groups re-cleared 7 rounds sooner), but it fades:
gems by round 200 are lower, rounds 200-500 are unchanged, and deaths and
banking are the same. Not better than v31.

# v36-v40: shopping, camp dashes, lone waits (2026-10-25)

ab.py, 6 seeds x 8 maps (v38-v40: 9, with 00reverse-spiral) x v22/v27 x
both sides, to round 500; difference per game against the base named.

- **Recalls already staggered.** In the 30 traced games, when one of our
  champions gets home no teammate is there 88% of the time (top 20: 78%),
  and 9% of our trips home leave a camp fight with a monster awake (8%).
  They go home 17.6 times a game to v31's 7.7: smaller, more frequent
  buys.
- **v36** (v35, shop_gold 258 -> 150, no recall next to an awake monster):
  gems -10.8 +- 5.7, banked -11.2 +- 5.9, gold -59 +- 56, deaths +0.0
  (tune.py score -0.12). More trips home cost more than smaller buys gain;
  the top teams can afford them because they earn twice the gold.
- **v37** (v36 + v34's travel dash, no enemy in sight, camp walks only):
  gems +18.6 +- 6.6, banked +15.1 +- 6.2, gold +40 +- 62, deaths +0.5 +- 0.2
  (+7%; v33/v34, which also dashed to altars: +12-18%). Score +0.36, the
  first positive in this series.
- **v38** (v37, give up after lonely_give_up_turns (6) at a live group no
  teammate claims; v31-v37 waited give_up_turns, 48). From a server game
  on 00reverse_spiral where Marcella stood 34 rounds alone at a two-wolf
  group: choose_camp counts dead, banking and recalling allies as free to
  come. Against v37: gems +6.1 +- 3.7, banked +5.1 +- 3.6, deaths -0.0,
  score +0.09. **Best version; submitted 2026-10-25.**
- **v39** (v38, danger_penalty 27 -> 108): gems -18.4 +- 6.5, gold
  -194 +- 60, deaths +0.6 +- 0.2 (+8%), score -0.55. Avoiding camps near
  sightings means longer walks and more fights, not fewer; run4's 27 stays.
- **v40** (v38, lonely_give_up_turns 0): gold -147 +- 36, gems -11.9 +- 4.6,
  deaths +0.5 +- 0.2, score -0.43. Teammates often claim a group a few turns
  after the first champion arrives; leaving at once also puts the group on
  its 92-round cooldown.

v38 still carries v36's shop_gold 150, which cost ~11 gems on its own;
v38 with 258 is untested.
