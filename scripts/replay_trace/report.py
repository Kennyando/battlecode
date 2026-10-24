"""Farming patterns from replay traces: turn use, splitting, how camps are killed.

    python scripts/replay_trace/report.py <dir> <repo dir>

Reads <dir>/traces/<id>.json (written by tracer.js), <dir>/top-picked.json
(top-vs-top games: both sides are reported, by team) and <dir>/v31-picked.json
(our games: our side, and the opponents'), each a list of {match_id, map,
side, team, opponent}; and the repo's meta/summaries/<id>.json (champion
names, camp clears) and meta/analysis/map-groups.json (spawns). Rounds 1-500.
Traces of the 2026-10-24 comparison: 1600-findings.md, "How the top teams
farm, turn by turn".
"""
import json
import statistics as st
import sys
from collections import Counter, defaultdict
from pathlib import Path

S, REPO = Path(sys.argv[1]), Path(sys.argv[2])
END = 500
MAPS = json.loads((REPO / "meta/analysis/map-groups.json").read_text(encoding="utf-8"))
MOVE, ATTACK, CAST = 4, 5, 6


def cheb(a, b):
    return max(abs(a[0] - b[0]), abs(a[1] - b[1]))


def analyse(game, team_letter):
    tr = json.loads((S / "traces" / f"{game['match_id']}.json").read_text(encoding="utf-8"))
    summ = json.loads((REPO / "meta/summaries" / f"{game['match_id']}.json").read_text(encoding="utf-8"))
    team = 0 if team_letter == "a" else 1
    tname = "team" + team_letter.upper()
    names = {c["id"]: c["name"] for c in summ["champions"]}
    champs = [i for i, c in enumerate(tr["meta"]["champs"]) if c[0] == team]
    enemies = [i for i, c in enumerate(tr["meta"]["champs"]) if c[0] != team]
    camps = tr["meta"]["camps"]  # [group, type, x, y, maxHealth]
    camp_at = {(c[2], c[3]): k for k, c in enumerate(camps)}
    group_of = [c[0] for c in camps]
    spawns = MAPS.get(game["map"], {})
    own_sp = [tuple(p) for p in spawns.get("spawnA" if team == 0 else "spawnB", [])]
    oth_sp = [tuple(p) for p in spawns.get("spawnB" if team == 0 else "spawnA", [])]
    rounds = {r[0]: r for r in tr["rounds"] if r[0] <= END}

    def half(pos):
        if not own_sp: return "?"
        d1, d2 = min(cheb(pos, p) for p in own_sp), min(cheb(pos, p) for p in oth_sp)
        return "own" if d1 < d2 - 2 else "enemy" if d2 < d1 - 2 else "middle"

    # Actions per (round, champion).
    acts = defaultdict(list)
    for r, c, kind, fx, fy, tx, ty, slot in tr["acts"]:
        if r <= END and c in champs:
            acts[(r, c)].append((kind, (tx, ty), slot))

    out = {"turns": Counter(), "clusters": [], "split3": 0, "farm_rounds": 0, "camp_hits": Counter(),
           "camp_half": Counter(), "casts": Counter(), "clears": [], "per_champ": defaultdict(Counter),
           "per_champ_casts": defaultdict(Counter), "recall_starts": 0}
    for r, rec in sorted(rounds.items()):
        chs, cst = rec[1], rec[2]
        alive_camp = lambda k: cst[k] == 0 or cst[k][0] > 0
        out_on_map = []
        for c in champs:
            x, y, alive, hp, mhp, gems, gold, chan = chs[c]
            a = acts.get((r, c), [])
            camp_hit = enemy_hit = False
            for kind, tgt, slot in a:
                if kind == ATTACK:
                    k = camp_at.get(tgt)
                    if k is not None: camp_hit = True; out["camp_hits"]["basic"] += 1; out["camp_half"][half(tgt)] += 1
                    else: enemy_hit = True
                elif kind == CAST:
                    near_camp = any(cheb(tgt, (cc[2], cc[3])) <= 2 and (cst[k] != 0 and cst[k][0] > 0) for k, cc in enumerate(camps))
                    near_enemy = any(chs[e][2] and cheb(tgt, chs[e][:2]) <= 2 for e in enemies)
                    what = "camp" if near_camp and not near_enemy else "champion" if near_enemy else "other"
                    out["casts"][what] += 1
                    out["per_champ_casts"][names.get(c, c)][what] += 1
                    if what == "camp": camp_hit = True; out["camp_hits"]["ability"] += 1
                    if what == "champion": enemy_hit = True
            # A channel counts only on turns with nothing else: Mite's and willow best
            # girl's bots start a recall (action 11) on most turns and still act.
            if not alive: act = "dead"
            elif camp_hit: act = "hitting camp"
            elif enemy_hit: act = "fighting champion"
            elif any(k == MOVE for k, _, _ in a): act = "walking"
            elif chan: act = "channel (recall/tribute)"
            else: act = "idle / waiting"
            if any(k == 11 for k, _, _ in a): out["recall_starts"] += 1
            out["turns"][act] += 1
            out["per_champ"][names.get(c, c)][act] += 1
            if alive and not chan and own_sp and min(cheb((x, y), p) for p in own_sp) > 2:
                out_on_map.append((x, y))
        # Clusters among champions out on the map (linked within 4 tiles).
        if len(out_on_map) >= 2:
            parent = list(range(len(out_on_map)))
            def find(i):
                while parent[i] != i: i = parent[i]
                return i
            for i in range(len(out_on_map)):
                for j in range(i):
                    if cheb(out_on_map[i], out_on_map[j]) <= 4: parent[find(i)] = find(j)
            n = len({find(i) for i in range(len(out_on_map))})
            out["clusters"].append((n, len(out_on_map)))
            out["split3"] += n >= 3
            out["farm_rounds"] += 1

    # Camp clears by this team: helpers and time from first damage to the clear.
    for e in summ["events"]:
        if e["kind"] != "campClear" or e["owner"].get("team") != tname: continue
        for x in e["entries"]:
            r, g = x["timestamp"]["round"], x["target"]["id"]
            if r > END: continue
            members = [k for k, gg in enumerate(group_of) if gg == g]
            start = r
            while start - 1 in rounds and any(rounds[start - 1][2][k] != 0 and rounds[start - 1][2][k][0] > 0 for k in members):
                start -= 1
            helpers = {c for (rr, c), a in acts.items() if start <= rr <= r for kind, tgt, _ in a
                       if (kind == ATTACK and camp_at.get(tgt) in members)
                       or (kind == CAST and any(cheb(tgt, (camps[k][2], camps[k][3])) <= 2 for k in members))}
            kind = Counter(camps[k][1] for k in members)
            out["clears"].append({"round": r, "secs": r - start, "helpers": len(helpers), "size": len(members),
                                  "hp": sum(camps[k][4] for k in members), "kinds": dict(kind)})
    return out


