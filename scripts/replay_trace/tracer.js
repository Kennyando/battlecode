// Turn-by-turn traces of server replays, read through the visualiser's own
// engine. Match summaries have events (clears, captures, deaths, buys) but
// not where each champion stands every round or which abilities it casts.
//
// 1. Download replays and unzip each to <dir>/replays/<match id>.repl26a:
//        cambc matches download <match id> -o <id>.zip   (the zip holds replay.repl26a)
// 2. Serve them, and receive the traces:
//        python scripts/replay_trace/server.py <dir>      (127.0.0.1:8765, writes <dir>/traces/<id>.json)
// 3. Open any replay in the visualiser (cambc view <some>.repl26a) in a browser,
//    paste this file into the page's console, then:
//        await traceAll(["<match id>", ...])
//    Each game is posted to the server as it finishes; a long list keeps
//    running after the console returns.
// 4. python scripts/replay_trace/report.py <dir> <repo dir>
//
// A trace is {id, meta: {champs: [team, type, attack range], camps: [group,
// type, x, y, max health]}, acts: [round, champion, kind, from x, from y,
// to x, to y, ability slot], rounds: [round, champions: [x, y, alive, health,
// max health, gems, earned gold, channel timer], camps: 0 (untouched) or
// [health, awake], groups: [state, capture team, respawn], tributed gems]}.
// Action kinds: 4 move, 5 basic attack (to = target tile), 6 ability cast
// (slot, to = target tile), 9 set priority, 11 start recall, 14 place ward.

// The engine object lives in React state, not on window: find it once.
function findEngine() {
  const root = document.getElementById("root");
  const key = Object.keys(root).find((k) => k.startsWith("__reactContainer"));
  const seen = new WeakSet();
  let found = null;
  const scan = (v, depth) => {
    if (found || !v || typeof v !== "object" || seen.has(v) || depth > 4) return;
    seen.add(v);
    try {
      if (typeof v.seek === "function" && typeof v.replayNext === "function" && typeof v.snapshot === "function") { found = v; return; }
    } catch (e) {}
    let keys;
    try { keys = Object.keys(v); } catch (e) { return; }
    for (const k of keys.slice(0, 60)) {
      if (k === "return" || k === "_owner" || k === "stateNode") continue;
      try { scan(v[k], depth + 1); } catch (e) {}
    }
  };
  const stack = [root[key].current || root[key]];
  while (stack.length && !found) {
    const fiber = stack.pop();
    scan(fiber.memoizedProps, 0);
    scan(fiber.memoizedState, 0);
    if (fiber.child) stack.push(fiber.child);
    if (fiber.sibling) stack.push(fiber.sibling);
  }
  return found;
}

// timelineInfo().size counts inputs, not steps: step until the round limit.
// A failed fromFileBytes destroys the engine (reload the page), so a missing
// replay is caught before loading.
async function trace(id, maxRound = 500, server = "http://127.0.0.1:8765") {
  const e = (window.__eng ||= findEngine());
  const res = await fetch(`${server}/replays/${id}.repl26a`);
  if (!res.ok) throw Error("no replay " + id);
  e.fromFileBytes(new Uint8Array(await res.arrayBuffer()), true);
  e.seek(e.mainTimeline, 0);
  const acts = [], rounds = [], meta = {};
  let lastRound = -1;
  for (let steps = 0; steps < 3000000; steps++) {
    try { e.replayNext(); } catch (err) { break; }
    const s = e.snapshot();
    const st = s.step;
    if (s.round > maxRound) break;
    if (st.actor.kind === 1 && [4, 5, 6, 9, 11, 14, 23].includes(st.kind))
      acts.push([s.round, st.actor.index, st.kind, st.from.x, st.from.y, st.to.x, st.to.y, st.abilitySlot ?? -1]);
    if (s.round !== lastRound && s.round > 0 && s.champions?.length) {
      lastRound = s.round;
      if (!meta.champs) {
        meta.champs = s.champions.map((c) => [c.team, c.type, c.attackRange]);
        meta.camps = s.camps.map((c) => [c.group, c.type, c.position?.x, c.position?.y, c.maxHealth]);
      }
      rounds.push([s.round,
        s.champions.map((c) => [c.position?.x ?? -1, c.position?.y ?? -1, c.alive ? 1 : 0, Math.round(c.health ?? 0),
                                c.maxHealth, Number(c.gems ?? 0), Number(c.earnedGold ?? 0), c.channelTimer ?? 0]),
        s.camps.map((c) => (c.health < c.maxHealth || c.awake) ? [Math.round(c.health), c.awake ? 1 : 0] : 0),
        s.groups.map((g) => [g.state, g.captureTeam, g.respawnRounds]),
        s.submittedGems.map(Number)]);
    }
  }
  const body = JSON.stringify({ id, meta, acts, rounds }, (k, v) => (typeof v === "bigint" ? Number(v) : v));
  await fetch(`${server}/trace/${id}`, { method: "POST", body });
  return { id, rounds: rounds.length };
}

async function traceAll(ids, maxRound = 500) {
  const done = [];
  for (const id of ids) {
    try { done.push(await trace(id, maxRound)); } catch (err) { done.push({ id, error: String(err) }); }
  }
  return done;
}
