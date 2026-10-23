"""How well each side farms its own half of the map, from an unranked batch.

    python meta/analysis/halves.py meta/analysis/v22-1600-unranked.json
    python meta/analysis/halves.py --local meta/tuning/activity/v24     # local activity.py games

Each camp group is on a side's half when its nearest camp is closer (straight
line) to that side's spawn than to the other's by more than 2 tiles, and in
the middle otherwise (meta/analysis/map-groups.json, from the map dumps).
Per phase it reports, for us and the opponent:
  - where clears happen: own half, middle, other half
  - who clears each half's groups (how much of our half the opponent takes)
  - utilisation: clears of a half's groups by its owner per group per 100
    rounds, against the most the respawn timers allow
  - idle rounds: from a group respawning to its next clear (by anyone), for
    each half
"""
import json
import statistics as st
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import camps  # noqa: E402

# Respawn rounds by camp kind (0 wolf, 1 elk, 2 gem cluster, 3 gold cluster,
# 4 monolith, 5 golem; GameRules.md, golem assumed like elk). A group respawns
# on its slowest member's timer.
RESPAWN = {0: 40, 1: 60, 2: 50, 3: 50, 4: 150, 5: 60}
PHASES = [(0, 200), (200, 500)]
MIDDLE = 2


def cheb(a, b):
    return max(abs(a[0] - b[0]), abs(a[1] - b[1]))


def classify(info):
    """group id -> (half, respawn) with half 'A', 'B' or 'mid' (by team spawn)."""
    out = {}
    for g in info["groups"]:
        da = min(cheb((x, y), s) for _, x, y in g["camps"] for s in info["spawnA"])
        db = min(cheb((x, y), s) for _, x, y in g["camps"] for s in info["spawnB"])
        half = "A" if da < db - MIDDLE else "B" if db < da - MIDDLE else "mid"
        out[g["id"]] = (half, max(RESPAWN.get(k, 60) for k, _, _ in g["camps"]), g["gems"], g["gold"])
    return out


def local_games(folder):
    """(game, statistics) pairs from scripts/activity.py's games in `folder`."""
    out = []
    for stats in sorted(Path(folder).glob("*-[ab].json")):
        m, _opp, side = stats.stem.rsplit("-", 2)
        out.append(({"map": m.replace("-", "_"), "side": side}, json.loads(stats.read_text(encoding="utf-8"))))
    return out


def main():
    maps = json.load(open(Path(__file__).parent / "map-groups.json"))
    # A batch's unranked games, or a folder of activity.py games (--local).
    games = local_games(sys.argv[2]) if sys.argv[1] == "--local" else camps.load(sys.argv[1])
    where = defaultdict(lambda: defaultdict(float))     # (side, phase) -> location -> clears
    taken = defaultdict(lambda: defaultdict(float))     # (half owner, phase) -> clearer -> clears
    gems_taken = defaultdict(lambda: defaultdict(float))
    util = defaultdict(list)                            # (side, phase) -> owner clears / max, per group
    idle = defaultdict(list)                            # (half owner side, phase) -> idle rounds
    n = 0
    for g, s in games:
        info = maps.get(g["map"])
        if not info:
            continue
        n += 1
        groups = classify(info)
        us = "team" + g["side"].upper()
        side_of_team = {us: "us", ("teamB" if us == "teamA" else "teamA"): "them"}
        half_owner = {"A": side_of_team["teamA"], "B": side_of_team["teamB"], "mid": "mid"}
        clears = defaultdict(set)  # group -> {(round, team)}
        for e in s["events"]:
            if e["kind"] == "campClear":
                for x in e["entries"]:
                    clears[x["target"]["id"]].add((x["timestamp"]["round"], e["owner"].get("team")))
        caps = camps.captures(s)
        for gid, (half, respawn, gems, gold) in groups.items():
            owner = half_owner[half]
            seq = sorted(clears.get(gid, ()))
            for a, b in PHASES:
                for r, team in seq:
                    if a < r <= b:
                        side = side_of_team[team]
                        loc = "own" if owner == side else "mid" if owner == "mid" else "other"
                        where[(side, (a, b))][loc] += 1
                        taken[(owner, (a, b))][side] += 1
                if owner != "mid":
                    own = sum(1 for r, team in seq if a < r <= b and side_of_team[team] == owner)
                    possible = (b - a) / (respawn + 10)  # respawn plus ~10 rounds to kill and capture
                    util[(owner, (a, b))].append(own / possible)
            for (team, grp, r), gm in caps.items():
                if grp == gid and gm > 0:
                    for a, b in PHASES:
                        if a < r <= b:
                            gems_taken[(owner, (a, b))][side_of_team[team]] += gm
            # idle: respawn (previous clear + capture ~5 + respawn) to the next clear
            for (r0, _), (r1, _) in zip(seq, seq[1:]):
                ready = r0 + 5 + respawn
                if r1 > ready:
                    for a, b in PHASES:
                        if a < ready <= b and owner != "mid":
                            idle[(owner, (a, b))].append(r1 - ready)

    print(f"{n} games; per game; 'own' = the clearer's own half")
    for a, b in PHASES:
        ph = (a, b)
        print(f"\n== rounds {a}-{b} (per game per 100 rounds unless noted)")
        w = (b - a) / 100 * n
        for side in ("us", "them"):
            loc = where[(side, ph)]
            tot = sum(loc.values())
            print(f"  {side:<5} clears {tot / w:4.1f}: own half {100 * loc['own'] / tot:3.0f}%  middle {100 * loc['mid'] / tot:3.0f}%"
                  f"  other half {100 * loc['other'] / tot:3.0f}%")
        for owner in ("us", "them"):
            t = taken[(owner, ph)]
            gt = gems_taken[(owner, ph)]
            other = "them" if owner == "us" else "us"
            print(f"  {owner + chr(39) + 's half' if owner == 'us' else 'their half':<11} clears by owner {t[owner] / w:4.1f}, by the other side {t[other] / w:4.1f}"
                  f"  | gems by owner {gt[owner] / w:5.1f}, by the other side {gt[other] / w:5.1f}")
        for owner in ("us", "them"):
            u = util[(owner, ph)]
            i = idle[(owner, ph)]
            print(f"  {owner:<5} own-half utilisation {100 * st.mean(u):3.0f}% of the respawn maximum;"
                  f" idle after respawn median {st.median(i) if i else 0:.0f} rounds ({len(i) / n:.1f} respawns a game)")


if __name__ == "__main__":
    main()
