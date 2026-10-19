"""Pull the draft picks top ladder teams used in their recent ranked games.

Uses the public (no sign-in) match API on the event site. Each run saves a
snapshot to meta/drafts-<timestamp>.json and prints a summary, plus pick-rate
changes against the previous snapshot so you can watch the meta move.

    python scripts/scrape_drafts.py                 # top 10, last 6 ranked sets each
    python scripts/scrape_drafts.py --top 20 --groups 10
"""

import argparse
import json
import time
import urllib.request
from collections import Counter, defaultdict
from datetime import datetime, timezone
from pathlib import Path

BASE = "https://2026a.battlecode.co.uk/api/v1"

# Order of cambc::champion_draft (BotAPICpp.md); the API reports picks as these indices.
CHAMPIONS = ["ryth", "vesper_vale", "vendetta", "cassi_and_issac", "stellar", "prism",
             "marcella", "willow", "ren", "varg", "tavi"]


def get(path, delay):
    time.sleep(delay)
    request = urllib.request.Request(BASE + path, headers={"User-Agent": "draft-meta-script"})
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def scrape(top, groups_per_team, delay):
    ladder = get(f"/ladder?page=1&pageSize={top}&snapshot=latest&category=all", delay)
    games = []
    for team in ladder["teams"][:top]:
        team_id = team["teamId"]
        groups = get(f"/match-groups?scope=all&team={team_id}", delay)["groups"]
        ranked = [g for g in groups if g["kind"] == "ranked" and g["status"] == "finished"]
        print(f"#{team['rank']:>3} {team['name']}: {len(ranked[:groups_per_team])} ranked sets")
        for group in ranked[:groups_per_team]:
            detail = get(f"/match-groups/{group['id']}", delay)
            for match in detail.get("matches", []):
                ours = next((s for s in match["sides"] if s["teamId"] == team_id), None)
                theirs = next((s for s in match["sides"] if s["teamId"] != team_id), None)
                if not ours or not ours.get("draft"):
                    continue
                games.append({
                    "match_id": match["id"],
                    "rank": team["rank"],
                    "team": team["name"],
                    "rating": round(team["rating"]),
                    "map": match.get("map"),
                    "rounds": match.get("rounds"),
                    "end_reason": match.get("endReason"),
                    "result": ours.get("result"),
                    "score": ours.get("score"),
                    "draft": [CHAMPIONS[int(i)] for i in ours["draft"]],
                    "opponent": theirs and theirs["teamName"],
                    "opponent_draft": [CHAMPIONS[int(i)] for i in theirs["draft"]]
                                      if theirs and theirs.get("draft") else None,
                })
    return games


def pick_rates(games):
    counts = Counter(c for g in games for c in set(g["draft"]))
    return {c: counts[c] / len(games) for c in CHAMPIONS} if games else {}


def summarize(games, previous):
    print(f"\n{len(games)} games\n")

    rates = pick_rates(games)
    wins = Counter(c for g in games if g["result"] == "win" for c in set(g["draft"]))
    picked = Counter(c for g in games for c in set(g["draft"]))
    old_rates = pick_rates(previous) if previous else {}

    print(f"{'champion':<16}{'pick %':>8}{'win %':>8}{'change':>9}")
    for champ in sorted(CHAMPIONS, key=lambda c: -rates[c]):
        if not picked[champ]:
            continue
        change = f"{(rates[champ] - old_rates.get(champ, 0)) * 100:+.0f}" if previous else ""
        print(f"{champ:<16}{rates[champ] * 100:>7.0f}%{wins[champ] / picked[champ] * 100:>7.0f}%{change:>9}")

    print("\nFirst pick:", ", ".join(f"{c} {n}" for c, n in
                                     Counter(g["draft"][0] for g in games).most_common()))
    print("Team sizes:", ", ".join(f"{k} picks: {v}" for k, v in
                                     sorted(Counter(len(g["draft"]) for g in games).items())))

    by_team = defaultdict(list)
    for g in games:
        by_team[(g["rank"], g["team"])].append(g)
    print()
    for (rank, name), team_games in sorted(by_team.items()):
        won = sum(g["result"] == "win" for g in team_games)
        print(f"#{rank} {name} ({won}/{len(team_games)} wins)")
        for comp, n in Counter(" > ".join(g["draft"]) for g in team_games).most_common(3):
            print(f"    {n}x  {comp}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--top", type=int, default=10, help="ladder teams to include")
    parser.add_argument("--groups", type=int, default=6, help="recent ranked match sets per team")
    parser.add_argument("--delay", type=float, default=0.2, help="seconds between requests")
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parent.parent / "meta")
    args = parser.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    snapshots = sorted(args.out.glob("drafts-*.json"))
    previous = json.loads(snapshots[-1].read_text())["games"] if snapshots else None

    games = scrape(args.top, args.groups, args.delay)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M")
    path = args.out / f"drafts-{stamp}.json"
    path.write_text(json.dumps({"scraped_at": stamp, "top": args.top, "games": games}, indent=1))

    summarize(games, previous)
    print(f"\nSaved {path}" + (f" (changes vs {snapshots[-1].name})" if previous else ""))


if __name__ == "__main__":
    main()
