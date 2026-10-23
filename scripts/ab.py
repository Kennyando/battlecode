"""Compare bot versions' farming over many seeded local games (A/B test).

Each bot is copied to bots/tune-ab-<bot>-s<seed> with game_seed set (a tiny
camp-score tie-break, so every seed plays different games) and resign_round
set, and plays every map against each opponent from both sides. Prints, per
bot, our team's per-game means to the resign round, with a standard error:
gold and gems collected, gems banked, deaths, kills and monster damage.

    python scripts/ab.py --bots v28 v29                       # 4 seeds, 8 maps, vs v22 and v27, to round 500
    python scripts/ab.py --bots v28 v29 --seeds 8 --rounds 300
    python scripts/ab.py --bots v28 v29 --reuse               # re-read the last games

Games and statistics go to meta/tuning/ab/ (gitignored).
"""

import argparse
import json
import re
import shutil
import statistics as st
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOTS = ROOT / "bots"
OUT = ROOT / "meta" / "tuning" / "ab"
DEFAULT_MAPS = ["00lost-world", "01hooks", "00packs", "00corners", "01big-world", "00gem-fields", "00lanes", "01starfish"]
METRICS = {"gold": "earnedGold", "gems": "collectedGems", "banked": "submittedGems",
           "deaths": "deaths", "kills": "kills", "monster_dmg": "monsterDamageDone"}


def prepare(bot, seed, rounds):
    dst = BOTS / f"tune-ab-{bot}-s{seed}"  # bots/tune-*/ is gitignored
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(BOTS / bot, dst, ignore=shutil.ignore_patterns(".cambc"))
    params = dst / "src" / "params.h"
    text = params.read_text()
    text = re.sub(r"(game_seed = )\d+;", rf"\g<1>{seed};", text)
    text = re.sub(r"(resign_round = )\d+;", rf"\g<1>{rounds};", text)
    params.write_text(text)
    return dst.name


def at(runs, round_):
    """Value of a run-length timeline at the end of a round (as in tune.py)."""
    r, v = 0, 0.0
    for run in runs:
        if r > round_:
            break
        v = float(run["value"])
        r += run["duration"]
    return v


def team_totals(stats_path, side, rounds):
    s = json.loads(stats_path.read_text(encoding="utf-8"))
    team = "team" + side.upper()
    out = defaultdict(float)
    for t in s["championTimelines"]:
        if t["owner"].get("team") == team:
            for name, metric in METRICS.items():
                if t["metric"] == metric:
                    out[name] += at(t["runs"], rounds)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--bots", nargs="+", required=True)
    parser.add_argument("--opponents", nargs="+", default=["v22", "v27"])
    parser.add_argument("--maps", nargs="+", default=DEFAULT_MAPS)
    parser.add_argument("--seeds", type=int, default=4)
    parser.add_argument("--first-seed", type=int, default=1)
    parser.add_argument("--rounds", type=int, default=500, help="our bot resigns here")
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--reuse", action="store_true", help="re-read the last run's games instead of playing")
    args = parser.parse_args()

    games, rows = [], []
    if not args.reuse:
        shutil.rmtree(OUT, ignore_errors=True)
        OUT.mkdir(parents=True)
    for bot in args.bots:
        for seed in range(args.first_seed, args.first_seed + args.seeds):
            copy = f"tune-ab-{bot}-s{seed}" if args.reuse else prepare(bot, seed, args.rounds + 5)
            for m in args.maps:
                for opp in args.opponents:
                    for side in ("a", "b"):
                        a, b = (copy, opp) if side == "a" else (opp, copy)
                        stats = OUT / f"{bot}-s{seed}-{m}-{opp}-{side}.json"
                        rows.append(f"{(BOTS / a).as_posix()} {(BOTS / b).as_posix()} "
                                    f"{(ROOT / 'maps' / f'{m}.map26a').as_posix()} {stats.with_suffix('.repl26a').as_posix()}"
                                    f" --statistics {stats.as_posix()} --json")
                        games.append((bot, side, stats))
    if not args.reuse:
        manifest = OUT / "manifest.txt"
        manifest.write_text("\n".join(rows) + "\n")
        subprocess.run(["cambc", "run-batch", str(manifest), "--jobs", str(args.jobs), "--release",
                        "--timeout", "900", "--color", "never"],
                       cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    results = defaultdict(lambda: defaultdict(list))
    by_game = defaultdict(dict)  # game key (seed, map, opponent, side) -> bot -> totals
    missing = 0
    for bot, side, stats in games:
        if not stats.exists():
            missing += 1
            continue
        totals = team_totals(stats, side, args.rounds)
        by_game[stats.name[len(bot) + 1:]][bot] = totals
        for name, value in totals.items():
            results[bot][name].append(value)
    print(f"per game to round {args.rounds}, our team: mean +- standard error"
          + (f" ({missing} games missing)" if missing else ""))
    print(f"{'bot':12} {'games':>5}" + "".join(f"{name:>18}" for name in METRICS))
    for bot in args.bots:
        r = results[bot]
        n = len(r["gold"])
        cells = "".join(f"{st.mean(r[name]):10.1f} +-{st.stdev(r[name]) / n ** 0.5:5.1f}" for name in METRICS)
        print(f"{bot:12} {n:>5}{cells}")

    # The same seed, map, opponent and side make a pair: differences within a
    # pair leave out most of the map-to-map spread.
    base = args.bots[0]
    print(f"\npaired against {base}: mean difference per game +- standard error")
    for bot in args.bots[1:]:
        pairs = [g for g in by_game.values() if base in g and bot in g]
        cells = ""
        for name in METRICS:
            diffs = [g[bot][name] - g[base][name] for g in pairs]
            cells += f"{st.mean(diffs):10.1f} +-{st.stdev(diffs) / len(diffs) ** 0.5:5.1f}"
        print(f"{bot:12} {len(pairs):>5}{cells}")


if __name__ == "__main__":
    main()
