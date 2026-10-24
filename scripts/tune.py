"""Tune a bot's numbers (bots/<--bot>/src/params.h, default v28) by playing local games.

Each generation the optimiser (separable CMA-ES, no dependencies) proposes a
batch of candidate settings. Every candidate, plus the unchanged defaults as
a baseline, plays the same set of games: a few maps from the pool against
--opponents (default v22 and v27; zz-idle can be added). Candidates resign at
--resign-round, because the opening decides games (HANDOVER.md) and a short
game is ~4x faster.

--params picks which numbers move (the rest keep the bot's values):
    farming   camp choice, banking, wards and the enemy-avoidance numbers
              that steer camp and altar choice (16; the default)
    all       every number in SPACE (30; v22 was tuned this way on v21)
Fewer numbers means fewer candidates a generation, so more games each.

A candidate's score is its farming relative to the baseline on the same
games: gold earned and gems collected by rounds 100, 200 and 400, and gems
banked by the end, minus a penalty for deaths that's as heavy as gold and
gems together. 0 means "as good as the defaults"; +0.6 means about 10%
better farming across the board, and -0.6 about 20% more deaths.

Run it from your own terminal; it saves after every generation, so rerunning
the same command resumes where it stopped:

    python scripts/tune.py                      # 8 hours, run name "run1"
    python scripts/tune.py --hours 2 --name quick
    python scripts/tune.py --bot v28 --params all --opponents zz-idle v22 v27

Then make a bot of the result and check it against the bot it came from
over many seeded games (a generation's score is too noisy to trust alone):

    python scripts/tune.py --export v30 --name run1            # bots/v30 = v28 + mean_params.h
    python scripts/tune.py --export v30 --name run1 --pick best
    python scripts/ab.py --bots v28 v30 --seeds 6

(--validate meta/tuning/run1/mean_params.h still plays one seed of full
games on every map against the defaults.)

Output, in meta/tuning/<name>/:
    log.csv            every candidate: generation, score, metrics, settings
    best_params.h      highest-scoring candidate so far
    mean_params.h      the optimiser's current centre (usually the safer pick)
    state.json         optimiser state, for resuming
"""

import argparse
import csv
import json
import math
import os
import random
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOTS = ROOT / "bots"
# Set from --bot, --params and --opponents in main().
TEMPLATE = BOTS / "v28"
PARAMS_FILE = Path("src") / "params.h"

# name: (kind, low, high). Defaults come from the template's params.h.
SPACE = {
    "bank_threshold":    ("int",   15,   120),
    "hurt_health":       ("float", 0.3,  0.9),
    "retreat_health":    ("float", 0.15, 0.6),
    "spawn_heal_health": ("float", 0.5,  1.0),
    "assumed_dps":       ("float", 35,   150),
    "assumed_tank":      ("float", 600,  2200),
    "safety":            ("float", 0.4,  1.5),
    "focus_weight":      ("float", 0.1,  0.6),
    "max_claimants":     ("int",   2,    5),
    "near_walk":         ("int",   3,    10),
    "gold_detour":       ("int",   0,    15),
    "distance_weight":   ("int",   2,    20),
    "claim_bonus":       ("int",   0,    200),  # v28 has 88: 100 left it little room up
    "give_up_turns":     ("int",   8,    60),
    "give_up_cooldown":  ("int",   10,   150),  # run3 ended at 99
    "threat_radius":     ("int",   2,    6),
    "hunt_radius":       ("int",   0,    12),
    "shop_gold":         ("int",   90,   450),
    "gold_weight":       ("float", 0.0,  0.5),
    "effort_weight":     ("float", 0.0,  30),
    "gem_weight":        ("float", 1.0,  10),
    "first_shop_min":    ("int",   30,   150),
    "cautious_rounds":   ("int",   0,    400),
    "contest_radius":    ("int",   0,    10),
    "capture_stay":      ("int",   1,    5),
    "ward_mode":         ("int",   0,    2),
    "ward_interval":     ("int",   4,    40),
    "danger_radius":     ("int",   2,    12),
    "danger_memory":     ("int",   0,    60),
    "danger_penalty":    ("int",   0,    300),
}
# Camp choice, banking, wards, and the enemy-avoidance numbers that steer camp
# and altar choice (there are no path-cost numbers). Fight, retreat, health,
# fight-model and shopping numbers keep the bot's values: local games against
# our own bots can't judge fights (1600-findings.md, "Why our champions die").
FARMING = ["max_claimants", "near_walk", "gold_detour", "distance_weight", "claim_bonus", "give_up_turns",
           "give_up_cooldown", "gold_weight", "effort_weight", "gem_weight", "capture_stay",
           "bank_threshold", "ward_interval", "danger_radius", "danger_memory", "danger_penalty"]
