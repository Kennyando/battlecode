"""How the opponents farm compared with us, pooled over unranked batches.

    python meta/analysis/opponents.py meta/analysis/1600-unranked.json meta/analysis/v2?-1600-unranked.json

Reads each batch's games and summaries (meta/summaries/) and compares our
champions with the opponent's on: drafts, per-champion farming by type,
champions per gem capture, banking (bag size, trips), item order and timing,
and wards. Rounds 0-500 unless stated.
"""
import json
import statistics as st
import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import batch  # noqa: E402
import camps  # noqa: E402

END = 500


def sides(g):
    us = "team" + g["side"].upper()
    return us, "teamB" if us == "teamA" else "teamA"


def main():
    games = []
    for path in sys.argv[1:]:
        games += camps.load(path)
    n = len(games)
    print(f"{n} games, rounds 0-{END} unless stated; us / them\n")

    # ---------------------------------------------------------- drafts
    comps = Counter()
    picks = {"us": Counter(), "them": Counter()}
    wins_with = defaultdict(lambda: [0, 0])
    for g, s in games:
        us, them = sides(g)
        names = {t: sorted(c["name"] for c in s["champions"] if c["team"] == t) for t in (us, them)}
        comps[tuple(names[them])] += 1
        for side, t in (("us", us), ("them", them)):
            for name in set(names[t]):
                picks[side][name] += 1
        for name in set(names[them]):
            wins_with[name][0] += g["result"] == "loss"  # their win
            wins_with[name][1] += 1
    print("== Champion picks (share of games each side has it)")
    every = sorted(set(picks["us"]) | set(picks["them"]), key=lambda k: -(picks["us"][k] + picks["them"][k]))
    for name in every:
        w = wins_with[name]
        extra = f"   opponent wins with it {100 * w[0] / w[1]:3.0f}%" if w[1] else ""
        print(f"  {name:<14}{100 * picks['us'][name] / n:5.0f}% / {100 * picks['them'][name] / n:4.0f}%{extra}")

    # ---------------------------------------------------------- per champion type
    per = defaultdict(lambda: defaultdict(float))
    count = Counter()
    for g, s in games:
        us, them = sides(g)
        tl = defaultdict(lambda: defaultdict(list))
        for t in s["championTimelines"]:
            tl[t["owner"]["id"]][t["metric"]].append(t["runs"])
        names = {c["id"]: (c["name"], c["team"]) for c in s["champions"]}
        for cid, (name, team) in names.items():
            side = "us" if team == us else "them"
            count[(side, name)] += 1
            for m in ("earnedGold", "collectedGems", "monsterDamageDone", "championDamageDone", "deaths", "kills"):
                per[(side, name)][m] += sum(batch.at(r, END) for r in tl[cid][m])
    print(f"\n== Per champion, per 100 rounds (0-{END}): us / them")
    print(f"  {'champion':<14}{'games':>11}{'gold':>13}{'gems':>11}{'monster dmg':>15}{'champ dmg':>13}{'deaths':>11}{'kills':>11}")
    for name in every:
        cu, ct = count[("us", name)], count[("them", name)]
        if not cu or not ct:
            continue
        f = lambda side, m, c: per[(side, name)][m] / c / (END / 100)
        print(f"  {name:<14}{cu:>5}/{ct:<5}"
              + "".join(f"{f('us', m, cu):>7.0f}/{f('them', m, ct):<5.0f}" for m in ("earnedGold", "collectedGems", "monsterDamageDone", "championDamageDone"))
              + "".join(f"{f('us', m, cu):>6.2f}/{f('them', m, ct):<4.2f}" for m in ("deaths", "kills")))

    # ---------------------------------------------------------- captures, banking, items, wards
    share = {"us": Counter(), "them": Counter()}
    gems_by_size = defaultdict(list)
    bags = {"us": [], "them": []}
    trips = Counter()
    first_bank = {"us": [], "them": []}
    first_emblem = {"us": [], "them": []}
    emblem_order = defaultdict(Counter)
    wards = Counter()
    champs_total = Counter()
    for g, s in games:
        us, them = sides(g)
        side_of = {us: "us", them: "them"}
        caps = defaultdict(list)
        for e in s["events"]:
            team = e["owner"].get("team")
            if team not in side_of:
                continue
            side = side_of[team]
            for x in e["entries"]:
                r = x["timestamp"]["round"]
                if r > END:
                    continue
                if e["kind"] == "gemCollection" and x["context"] == "campGroup":
                    caps[(side, x["target"]["id"], r)].append(float(x["value"]))
                elif e["kind"] == "gemSubmission":
                    bags[side].append(float(x["value"]))
                    trips[side] += 1
                elif e["kind"] == "wardPlacement":
                    wards[side] += 1
        for (side, _, _), vals in caps.items():
            k = min(len(vals), 3)
            share[side][k] += 1
            gems_by_size[(side, k)].append(sum(vals))
        for c in s["champions"]:
            side = side_of[c["team"]]
            champs_total[side] += 1
            ev = [(x["timestamp"]["round"], e["kind"], x) for e in s["events"] if e["owner"].get("id") == c["id"]
                  for x in e["entries"]]
            subs = sorted(r for r, k, _ in ev if k == "gemSubmission")
            first_bank[side].append(subs[0] if subs else 2001)
            embs = sorted((r, x["target"]["name"]) for r, k, x in ev if k == "itemCombination")
            first_emblem[side].append(embs[0][0] if embs else 2001)
            order = " > ".join(e.split(" Emblem")[0] for _, e in embs[:3])
            emblem_order[(side, c["name"])][order] += 1

    print("\n== Gem captures by how many champions shared them")
    for side in ("us", "them"):
        tot = sum(share[side].values())
        print(f"  {side:<5}" + "  ".join(f"{k}{'+' if k == 3 else ''} champions {100 * share[side][k] / tot:3.0f}% (median {st.median(gems_by_size[(side, k)]):.0f} gems)"
                                    for k in (1, 2, 3) if gems_by_size[(side, k)]))
    print("\n== Banking")
    for side in ("us", "them"):
        print(f"  {side:<5} tributes per game {trips[side] / n:5.1f}, median bag {st.median(bags[side]):.0f} gems,"
              f" first tribute per champion median round {st.median(first_bank[side]):.0f}")
    print("\n== Items and wards")
    for side in ("us", "them"):
        print(f"  {side:<5} first emblem per champion median round {st.median(first_emblem[side]):.0f};"
              f" wards placed per game {wards[side] / n:.0f}")
    print(f"\n== First three emblems, most common order per champion")
    for name in every:
        rows = []
        for side in ("us", "them"):
            c = emblem_order[(side, name)]
            if c:
                order, k = c.most_common(1)[0]
                rows.append(f"{side}: {order or '(none)'} ({100 * k / sum(c.values()):.0f}%)")
        if len(rows) == 2:
            print(f"  {name:<14}{rows[0]}\n  {'':<14}{rows[1]}")


if __name__ == "__main__":
    main()