def merge(results):
    m = {"turns": Counter(), "camp_hits": Counter(), "camp_half": Counter(), "casts": Counter(), "clears": [],
         "clusters": [], "split3": 0, "farm_rounds": 0, "per_champ": defaultdict(Counter),
         "per_champ_casts": defaultdict(Counter), "games": len(results), "recall_starts": 0}
    for r in results:
        for k in ("turns", "camp_hits", "camp_half", "casts"): m[k] += r[k]
        m["clears"] += r["clears"]; m["clusters"] += r["clusters"]
        m["split3"] += r["split3"]; m["farm_rounds"] += r["farm_rounds"]; m["recall_starts"] += r["recall_starts"]
        for n, c in r["per_champ"].items(): m["per_champ"][n] += c
        for n, c in r["per_champ_casts"].items(): m["per_champ_casts"][n] += c
    return m


def pct(counter, key):
    tot = sum(counter.values())
    return 100 * counter[key] / tot if tot else 0


def report(label, m):
    print(f"\n######## {label} ({m['games']} team-games, rounds 1-{END})")
    tot = sum(m["turns"].values())
    print("  turns: " + ", ".join(f"{k} {100 * v / tot:.0f}%" for k, v in m["turns"].most_common()))
    print(f"  recall starts per game {m['recall_starts'] / m['games']:.0f}")
    hits = sum(m["camp_hits"].values())
    print(f"  camp hits per game {hits / m['games']:.0f}: basic attacks {pct(m['camp_hits'], 'basic'):.0f}%,"
          f" abilities {pct(m['camp_hits'], 'ability'):.0f}%; on own half {pct(m['camp_half'], 'own'):.0f}%,"
          f" middle {pct(m['camp_half'], 'middle'):.0f}%, enemy half {pct(m['camp_half'], 'enemy'):.0f}%")
    ct = sum(m["casts"].values())
    print(f"  ability casts per game {ct / m['games']:.0f}: on camps {pct(m['casts'], 'camp'):.0f}%,"
          f" on champions {pct(m['casts'], 'champion'):.0f}%, other (self/ally/ground) {pct(m['casts'], 'other'):.0f}%")
    if m["clusters"]:
        print(f"  out on the map: {st.mean(c for _, c in m['clusters']):.1f} champions in"
              f" {st.mean(n for n, _ in m['clusters']):.1f} clusters on average; split 3+ ways"
              f" {100 * m['split3'] / max(m['farm_rounds'], 1):.0f}% of rounds")
    cl = m["clears"]
    if cl:
        print(f"  clears per game {len(cl) / m['games']:.1f}; per clear: median {st.median(c['secs'] for c in cl):.0f}"
              f" rounds from first hit, helpers {st.mean(c['helpers'] for c in cl):.1f}"
              f" (solo {100 * sum(c['helpers'] <= 1 for c in cl) / len(cl):.0f}%)")
        by_size = defaultdict(list)
        for c in cl: by_size[min(c["helpers"], 3)].append(c["secs"])
        print("  time to clear by helpers: " + ", ".join(f"{k}{'+' if k == 3 else ''}: {st.median(v):.0f} rounds ({len(v)})"
                                                         for k, v in sorted(by_size.items()) if k))
        fights = [c for c in cl if c["secs"] >= 2 and c["helpers"] >= 1 and c["hp"] >= 1000]
        if fights:
            print(f"  kill speed on groups of 1000+ health: median {st.median(c['hp'] / c['secs'] / c['helpers'] for c in fights):.0f}"
                  f" health per round per helper, {st.median(c['hp'] / c['secs'] for c in fights):.0f} per round in all ({len(fights)} clears)")
    print("  per champion (share of its turns): hitting camp / walking / idle / fighting / dead | casts per 100 turns (on camps)")
    for n, c in sorted(m["per_champ"].items(), key=lambda kv: -sum(kv[1].values())):
        t = sum(c.values())
        if t < 400: continue
        k = m["per_champ_casts"][n]
        print(f"    {n:<14} {100 * c['hitting camp'] / t:4.0f}% {100 * c['walking'] / t:5.0f}% {100 * c['idle / waiting'] / t:5.0f}%"
              f" {100 * c['fighting champion'] / t:5.0f}% {100 * c['dead'] / t:5.0f}% | {100 * sum(k.values()) / t:4.1f} ({100 * k['camp'] / t:.1f})")


def main():
    top = json.loads((S / "top-picked.json").read_text(encoding="utf-8"))
    ours = json.loads((S / "v31-picked.json").read_text(encoding="utf-8"))
    groups = defaultdict(list)
    for g in top:
        other = "b" if g["side"] == "a" else "a"
        groups[g["team"]].append((g, g["side"])); groups[g["opponent"]].append((g, other))
    top_all = []
    for team, games in groups.items():
        res = [analyse(g, side) for g, side in games if (S / "traces" / f"{g['match_id']}.json").exists()]
        top_all += res
        report(team, merge(res))
    report("ALL TOP TEAMS", merge(top_all))
    v31 = [analyse(g, g["side"]) for g in ours if (S / "traces" / f"{g['match_id']}.json").exists()]
    report("v31 (us)", merge(v31))
    opp = [analyse(g, "b" if g["side"] == "a" else "a") for g in ours if (S / "traces" / f"{g['match_id']}.json").exists()]
    report("v31's 1600-1650 opponents", merge(opp))


if __name__ == "__main__":
    main()