PRESETS = {"farming": FARMING, "all": list(SPACE)}
NAMES = FARMING

# Score weights: metric -> weight. Each metric is divided by the baseline's.
# Gem-first since v20: gold weighed 2.0 against gems' 2.0, and run2 learned to
# farm gold; in v19's unranked games half our clears were gold-only and a 20%+
# gold lead often came with no gem lead. gems100 and a heavier gold100 since
# v21: v20 got bigger gem captures but started slowly (gold by round 100 120
# against v19's 240 on the server), which these weights would have missed.
# run3 (v28, these old weights, deaths 0.5 per death relative to all games,
# zz-idle in a fifth of the games) moved the centre +0.23, but in 192 ab.py
# games against v28 it was gems +3% (within noise), gold -8%, deaths +20%:
# a 20% rise in deaths cost only ~0.1, gold after round 300 never counted,
# and the idle games rewarded risky farming. Now gold and gems weigh 2.0
# and 3.0 to round 400 (resign_round), and deaths are a ratio to the
# baseline's like the rest, weighing 3.0: a death is 60 rounds of a
# champion (~19% of our turns go to being dead) and hands the killer the
# bag and 50 gold.
WEIGHTS = {"gold100": 0.5, "gold200": 0.5, "gold400": 1.0,
           "gems100": 0.5, "gems200": 1.0, "gems400": 1.5, "banked": 1.0}
DEATH_PENALTY = 3.0
OPPONENTS = ["v22", "v27"]
METRICS = list(WEIGHTS) + ["deaths"]  # log.csv columns

PARAM_LINE = re.compile(r"(inline constexpr [\w:]+ (\w+) = )([-\d.]+)(f?)(;)")


# ---------------------------------------------------------------- params.h

def read_defaults():
    text = (TEMPLATE / PARAMS_FILE).read_text()
    found = {m.group(2): float(m.group(3)) for m in PARAM_LINE.finditer(text)}
    missing = [n for n in NAMES if n not in found]
    if missing:
        sys.exit(f"params.h is missing {missing}")
    return text, {n: found[n] for n in NAMES}


def render(template_text, values, resign_round, game_seed=0):
    def sub(m):
        name = m.group(2)
        if name == "resign_round":
            return f"{m.group(1)}{resign_round}{m.group(5)}"
        if name == "game_seed":
            return f"{m.group(1)}{game_seed}{m.group(5)}"
        if name not in values:
            return m.group(0)
        kind = SPACE[name][0]
        value = values[name]
        literal = str(int(round(value))) if kind == "int" else f"{value:.4f}f"
        return f"{m.group(1)}{literal}{m.group(5)}"
    return PARAM_LINE.sub(sub, template_text)


def to_unit(values):
    return [(values[n] - SPACE[n][1]) / (SPACE[n][2] - SPACE[n][1]) for n in NAMES]


def from_unit(x):
    out = {}
    for n, u in zip(NAMES, x):
        kind, lo, hi = SPACE[n]
        v = lo + min(max(u, 0.0), 1.0) * (hi - lo)
        out[n] = int(round(v)) if kind == "int" else round(v, 4)
    return out


# ---------------------------------------------------------------- sep-CMA-ES

