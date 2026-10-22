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
