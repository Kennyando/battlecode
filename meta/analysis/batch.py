"""Break an unranked batch down by opponent rating and map, with farming at rounds 50-200.

    python meta/analysis/batch.py meta/analysis/1600-unranked.json

Reads the rows written by fetch_groups.py and the summaries in meta/summaries/.
Gold is earnedGold and gems collectedGems, summed over each team's champions.
"""
import json
import os
import statistics as st
import sys
from collections import defaultdict

ROUNDS = (50, 100, 150, 200)


def at(runs, round_):
    """Value of a run-length timeline at the end of a round (as in scripts/tune.py)."""
    r, v = 0, 0.0
    for run in runs:
        if r > round_:
            break
        v = float(run["value"])
        r += run["duration"]
    return v


def farming(summary, team):
    tl = defaultdict(list)
    for t in summary["championTimelines"]:
        if t["owner"].get("team") == team:
            tl[t["metric"]].append(t["runs"])
    out = {}
    for r in ROUNDS:
        out[f"gold{r}"] = sum(at(runs, r) for runs in tl["earnedGold"])
        out[f"gems{r}"] = sum(at(runs, r) for runs in tl["collectedGems"])
    return out


def load(path):
    games = []
    for g in json.load(open(path, encoding="utf-8")):
        p = f"meta/summaries/{g['match_id']}.json"
        if not os.path.exists(p):
            continue
        s = json.load(open(p, encoding="utf-8"))
        us = "team" + g["side"].upper()
        them = "teamB" if us == "teamA" else "teamA"
        games.append((g, farming(s, us), farming(s, them)))
    return games


def record(games):
    w = sum(g["result"] == "win" for g, _, _ in games)
    return f"{w}-{len(games) - w} ({100 * w / len(games):.0f}%)"


def farm_line(games):
    med = lambda side, k: st.median(x[k] for x in side)
    us = [u for _, u, _ in games]
    them = [t for _, _, t in games]
    return "  ".join(f"{med(us, f'gold{r}'):>4.0f}/{med(them, f'gold{r}'):<4.0f}" for r in ROUNDS) + "   " + \
        "  ".join(f"{med(us, f'gems{r}'):>3.0f}/{med(them, f'gems{r}'):<3.0f}" for r in ROUNDS)


def header(label):
    gold = "  ".join(f"{'gold' + str(r):^9}" for r in ROUNDS)
    gems = "  ".join(f"{'gems' + str(r):^7}" for r in ROUNDS)
    return f"{label:<22}{'record':<14}{gold}   {gems}"


def main():
    games = load(sys.argv[1])
    print(f"{len(games)} games with summaries; farming is median us/them\n")

    print(header("all"))
    print(f"{'':<22}{record(games):<14}{farm_line(games)}")
    for result, label in (("win", "wins"), ("loss", "losses")):
        sub = [x for x in games if x[0]["result"] == result]
        if sub:
            print(f"{'  ' + label:<22}{len(sub):<14}{farm_line(sub)}")

    print("\n" + header("opponent rating"))
    bands = [(1640, 1651), (1630, 1640), (1620, 1630), (1610, 1620), (1600, 1610)]
    for lo, hi in bands:
        sub = [x for x in games if lo <= x[0]["opp_rating"] < hi]
        if sub:
            print(f"{f'{lo}-{min(hi, 1650)}':<22}{record(sub):<14}{farm_line(sub)}")

    print("\n" + header("map (worst first)"))
    by_map = defaultdict(list)
    for x in games:
        by_map[x[0]["map"]].append(x)
    rate = lambda sub: sum(g["result"] == "win" for g, _, _ in sub) / len(sub)
    for name, sub in sorted(by_map.items(), key=lambda kv: (rate(kv[1]), -len(kv[1]))):
        print(f"{name:<22}{record(sub):<14}{farm_line(sub)}")

    print("\n" + header("side"))
    for side in ("a", "b"):
        sub = [x for x in games if x[0]["side"] == side]
        if sub:
            print(f"{side:<22}{record(sub):<14}{farm_line(sub)}")

    reasons = defaultdict(int)
    for g, _, _ in games:
        reasons[g["end_reason"]] += 1
    print("\nend reasons:", ", ".join(f"{k} {v}" for k, v in sorted(reasons.items(), key=lambda kv: -kv[1])))
    errors = [g for g, _, _ in games if g["bot_error"]]
    print(f"games where our bot errored: {len(errors)}")


if __name__ == "__main__":
    main()
