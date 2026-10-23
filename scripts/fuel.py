"""Where a bot's fuel goes: play local games with its fuel log on.

Copies a bot (default bots/v28) to bots/tune-activity with fuel_log = 1 and
resign_round set, plays it with scripts/activity.py's game list, and reads
the "FUEL" lines it prints every 100 rounds: fuel per section of code (each
section charged only for its own work), per champion, plus the turns that
used over 90k of the 100k budget and the times a champion ran out of fuel.

    python scripts/fuel.py
    python scripts/fuel.py --bot v28 --maps 00lanes 01big-world --rounds 400
    python scripts/fuel.py --reuse      # re-read the last games
"""

import argparse
import json
import re
import shutil
import sys
import zipfile
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import activity  # noqa: E402

# Champions share a log, and two records can end up on one line, so match
# each record wherever it is rather than line by line.
FUEL_LINE = re.compile(r"FUEL (\d+) ([a-z_]+) ((?:[a-z_]+=\d+ ?)+)")


def prepare(bot, rounds):
    src, dst = activity.BOTS / bot, activity.BOTS / activity.COPY
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns(".cambc"))
    params = dst / "src" / "params.h"
    text = params.read_text()
    if "fuel_log" not in text:
        sys.exit(f"{bot} has no fuel_log setting (v28 and later)")
    text = re.sub(r"(fuel_log = )\d+;", r"\g<1>1;", text)
    text = re.sub(r"(resign_round = )\d+;", rf"\g<1>{rounds + 5};", text)
    params.write_text(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--bot", default="v28")
    parser.add_argument("--opponents", nargs="+", default=["v19", "v20"])
    parser.add_argument("--maps", nargs="+", default=activity.DEFAULT_MAPS)
    parser.add_argument("--rounds", type=int, default=500)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--reuse", action="store_true")
    args = parser.parse_args()

    out_dir = activity.ROOT / "meta" / "tuning" / "fuel" / args.bot
    if not args.reuse:
        prepare(args.bot, args.rounds)
    games = activity.play(args.opponents, args.maps, out_dir, args.jobs, args.reuse)

    sections = defaultdict(lambda: defaultdict(float))  # champion -> section -> fuel
    turns = defaultdict(int)
    heavy = defaultdict(int)
    exhausted = defaultdict(int)
    played = 0
    for m, opp, side, bundle in games:
        if not bundle.exists():
            continue
        played += 1
        text = zipfile.ZipFile(bundle).read(f"team-{side}.stdout").decode(errors="replace").replace("\x00", "")
        last = {}
        for hit in FUEL_LINE.finditer(text):
            last[hit.group(2)] = {k: int(v) for k, v in (kv.split("=") for kv in hit.group(3).split())}
        for champion, row in last.items():
            turns[champion] += row.pop("turns")
            heavy[champion] += row.pop("heavy")
            for k, v in row.items():
                sections[champion][k] += v
        stats = bundle.with_suffix(".json")
        if stats.exists():
            s = json.loads(stats.read_text(encoding="utf-8"))
            team = "team" + side.upper()
            for e in s["events"]:
                if e["kind"] == "fuelExhausted" and e["owner"].get("team") == team:
                    exhausted[e["owner"]["name"].lower().replace(" ", "_")] += len(e["entries"])

    names = sorted({k for row in sections.values() for k in row}, key=lambda k: -sum(r[k] for r in sections.values()))
    total = sum(sum(r.values()) for r in sections.values())
    all_turns = sum(turns.values())
    print(f"{args.bot}: {played} games to round {args.rounds}; {all_turns} champion turns,"
          f" {total / max(all_turns, 1):,.0f} fuel per turn on average (budget 100,000)\n")
    print(f"{'section':<13}{'share':>7}{'per turn':>10}  " + "".join(f"{c[:12]:>13}" for c in sorted(sections)))
    for k in names:
        s = sum(r[k] for r in sections.values())
        print(f"{k:<13}{100 * s / total:>6.1f}%{s / all_turns:>10,.0f}  "
              + "".join(f"{sections[c][k] / max(turns[c], 1):>13,.0f}" for c in sorted(sections)))
    print(f"\n{'per champion':<13}" + "".join(f"{c[:12]:>13}" for c in sorted(sections)))
    print(f"{'fuel/turn':<13}" + "".join(f"{sum(sections[c].values()) / max(turns[c], 1):>13,.0f}" for c in sorted(sections)))
    print(f"{'turns >90k':<13}" + "".join(f"{100 * heavy[c] / max(turns[c], 1):>12.1f}%" for c in sorted(sections)))
    print(f"{'out of fuel':<13}" + "".join(f"{exhausted[c] / max(played, 1):>13.1f}" for c in sorted(sections)) + "   (per game)")


if __name__ == "__main__":
    main()
