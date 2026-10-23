"""Where our champions' turns go: play local games with the bot's activity log on.

Copies a bot (default bots/v21) to bots/tune-activity with activity_log = 1
and resign_round set, plays it on a few maps against each opponent from both
sides, and reads the "ACT" lines it prints every 100 rounds. Prints, per
100-round window, the share of all champion turns spent on each activity,
and a per-map summary. The copy is gitignored and the bot itself is not
changed; activity_log only adds counting, so the games play as they would.

    python scripts/activity.py                          # v21 vs v19 and v20, 8 maps, to round 500
    python scripts/activity.py --bot v21 --opponents v19 --rounds 300 --maps 00lanes 01hooks
    python scripts/activity.py --reuse                  # re-read the last games without replaying

Results also go to meta/tuning/activity/<bot>/activity.json.

Activities (set in play_turn; bots/v21/src/bot.cpp):
    hit_camp       hitting a monster in reach
    to_camp        walking to our claimed camp group
    waiting        at our claimed group but not engaging (too strong for who's here)
    capture        holding a capture (5 rounds per group)
    to_altar       walking to an altar to bank
    tribute_start / tributing   starting / channelling a tribute
    shop_recall / wait_recall / recalling   starting a recall to shop / while waiting / the channel
    healing        on spawn, waiting to heal
    retreat        badly hurt, heading home
    fight / chase  hitting an enemy in reach / chasing one
    no_camp        nothing worth claiming
    dead           dead (60 rounds)
    channel        other channels or turns where nothing can act
"""

import argparse
import json
import re
import shutil
import subprocess
import sys
import zipfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOTS = ROOT / "bots"
COPY = "tune-activity"  # bots/tune-*/ is gitignored
DEFAULT_MAPS = ["00lost-world", "01hooks", "00packs", "00corners", "01big-world", "00gem-fields", "00lanes", "01starfish"]
ACT_LINE = re.compile(r"^ACT (\d+) (\S+) (.*)$")
GROUPS = {  # for the per-map summary
    "farming": ["hit_camp", "capture"],
    "walking": ["to_camp", "to_altar", "retreat"],
    "waiting": ["waiting", "no_camp", "healing"],
    "home trips": ["shop_recall", "wait_recall", "recalling", "tribute_start", "tributing"],
    "fighting": ["fight", "chase"],
    "dead": ["dead"],
}


def prepare(bot, rounds):
    src, dst = BOTS / bot, BOTS / COPY
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns(".cambc"))
    params = dst / "src" / "params.h"
    text = params.read_text()
    if "activity_log" not in text:
        sys.exit(f"{bot} has no activity_log setting (v21 and later)")
    text = re.sub(r"(activity_log = )\d+;", r"\g<1>1;", text)
    # A few rounds past the last window, so its totals get printed first.
    text = re.sub(r"(resign_round = )\d+;", rf"\g<1>{rounds + 5};", text)
    params.write_text(text)


