"""Us vs the top teams: same per-side numbers from match summaries, side by side.

    python meta/analysis/compare.py meta/drafts-<stamp>.json meta/analysis/our-recent.json

Only games on the new engine (1.x) count. For each group (top teams, us in wins,
us in losses) it reports the medians of farming pace, banking, deaths and items.
"""
import json, os, sys, statistics as st
from collections import Counter, defaultdict

ROOT = os.path.join(os.path.dirname(__file__), '..', '..')
CHECKPOINTS = (100, 200, 300, 500, 1000)


def at(runs, round_):
    """Value of a run-length timeline at the end of a round."""
    r, v = 0, 0.0
    for run in runs:
        if r > round_:
            break
        v = float(run['value'])
        r += run['duration']
    return v


def side(s, team):
    m = {'rounds': s['match']['roundsCompleted'], 'won': s['match']['outcome'] == team}
    tl = defaultdict(list)
    for t in s['championTimelines']:
        if t['owner'].get('team') == team:
            tl[t['metric']].append(t['runs'])
    for metric, key in (('earnedGold', 'gold'), ('collectedGems', 'collected'), ('submittedGems', 'banked'),
                        ('deaths', 'deaths'), ('kills', 'kills'), ('monsterDamageDone', 'campdmg')):
        for r in CHECKPOINTS:
            m[f'{key}@{r}'] = sum(at(runs, r) for runs in tl[metric]) if r <= m['rounds'] else None
    for c in s['champions']:
        if c['team'] == team:
            for k in ('submittedGems', 'collectedGems', 'kills', 'deaths', 'earnedGold', 'monsterDamageDone'):
                m[k] = m.get(k, 0) + float(c['metrics'][k])
    clears, tributes, lost, locks, wards = [], [], 0, 0, 0
    items = Counter()
    for e in s['events']:
        if e['owner'].get('team') != team:
            continue
        if e['kind'] == 'campClear':
            clears += [x['timestamp']['round'] for x in e['entries']]
        elif e['kind'] == 'gemSubmission':
            tributes += [(x['timestamp']['round'], int(x['value'])) for x in e['entries']]
        elif e['kind'] == 'gemLoss':
            lost += sum(int(x['value']) for x in e['entries'])
        elif e['kind'] == 'buyConsumable':
            for x in e['entries']:
                items[x['target']['name']] += int(x['value'])
        elif e['kind'] == 'wardPlacement':
            wards += len(e['entries'])
    for r in (100, 200, 300):
        m[f'clears@{r}'] = sum(c <= r for c in clears)
    m['clears'] = len(clears)
    m['tributes'] = len(tributes)
    m['tribute_size'] = st.median(v for _, v in tributes) if tributes else 0
    m['first_tribute'] = min((r for r, _ in tributes), default=None)
    m['big_tributes'] = sum(v >= 150 for _, v in tributes)
    m['gems_lost'] = lost
    m['wards'] = wards
    m['consumables'] = items
    return m


def load(games, team_side):
    rows = []
    for g in games:
        path = os.path.join(ROOT, 'meta', 'summaries', f"{g['match_id']}.json")
        if not os.path.exists(path):
            continue
        s = json.load(open(path))
        if not s['match'].get('engineVersion', '').startswith('1.'):
            continue
        us = 'team' + g['side'].upper()
        them = 'teamB' if us == 'teamA' else 'teamA'
        rows.append((g, side(s, us), side(s, them)))
    return rows


def med(rows, f):
    vals = [v for v in (f(r) for r in rows) if v is not None]
    return st.median(vals) if vals else float('nan')