class SepCMA:
    """Separable CMA-ES (diagonal covariance), maximising. Ros & Hansen 2008."""

    def __init__(self, mean, sigma, state=None):
        n = self.n = len(mean)
        self.lam = 4 + int(3 * math.log(n))
        self.mu = self.lam // 2
        w = [math.log(self.mu + 0.5) - math.log(i + 1) for i in range(self.mu)]
        self.w = [x / sum(w) for x in w]
        self.mueff = 1 / sum(x * x for x in self.w)
        self.cc = 4 / (n + 4)
        self.cs = (self.mueff + 2) / (n + self.mueff + 5)
        c1 = 2 / ((n + 1.3) ** 2 + self.mueff)
        cmu = min(1 - c1, 2 * (self.mueff - 2 + 1 / self.mueff) / ((n + 2) ** 2 + self.mueff))
        self.c1 = c1 * (n + 2) / 3
        self.cmu = min(1 - self.c1, cmu * (n + 2) / 3)
        self.damps = 1 + 2 * max(0, math.sqrt((self.mueff - 1) / (n + 1)) - 1) + self.cs
        self.chin = math.sqrt(n) * (1 - 1 / (4 * n) + 1 / (21 * n * n))
        s = state or {}
        self.mean = s.get("mean", list(mean))
        self.sigma = s.get("sigma", sigma)
        self.diag = s.get("diag", [1.0] * n)
        self.pc = s.get("pc", [0.0] * n)
        self.ps = s.get("ps", [0.0] * n)
        self.gen = s.get("gen", 0)

    def state(self):
        return {"mean": self.mean, "sigma": self.sigma, "diag": self.diag,
                "pc": self.pc, "ps": self.ps, "gen": self.gen}

    def ask(self, rng):
        out = []
        for _ in range(self.lam):
            x = [m + self.sigma * math.sqrt(d) * rng.gauss(0, 1) for m, d in zip(self.mean, self.diag)]
            out.append([min(max(v, 0.0), 1.0) for v in x])  # stay inside the bounds
        return out

    def tell(self, xs, scores):
        n = self.n
        order = sorted(range(len(xs)), key=lambda i: -scores[i])[: self.mu]
        old = self.mean
        ys = [[(xs[i][k] - old[k]) / self.sigma for k in range(n)] for i in order]
        yw = [sum(self.w[j] * ys[j][k] for j in range(self.mu)) for k in range(n)]
        self.mean = [old[k] + self.sigma * yw[k] for k in range(n)]
        a = math.sqrt(self.cs * (2 - self.cs) * self.mueff)
        self.ps = [(1 - self.cs) * self.ps[k] + a * yw[k] / math.sqrt(self.diag[k]) for k in range(n)]
        norm_ps = math.sqrt(sum(v * v for v in self.ps))
        hsig = norm_ps / math.sqrt(1 - (1 - self.cs) ** (2 * (self.gen + 1))) / self.chin < 1.4 + 2 / (n + 1)
        b = math.sqrt(self.cc * (2 - self.cc) * self.mueff)
        self.pc = [(1 - self.cc) * self.pc[k] + (b * yw[k] if hsig else 0.0) for k in range(n)]
        for k in range(n):
            rank_mu = sum(self.w[j] * ys[j][k] ** 2 for j in range(self.mu))
            rank_one = self.pc[k] ** 2 + (0 if hsig else self.cc * (2 - self.cc) * self.diag[k])
            self.diag[k] = (1 - self.c1 - self.cmu) * self.diag[k] + self.c1 * rank_one + self.cmu * rank_mu
        self.sigma *= math.exp((self.cs / self.damps) * (norm_ps / self.chin - 1))
        self.sigma = min(max(self.sigma, 1e-3), 0.5)
        self.gen += 1


# ---------------------------------------------------------------- games

def at(runs, round_):
    """Value of a run-length timeline at the end of a round."""
    r, v = 0, 0.0
    for run in runs:
        if r > round_:
            break
        v = float(run["value"])
        r += run["duration"]
    return v


def metrics(stats_path, team):
    s = json.loads(Path(stats_path).read_text())
    tl = {}
    for t in s["championTimelines"]:
        if t["owner"].get("team") == team:
            tl.setdefault(t["metric"], []).append(t["runs"])
    total = lambda metric, r: sum(at(runs, r) for runs in tl.get(metric, []))
    end = s["match"]["roundsCompleted"]
    return {"gold100": total("earnedGold", 100), "gold200": total("earnedGold", 200),
            "gold400": total("earnedGold", 400),
            "gems100": total("collectedGems", 100), "gems200": total("collectedGems", 200),
            "gems400": total("collectedGems", 400), "banked": total("submittedGems", end),
            "deaths": total("deaths", end), "won": s["match"]["outcome"] == team}


