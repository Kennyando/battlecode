"""How champions die to enemy champions: how many enemies took part, when,
where (own half, middle, enemy half) and whether a kill was traded back.

    python scripts/deaths.py meta/analysis/v28-1600-unranked.json        # server batch (meta/summaries/)
    python scripts/deaths.py --local meta/tuning/ab --bot v28            # local ab.py games

Attackers are the killer plus the champions credited with an assist on the
same victim in the same round. Rounds 0-500.
"""
import argparse
import json
import statistics as st
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
END = 500
MAP_GROUPS = json.loads((ROOT / "meta" / "analysis" / "map-groups.json").read_text(encoding="utf-8"))
PHASES = ("0-100", "100-200", "200-300", "300-400", "400-500")


def games(args):
    """(summary, our team, map name) per game."""
    if args.local:
        for path in sorted(Path(args.local).glob(f"{args.bot}-s*.json")):
            side = path.stem.rsplit("-", 1)[1]
            name = path.stem[len(args.bot) + 1:].split("-", 1)[1].rsplit("-", 2)[0]  # s1-00lost-world-v22-a
            yield json.loads(path.read_text(encoding="utf-8")), "team" + side.upper(), name.replace("-", "_")
    else:
        for g in json.loads(Path(args.batch).read_text(encoding="utf-8")):
            path = ROOT / "meta" / "summaries" / f"{g['match_id']}.json"
            if path.exists():
                yield json.loads(path.read_text(encoding="utf-8")), "team" + g["side"].upper(), g["map"]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("batch", nargs="?")
    parser.add_argument("--local")
    parser.add_argument("--bot", default="v28")
    args = parser.parse_args()

    tally = {side: defaultdict(Counter) for side in ("us", "them")}
    bags = {"us": [], "them": []}
    n = 0
    for s, us, map_name in games(args):
        n += 1
        side_of = lambda owner: "us" if owner.get("team") == us else "them"
        assists, kill_rounds, lost = Counter(), defaultdict(list), {}
        for e in s["events"]:
            for x in e["entries"]:
                r = x["timestamp"]["round"]
                if e["kind"] == "assist":
                    assists[(x["target"]["id"], r)] += 1
                elif e["kind"] == "kill" and x["target"].get("kind") == "champion":
                    kill_rounds[side_of(e["owner"])].append(r)
                elif e["kind"] == "gemLoss":
                    lost[(e["owner"]["id"], r)] = float(x["value"])
        spawns = MAP_GROUPS.get(map_name)
        for e in s["events"]:
            if e["kind"] != "death":
                continue
            side = side_of(e["owner"])
            t = tally[side]
            for x in e["entries"]:
                r = x["timestamp"]["round"]
                if r > END or x["context"] != "champion":
                    continue
                t["deaths"]["all"] += 1
                t["attackers"][min(1 + assists[(e["owner"]["id"], r)], 4)] += 1
                t["phase"][PHASES[min((r - 1) // 100, 4)]] += 1
                t["traded"]["yes" if any(abs(k - r) <= 3 for k in kill_rounds[side]) else "no"] += 1
                if spawns:
                    a = e["owner"]["team"] == "teamA"
                    own, other = (spawns["spawnA"][0], spawns["spawnB"][0]) if a else (spawns["spawnB"][0], spawns["spawnA"][0])
                    d_own = max(abs(x["x"] - own[0]), abs(x["y"] - own[1]))
                    d_other = max(abs(x["x"] - other[0]), abs(x["y"] - other[1]))
                    t["where"]["own half" if d_own < d_other - 2 else "enemy half" if d_other < d_own - 2 else "middle"] += 1
                bags[side].append(lost.get((e["owner"]["id"], r), 0.0))

    print(f"{n} games, deaths to enemy champions by round {END}")
    for side in ("us", "them"):
        t = tally[side]
        total = t["deaths"]["all"]
        print(f"\n== {side}: {total / n:.2f} per game")
        for key in ("attackers", "phase", "where", "traded"):
            print(f"  {key:10}", ", ".join(f"{k}: {100 * v / total:.0f}%" for k, v in sorted(t[key].items(), key=lambda kv: str(kv[0]))))
        print(f"  gems lost per death: mean {st.mean(bags[side]):.1f}")


if __name__ == "__main__":
    main()