def play(opponents, maps, out_dir, jobs, reuse=False):
    if not reuse:
        shutil.rmtree(out_dir, ignore_errors=True)
        out_dir.mkdir(parents=True)
    rows, games = [], []
    for m in maps:
        map_path = ROOT / "maps" / f"{m}.map26a"
        if not map_path.exists():
            sys.exit(f"no map {map_path}")
        for opp in opponents:
            for side in ("a", "b"):
                a, b = (COPY, opp) if side == "a" else (opp, COPY)
                bundle = out_dir / f"{m}-{opp}-{side}.repl26a"
                stats = bundle.with_suffix(".json")
                rows.append(f"{(BOTS / a).as_posix()} {(BOTS / b).as_posix()} {map_path.as_posix()} {bundle.as_posix()}"
                            f" --statistics {stats.as_posix()} --json")
                games.append((m, opp, side, bundle))
    if reuse:
        return games
    manifest = out_dir / "manifest.txt"
    manifest.write_text("\n".join(rows) + "\n")
    subprocess.run(["cambc", "run-batch", str(manifest), "--jobs", str(jobs), "--release",
                    "--log-limit", "4000000", "--timeout", "900", "--color", "never"],
                   cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return games


def read_counts(bundle, side):
    """{champion: {round: {activity: cumulative turns}}} from our team's stdout."""
    out = defaultdict(dict)
    with zipfile.ZipFile(bundle) as z:
        # The engine pads the log with NUL bytes between writes.
        text = z.read(f"team-{side}.stdout").decode(errors="replace").replace("\x00", "")
        for line in text.splitlines():
            m = ACT_LINE.match(line.strip())
            if m:
                out[m.group(2)][int(m.group(1))] = {k: int(v) for k, v in (kv.split("=") for kv in m.group(3).split())}
    return out


def at(runs, round_):
    """Value of a run-length timeline at the end of a round (as in tune.py)."""
    r, v = 0, 0.0
    for run in runs:
        if r > round_:
            break
        v = float(run["value"])
        r += run["duration"]
    return v


def farming(stats_path, side, windows):
    """Our team's gold, gems, monster damage, deaths to champions and kills per window."""
    if not stats_path.exists():
        return None
    s = json.loads(stats_path.read_text(encoding="utf-8"))
    team = "team" + side.upper()
    tl = defaultdict(list)
    for t in s["championTimelines"]:
        if t["owner"].get("team") == team:
            tl[t["metric"]].append(t["runs"])
    out = {}
    for w in windows:
        a = w - 100
        row = {k: sum(at(r, w) - at(r, a) for r in tl[m]) for k, m in
               (("gold", "earnedGold"), ("gems", "collectedGems"), ("monster_dmg", "monsterDamageDone"))}
        row["champion_deaths"] = row["kills"] = 0
        for e in s["events"]:
            for x in e["entries"] if e["kind"] in ("death", "kill") else []:
                if a < x["timestamp"]["round"] <= w and e["owner"].get("team") == team:
                    if e["kind"] == "kill":
                        row["kills"] += 1
                    elif x["context"] == "champion":
                        row["champion_deaths"] += 1
        out[w] = row
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--bot", default="v21")
    parser.add_argument("--opponents", nargs="+", default=["v19", "v20"])
    parser.add_argument("--maps", nargs="+", default=DEFAULT_MAPS)
    parser.add_argument("--rounds", type=int, default=500, help="our bot resigns here")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--reuse", action="store_true", help="re-read the last run's games instead of playing")
    args = parser.parse_args()

    out_dir = ROOT / "meta" / "tuning" / "activity" / args.bot
    if not args.reuse:
        prepare(args.bot, args.rounds)
    games = play(args.opponents, args.maps, out_dir, args.jobs, args.reuse)

    windows = list(range(100, args.rounds + 1, 100))
    total = defaultdict(lambda: defaultdict(int))   # window -> activity -> turns
    per_map = defaultdict(lambda: defaultdict(int))  # map -> activity -> turns
    names, played = None, 0
    farm = defaultdict(lambda: defaultdict(float))  # window -> metric -> total
    for m, opp, side, bundle in games:
        if not bundle.exists():
            print(f"missing {bundle.name} (game failed)")
            continue
        played += 1
        for w, row in (farming(bundle.with_suffix(".json"), side, windows) or {}).items():
            for k, v in row.items():
                farm[w][k] += v
        for champion, snaps in read_counts(bundle, side).items():
            prev = {}
            for w in windows:
                # First snapshot at or after the window's end (a turn can be skipped).
                at = min((r for r in snaps if r >= w), default=None)
                if at is None or at > w + 5:
                    break
                cur = snaps[at]
                names = names or list(cur)
                for k, v in cur.items():
                    total[w][k] += v - prev.get(k, 0)
                    per_map[m][k] += v - prev.get(k, 0)
                prev = cur
    if not names:
        sys.exit("no ACT lines found")
    windows = [w for w in windows if sum(total[w].values())]

    print(f"{args.bot}: {played} games vs {', '.join(args.opponents)} on {len(args.maps)} maps; % of champion turns")
    header = f"{'activity':<15}" + "".join(f"{f'{w - 100}-{w}':>10}" for w in windows) + f"{'all':>10}"
    print(header)
    all_turns = {k: sum(total[w][k] for w in windows) for k in names}
    grand = sum(all_turns.values())
    for k in sorted(names, key=lambda k: -all_turns[k]):
        cells = "".join(f"{100 * total[w][k] / max(sum(total[w].values()), 1):>9.1f}%" for w in windows)
        print(f"{k:<15}{cells}{100 * all_turns[k] / max(grand, 1):>9.1f}%")

    if farm:
        print(f"\nper game, our team{'':<4}" + "".join(f"{f'{w - 100}-{w}':>10}" for w in windows))
        for k in ("gold", "gems", "monster_dmg", "champion_deaths", "kills"):
            print(f"{k:<22}" + "".join(f"{farm[w][k] / max(played, 1):>10.1f}" for w in windows))

    print(f"\n{'map':<16}" + "".join(f"{g:>12}" for g in GROUPS))
    for m in args.maps:
        turns = sum(per_map[m].values())
        if turns:
            print(f"{m:<16}" + "".join(f"{100 * sum(per_map[m][k] for k in ks) / turns:>11.1f}%" for ks in GROUPS.values()))

    result = {"bot": args.bot, "opponents": args.opponents, "maps": args.maps, "rounds": args.rounds, "games": played,
              "by_window": {f"{w - 100}-{w}": dict(total[w]) for w in windows},
              "by_map": {m: dict(per_map[m]) for m in args.maps},
              "farming_per_game": {f"{w - 100}-{w}": {k: v / max(played, 1) for k, v in farm[w].items()} for w in windows}}
    (out_dir / "activity.json").write_text(json.dumps(result, indent=1))
    print(f"\n-> {out_dir / 'activity.json'}")


if __name__ == "__main__":
    main()
