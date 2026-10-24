"""Drafts and item builds of two or more sets of games, champion by champion.

    python scripts/builds.py top20=meta/analysis/top20-games-20261024.json v31=meta/analysis/v31-1600-unranked.json

Each set is a JSON list of games with match_id and side (a scrape_drafts.py
list, or a fetch_groups.py batch, where side is ours); summaries are read
from meta/summaries/. For each set: how often each champion is drafted and
the most common line-ups, then per champion the shards bought by --round
(default 500) split by stat and by kind, the first emblem's median round
and the most common first three emblems.
"""
import argparse
import json
import statistics as st
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def load(path):
    for g in json.loads(Path(path).read_text(encoding="utf-8")):
        p = ROOT / "meta" / "summaries" / f"{g['match_id']}.json"
        if p.exists() and g.get("side"):
            yield json.loads(p.read_text(encoding="utf-8")), "team" + g["side"].upper()


def tally(path, end):
    t = {"games": 0, "lineups": Counter(), "picked": Counter(), "stat": defaultdict(Counter),
         "kind": defaultdict(Counter), "first": defaultdict(list), "order": defaultdict(Counter)}
    for s, team in load(path):
        t["games"] += 1
        champs = {c["id"]: c["name"] for c in s["champions"] if c["team"] == team}
        t["lineups"][" + ".join(sorted(champs.values()))] += 1
        t["picked"].update(set(champs.values()))
        shards, emblems = defaultdict(list), defaultdict(list)
        for e in s["events"]:
            cid = e["owner"].get("id")
            if cid not in champs or e["kind"] not in ("buyItem", "itemCombination"):
                continue
            for x in e["entries"]:
                r, name = x["timestamp"]["round"], x["target"]["name"]
                if e["kind"] == "buyItem" and r <= end and " Shard of " in name:
                    shards[cid] += [name] * int(float(x["value"]))  # one purchase can be several shards
                elif e["kind"] == "itemCombination" and " Emblem of " in name:
                    emblems[cid].append((r, name))
        for cid, name in champs.items():
            for item in shards[cid]:
                kind, stat = item.split(" Shard of ")
                t["stat"][name][stat] += 1
                t["kind"][name][kind] += 1
            made = sorted(emblems[cid])
            t["first"][name].append(made[0][0] if made else 2001)
            short = lambda n: n.replace(" Emblem of ", " ")
            t["order"][name][" > ".join(short(n) for _, n in made[:3]) or "(none)"] += 1
    return t


def shares(counter, top=4):
    total = sum(counter.values())
    return ", ".join(f"{k} {100 * v / total:.0f}%" for k, v in counter.most_common(top)) if total else "-"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sets", nargs="+", metavar="LABEL=PATH")
    parser.add_argument("--round", type=int, default=500, help="count shards bought up to this round")
    args = parser.parse_args()
    sets = [(label, tally(path, args.round)) for label, path in (a.split("=", 1) for a in args.sets)]

    print("== Drafts (share of games with the champion)")
    names = sorted({n for _, t in sets for n in t["picked"]}, key=lambda n: -sets[0][1]["picked"][n])
    print(f"  {'champion':<16}" + "".join(f"{label:>10}" for label, _ in sets))
    for n in names:
        print(f"  {n:<16}" + "".join(f"{100 * t['picked'][n] / max(t['games'], 1):>9.0f}%" for _, t in sets))
    for label, t in sets:
        print(f"\n  {label} ({t['games']} games), most common line-ups:")
        for lineup, k in t["lineups"].most_common(4):
            print(f"    {100 * k / t['games']:3.0f}%  {lineup}")

    print(f"\n== Builds per champion (shards bought by round {args.round})")
    for n in names:
        if sum(1 for _, t in sets if t["picked"][n]) < 2:
            continue
        print(f"\n  {n}")
        for label, t in sets:
            if not t["picked"][n]:
                continue
            order, k = t["order"][n].most_common(1)[0]
            print(f"    {label:<7} stat: {shares(t['stat'][n])}")
            print(f"    {'':<7} kind: {shares(t['kind'][n], 5)}")
            print(f"    {'':<7} first emblem median round {st.median(t['first'][n]):.0f};"
                  f" first three: {order} ({100 * k / t['picked'][n]:.0f}%)")


if __name__ == "__main__":
    main()