def build(bot_dir):
    result = subprocess.run(["cambc", "build", str(bot_dir), "--release"], cwd=ROOT,
                            capture_output=True, text=True)
    return result.returncode == 0, (result.stderr or result.stdout)[-2000:]


def prepare_bot(name, template_text, values, resign_round, game_seed=0):
    path = BOTS / name
    # Copy the template's source every time. Copying only when the folder was
    # missing kept v13's code in bots/tune-* through run2-run4, with only
    # params.h rewritten, so those runs tuned v13 rather than v17 or v20.
    shutil.rmtree(path / "src", ignore_errors=True)
    shutil.copytree(TEMPLATE, path, ignore=shutil.ignore_patterns(".cambc"), dirs_exist_ok=True)
    (path / PARAMS_FILE).write_text(render(template_text, values, resign_round, game_seed))
    return path


def play(bot_names, maps, games_dir, jobs, timeout):
    """Every bot plays every map against every opponent (both sides vs real bots).
    Returns {bot: [metric dicts]} in a fixed game order, None for a failed game."""
    games_dir.mkdir(parents=True, exist_ok=True)
    rows, keys = [], []
    for bot in bot_names:
        for m in maps:
            for opp in OPPONENTS:
                for side in ("a", "b") if opp != "zz-idle" else ("a",):
                    tag = f"{bot}-{m.stem}-{opp}-{side}"
                    a, b = (bot, opp) if side == "a" else (opp, bot)
                    stats = (games_dir / f"{tag}.json").as_posix()
                    rows.append(f"{(BOTS / a).as_posix()} {(BOTS / b).as_posix()} {m.as_posix()} "
                                f"{(games_dir / f'{tag}.repl26a').as_posix()} --statistics {stats} --json")
                    keys.append((bot, stats, "teamA" if side == "a" else "teamB"))
    manifest = games_dir / "manifest.txt"
    manifest.write_text("\n".join(rows) + "\n")
    subprocess.run(["cambc", "run-batch", str(manifest), "--jobs", str(jobs), "--release", "--json",
                    "--log-limit", "0", "--timeout", str(timeout), "--color", "never"],
                   cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out = {bot: [] for bot in bot_names}
    for bot, stats, team in keys:
        try:
            out[bot].append(metrics(stats, team))
        except (OSError, ValueError, KeyError):
            out[bot].append(None)
    shutil.rmtree(games_dir, ignore_errors=True)  # replays and statistics are large
    return out


def score(games, baseline):
    """Relative to the baseline on the games both finished; 0 = as good as the defaults."""
    pairs = [(g, b) for g, b in zip(games, baseline) if g and b]
    if not pairs:
        return float("-inf"), {}
    sums = {k: sum(g[k] for g, _ in pairs) for k in METRICS}
    base = {k: sum(b[k] for _, b in pairs) for k in METRICS}
    value = sum(w * (sums[k] / max(base[k], 1.0) - 1) for k, w in WEIGHTS.items())
    value -= DEATH_PENALTY * (sums["deaths"] / max(base["deaths"], 1.0) - 1)
    per_game = {k: round(v / len(pairs), 1) for k, v in sums.items()}
    return value, per_game


# ---------------------------------------------------------------- main loop

def map_pool():
    maps = sorted(ROOT.glob("maps/0[01]*.map26a"))
    if not maps:
        sys.exit("No maps in maps/ (expected the 00*/01* pool); run scripts/pull_maps.py")
    return maps


def tune(args):
    run_dir = ROOT / "meta" / "tuning" / args.name
    run_dir.mkdir(parents=True, exist_ok=True)
    state_path = run_dir / "state.json"
    template_text, defaults = read_defaults()
    saved = json.loads(state_path.read_text()) if state_path.exists() else {}
    # A new run takes any seed; only a resumed run must keep its own.
    if saved and saved.get("seed", 0) != args.seed:
        sys.exit(f"{run_dir} was started with --seed {saved.get('seed', 0)}; resume it with that seed")
    # ... and its own bot, numbers and opponents (runs before these options
    # existed tuned all numbers of v21 against zz-idle, v19 and v20).
    setup = {"bot": args.bot, "params": args.params, "opponents": OPPONENTS, "score": 2}
    if saved and saved.get("setup", setup) != setup:
        sys.exit(f"{run_dir} was started with {saved['setup']}; resume it with those options")
    cma = SepCMA(to_unit(defaults), args.sigma, saved.get("cma"))
    best = saved.get("best", {"score": 0.0, "values": defaults, "gen": -1})
    pool = map_pool()
    log_path = run_dir / "log.csv"
    if not log_path.exists():
        with log_path.open("w", newline="") as f:
            csv.writer(f).writerow(["gen", "candidate", "score"] + METRICS + ["games"] + NAMES)

    deadline = time.time() + args.hours * 3600
    print(f"Tuning {len(NAMES)} numbers, {cma.lam} candidates a generation, "
          f"{args.maps} maps x {len(OPPONENTS)} opponents, {args.jobs} games at once -> {run_dir}")
    while time.time() < deadline and (not args.generations or cma.gen < args.generations):
        started = time.time()
        # Everything random comes from --seed, so two people tuning the same
        # bot with different seeds try different candidates on different games.
        # Seed 0 is what runs used before the option existed.
        rng = random.Random(1000 + cma.gen if args.seed == 0 else f"{args.seed}-{cma.gen}")
        offset = args.seed * 7  # 7 and the 40-map pool share no factor, so each seed starts elsewhere
        maps = [pool[(cma.gen * args.maps + i + offset) % len(pool)] for i in range(args.maps)]  # rotate through the pool
        game_seed = cma.gen + 1 + args.seed * 100_000
        xs = cma.ask(rng)
        candidates = {f"tune-c{i:02d}": from_unit(x) for i, x in enumerate(xs)}
        bots = {"tune-base": defaults, **candidates}
        # Games are deterministic: the same bots on a map replay the same game.
        # A new seed each generation (shared by the baseline and every
        # candidate) gives different games, so the search can't overfit one set.
        for name, values in bots.items():
            prepare_bot(name, template_text, values, args.resign_round, game_seed=game_seed)
        with ThreadPoolExecutor(args.jobs) as pool_exec:
            built = dict(zip(bots, pool_exec.map(lambda n: build(BOTS / n), bots)))
        if not built["tune-base"][0]:
            sys.exit("The baseline failed to build:\n" + built["tune-base"][1])
        playable = [n for n in bots if built[n][0]]
        results = play(playable, maps, run_dir / "games", args.jobs, args.timeout)

        scores = []
        with log_path.open("a", newline="") as f:
            writer = csv.writer(f)
            for i, name in enumerate(candidates):
                if name in results:
                    s, m = score(results[name], results["tune-base"])
                else:
                    s, m = float("-inf"), {}
                scores.append(s if math.isfinite(s) else -10.0)
                writer.writerow([cma.gen, name, round(s, 4)] + [m.get(k, "") for k in
                                METRICS]
                                + [sum(1 for g in results.get(name, []) if g)]
                                + [candidates[name][n] for n in NAMES])
                if math.isfinite(s) and s > best["score"]:
                    best = {"score": s, "values": candidates[name], "gen": cma.gen}
        cma.tell(xs, scores)

        (run_dir / "best_params.h").write_text(render(template_text, best["values"], 0))
        (run_dir / "mean_params.h").write_text(render(template_text, from_unit(cma.mean), 0))
        state_path.write_text(json.dumps({"cma": cma.state(), "best": best, "seed": args.seed, "setup": setup},
                                         indent=1))
        base_games = sum(1 for g in results["tune-base"] if g)
        print(f"gen {cma.gen:>3}  {time.time() - started:5.0f}s  maps {', '.join(m.stem for m in maps)}  "
              f"top {max(scores):+.3f}  median {sorted(scores)[len(scores) // 2]:+.3f}  "
              f"best so far {best['score']:+.3f} (gen {best['gen']})  sigma {cma.sigma:.3f}  "
              f"baseline games {base_games}", flush=True)
    print(f"Done. Settings: {run_dir / 'mean_params.h'} (centre) and {run_dir / 'best_params.h'} (best)")


def validate(args):
    """Full-length games on every map: a params file against the template's defaults."""
    template_text, defaults = read_defaults()
    text = Path(args.validate).read_text()
    values = {m.group(2): float(m.group(3)) for m in PARAM_LINE.finditer(text) if m.group(2) in SPACE}
    for name, vals in (("tune-validate", values), ("tune-base", defaults)):
        prepare_bot(name, template_text, vals, 0)
        ok, log = build(BOTS / name)
        if not ok:
            sys.exit(f"{name} failed to build:\n{log}")
    run_dir = ROOT / "meta" / "tuning" / "validate"
    results = play(["tune-validate", "tune-base"], map_pool(), run_dir / "games", args.jobs, args.timeout * 5)
    s, m = score(results["tune-validate"], results["tune-base"])
    _, b = score(results["tune-base"], results["tune-base"])
    print(f"score vs defaults {s:+.3f} (full games, so banked gems dominate)")
    for name, per_game in (("candidate", m), ("defaults ", b)):
        games = [g for g in results[f"tune-{'validate' if name == 'candidate' else 'base'}"] if g]
        wins = sum(g["won"] for g in games)
        print(f"{name}  won {wins}/{len(games)}  per game {per_game}")


def export(args):
    """Make bots/<export> from a run: its template bot with the run's settings."""
    run_dir = ROOT / "meta" / "tuning" / args.name
    params = run_dir / f"{args.pick}_params.h"
    if not params.exists():
        sys.exit(f"no {params}; run the tuner with --name {args.name} first")
    state = json.loads((run_dir / "state.json").read_text())
    bot = state.get("setup", {}).get("bot", "v21")
    dst = BOTS / args.export
    if dst.exists():
        sys.exit(f"{dst} already exists")
    shutil.copytree(BOTS / bot, dst, ignore=shutil.ignore_patterns(".cambc", "build"))
    text = params.read_text()
    note = (f"// {args.export} is {bot} with the {args.pick} settings of tuning run {args.name}\n"
            f"// (meta/tuning/{args.name}/{params.name}, generation {state['cma']['gen']}).\n")
    text = text.replace("#pragma once\n", "#pragma once\n" + note, 1)
    (dst / PARAMS_FILE).write_text(text)
    print(f"{dst}: {bot} + {params}. Check it: python scripts/ab.py --bots {bot} {args.export} --seeds 6")


def main():
    global TEMPLATE, NAMES, OPPONENTS
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--name", default="run1", help="run directory under meta/tuning/ (resumes if it exists)")
    parser.add_argument("--hours", type=float, default=8.0, help="stop after this long")
    parser.add_argument("--generations", type=int, default=0, help="stop after this many generations (0 = no limit)")
    parser.add_argument("--maps", type=int, default=6, help="maps per generation (rotates through the pool)")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2), help="games at once")
    parser.add_argument("--resign-round", type=int, default=400, help="candidates resign here to keep games short")
    parser.add_argument("--sigma", type=float, default=0.2, help="initial step size, as a fraction of each range")
    parser.add_argument("--seed", type=int, default=0,
                        help="picks the candidates, maps and games; use a different one per person (0 = the original run)")
    parser.add_argument("--timeout", type=int, default=300, help="seconds per game before it counts as failed")
    parser.add_argument("--validate", help="play full games on every map with this params.h against the defaults")
    parser.add_argument("--bot", default="v28", help="bot whose params.h is tuned (bots/<bot>)")
    parser.add_argument("--params", choices=list(PRESETS), default="farming", help="which numbers move")
    parser.add_argument("--opponents", nargs="+", default=OPPONENTS, help="bots each candidate plays")
    parser.add_argument("--export", metavar="BOT", help="make bots/BOT from run --name's settings and stop")
    parser.add_argument("--pick", choices=["mean", "best"], default="mean",
                        help="with --export: the optimiser's centre (safer) or the best-scoring candidate")
    args = parser.parse_args()
    TEMPLATE, NAMES, OPPONENTS = BOTS / args.bot, PRESETS[args.params], args.opponents
    for bot in [args.bot] + OPPONENTS:
        if not (BOTS / bot).is_dir():
            sys.exit(f"no bots/{bot}")
    if args.export:
        export(args)
    elif args.validate:
        validate(args)
    else:
        tune(args)


if __name__ == "__main__":
    main()
