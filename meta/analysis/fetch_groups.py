"""Fetch the games of a batch of unranked groups from the public API.

    python meta/analysis/fetch_groups.py meta/analysis/1600-groups.tsv meta/analysis/1600-unranked.json

The groups file is band, group id, opponent id, opponent rating (tab-separated).
Writes one row per game in the same shape as v19-unranked.json, plus
opp_rating, and prints how many groups are still running.
"""
import json
import sys
import urllib.request

BASE = "https://2026a.battlecode.co.uk/api/v1"
US = "0e2abba9-e657-4025-a4e6-a1eed7c5dea0"


def get(path):
    request = urllib.request.Request(BASE + path, headers={"User-Agent": "group-fetch-script"})
    with urllib.request.urlopen(request, timeout=60) as response:
        return json.load(response)


def main():
    groups_path, out_path = sys.argv[1], sys.argv[2]
    rows, running = [], 0
    for line in open(groups_path, encoding="utf-8"):
        band, group_id, opp_id, rating = line.rstrip("\n").split("\t")
        data = get(f"/match-groups/{group_id}")
        if data["group"]["status"] != "finished":
            running += 1
        for m in data["matches"]:
            if m["status"] != "finished":
                continue
            us = next(s for s in m["sides"] if s["teamId"] == US)
            them = next(s for s in m["sides"] if s["teamId"] != US)
            rows.append({"band": band, "group_id": group_id, "opp_id": opp_id, "opp_rating": int(rating),
                         "match_id": m["id"], "map": m["map"], "result": us["result"], "score": us["score"],
                         "opp_score": them["score"], "side": us["side"], "rounds": m["rounds"],
                         "end_reason": m["endReason"], "opponent": them["teamName"],
                         "draft": us["draft"], "bot_error": us["botError"]})
    json.dump(rows, open(out_path, "w", encoding="utf-8"), indent=1)
    print(f"{len(rows)} finished games, {running} groups still running -> {out_path}")


if __name__ == "__main__":
    main()