def report(groups):
    names = list(groups)
    print(f"{'':<30}" + ''.join(f"{n:>14}" for n in names))
    print(f"{'games':<30}" + ''.join(f"{len(groups[n]):>14}" for n in names))
    print(f"{'win rate':<30}" + ''.join(f"{100 * sum(u['won'] for _, u, _ in groups[n]) / max(len(groups[n]), 1):>13.0f}%" for n in names))

    def line(label, f, fmt='{:>14.0f}'):
        print(f"{label:<30}" + ''.join(fmt.format(med(groups[n], f)) for n in names))

    line('rounds', lambda r: r[1]['rounds'])
    print(f"{'went to round 2000':<30}" + ''.join(f"{100 * sum(u['rounds'] >= 2000 for _, u, _ in groups[n]) / max(len(groups[n]), 1):>13.0f}%" for n in names))
    for key, label in (('gold', 'gold earned'), ('collected', 'gems collected'), ('banked', 'gems banked'),
                       ('campdmg', 'camp damage'), ('deaths', 'deaths'), ('kills', 'kills')):
        print(f"-- {label}")
        for r in CHECKPOINTS:
            line(f'   by round {r}', lambda x, k=f'{key}@{r}': x[1][k])
            line(f'   (opponent) by round {r}', lambda x, k=f'{key}@{r}': x[2][k])
    print('-- per 100 rounds, whole game')
    per100 = lambda m, k: 100 * m[k] / max(m['rounds'], 1)
    for k in ('collectedGems', 'submittedGems', 'clears', 'earnedGold', 'kills', 'deaths'):
        line(f'   {k}', lambda x, k=k: per100(x[1], k), '{:>14.1f}')
    print('-- camp clears')
    for r in (100, 200, 300):
        line(f'   by round {r}', lambda x, r=r: x[1][f'clears@{r}'], '{:>14.1f}')
        line(f'   (opponent) by round {r}', lambda x, r=r: x[2][f'clears@{r}'], '{:>14.1f}')
    print('-- banking')
    line('   tributes per game', lambda x: x[1]['tributes'])
    line('   median tribute size', lambda x: x[1]['tribute_size'])
    line('   first tribute round', lambda x: x[1]['first_tribute'])
    line('   tributes of 150+ gems', lambda x: x[1]['big_tributes'], '{:>14.1f}')
    line('   gems lost on death /game', lambda x: x[1]['gems_lost'])
    line('   gems taken from enemy /game', lambda x: x[2]['gems_lost'])
    line('   final banked', lambda x: x[1]['submittedGems'])
    line('   (opponent) final banked', lambda x: x[2]['submittedGems'])
    print('-- consumables per game (mean)')
    kinds = sorted({k for n in names for _, u, _ in groups[n] for k in u['consumables']})
    for k in kinds:
        print(f"{'   ' + k:<30}" + ''.join(f"{sum(u['consumables'][k] for _, u, _ in groups[n]) / max(len(groups[n]), 1):>14.1f}" for n in names))
    print(f"{'   wards placed':<30}" + ''.join(f"{sum(u['wards'] for _, u, _ in groups[n]) / max(len(groups[n]), 1):>14.1f}" for n in names))


def drafts(label, games):
    print(f"\n== {label} drafts")
    picks = Counter(c for g in games for c in set(g['draft']))
    print('  pick rate: ' + ', '.join(f"{c} {100 * n / len(games):.0f}%" for c, n in picks.most_common()))
    for comp, n in Counter(' > '.join(g['draft']) for g in games).most_common(4):
        print(f"  {n:>3}x  {comp}")


if __name__ == '__main__':
    top = json.load(open(sys.argv[1]))['games']
    ours = json.load(open(sys.argv[2]))['games']
    top_rows, our_rows = load(top, None), load(ours, None)
    report({'top 10': top_rows,
            'top wins': [r for r in top_rows if r[1]['won']],
            'us': our_rows,
            'us wins': [r for r in our_rows if r[1]['won']],
            'us losses': [r for r in our_rows if not r[1]['won']]})
    drafts('top 10', [r[0] for r in top_rows])
    drafts('our', [r[0] for r in our_rows])
    print('\n== our results by map')
    by_map = defaultdict(lambda: [0, 0])
    for g, u, _ in our_rows:
        by_map[g['map']][0 if u['won'] else 1] += 1
    print('  ' + ', '.join(f"{m} {w}-{l}" for m, (w, l) in sorted(by_map.items(), key=lambda x: -sum(x[1]))))
