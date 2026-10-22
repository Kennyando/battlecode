"""Which camps each side farms in the first 200 rounds of an unranked batch.

    python meta/analysis/camps.py meta/analysis/1600-unranked.json [maps...]

A group's gem value is the most gems one capture of it has paid in any game of
the batch (all champions' gemCollection entries in the same round added up), so
groups never seen paying gems count as gold-only. Per side and round 200:
clears of gem groups and of gold-only groups, gems per gem capture, gems lost
on death, and the round of the first gem capture.
"""
import json
import os
import statistics as st
import sys
from collections import defaultdict

BY = 200


def side_of(entry_owner):
    return entry_owner.get("team")


def events(summary, kind):
    for e in summary["events"]:
        if e["kind"] == kind:
            for x in e["entries"]:
                yield e["owner"], x


def captures(summary):
    """(team, group, round) -> gems paid, adding up the champions who shared it."""
    paid = defaultdict(float)
    for owner, x in events(summary, "gemCollection"):
        if x["context"] == "campGroup":
            paid[(side_of(owner), x["target"]["id"], x["timestamp"]["round"])] += float(x["value"])
    return paid


def load(path):
    games = []
    for g in json.load(open(path, encoding="utf-8")):
        p = f"meta/summaries/{g['match_id']}.json"
        if os.path.exists(p):
            games.append((g, json.load(open(p, encoding="utf-8"))))
    return games


def group_values(games):
    value = defaultdict(lambda: defaultdict(float))
    for g, s in games:
        for (team, group, _), gems in captures(s).items():
            value[g["map"]][group] = max(value[g["map"]][group], gems)
    return value


def side_stats(g, s, team, values):
    vals = values[g["map"]]
    clears = [x for o, x in events(s, "campClear") if side_of(o) == team and x["timestamp"]["round"] <= BY]
    # A clear is credited to every champion present; count each (group, round) once.
    cleared = {(x["target"]["id"], x["timestamp"]["round"]) for x in clears}
    gem_clears = sum(1 for grp, _ in cleared if vals.get(grp, 0) > 0)
    caps = [gems for (t, _, r), gems in captures(s).items() if t == team and r <= BY and gems > 0]
    first = min((r for (t, _, r), gems in captures(s).items() if t == team and gems > 0), default=None)
    lost = sum(float(x["value"]) for o, x in events(s, "gemLoss")
               if side_of(o) == team and x["timestamp"]["round"] <= BY)
    return {"gem_clears": gem_clears, "gold_clears": len(cleared) - gem_clears,
            "gems_per_cap": st.median(caps) if caps else 0.0, "gem_caps": len(caps),
            "first_gem": first, "lost": lost}


def med(rows, key):
    xs = [r[key] for r in rows if r[key] is not None]
    return st.median(xs) if xs else float("nan")


def main():
    games = load(sys.argv[1])
    only = set(sys.argv[2:])
    values = group_values(games)
    by_map = defaultdict(list)
    for g, s in games:
        us = "team" + g["side"].upper()
        them = "teamB" if us == "teamA" else "teamA"
        by_map[g["map"]].append((g, side_stats(g, s, us, values), side_stats(g, s, them, values)))

    keys = ("gem_clears", "gold_clears", "gem_caps", "gems_per_cap", "first_gem", "lost")
    print(f"medians by round {BY}, us/them; maps worst first")
    print(f"{'map':<22}{'W-L':<7}{'gem groups':<12}" + "".join(f"{k:>14}" for k in keys))
    rate = lambda rows: sum(g["result"] == "win" for g, _, _ in rows) / len(rows)
    groups = []
    for name, rows in sorted(by_map.items(), key=lambda kv: rate(kv[1])):
        if only and name not in only:
            continue
        w = sum(g["result"] == "win" for g, _, _ in rows)
        vals = values[name]
        gem_groups = sum(1 for v in vals.values() if v > 0)
        cells = "".join(f"{med([u for _, u, _ in rows], k):>7.0f}/{med([t for _, _, t in rows], k):<6.0f}" for k in keys)
        print(f"{name:<22}{f'{w}-{len(rows) - w}':<7}{f'{gem_groups} of {len(vals)}':<12}{cells}")
        groups.append(rows)

    rows = [r for rs in groups for r in rs]
    for label, sub in (("ALL", rows), ("wins", [r for r in rows if r[0]["result"] == "win"]),
                       ("losses", [r for r in rows if r[0]["result"] == "loss"])):
        cells = "".join(f"{med([u for _, u, _ in sub], k):>7.0f}/{med([t for _, _, t in sub], k):<6.0f}" for k in keys)
        print(f"{label:<22}{len(sub):<7}{'':<12}{cells}")


if __name__ == "__main__":
    main()
