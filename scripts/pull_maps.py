"""Download the current competition map pool into maps/.

Stand-in for `cambc maps pull`, which fails on cambc 2.2.5 with "map pool
request returned HTTP 303 See Other": the platform now redirects each map
download to a temporary S3 link, and the CLI doesn't follow redirects. This
follows them, checks each file against the pool's sha256, and writes
maps/<id>.map26a. It needs no login. Old maps already in maps/ are left alone.

    python scripts/pull_maps.py
"""

import hashlib
import json
import urllib.request
from pathlib import Path

BASE = "https://2026a.battlecode.co.uk/api/v1"
ROOT = Path(__file__).resolve().parent.parent


def fetch(url):
    # urllib follows the 303 to S3 on its own.
    request = urllib.request.Request(url, headers={"User-Agent": "map-pull-script"})
    with urllib.request.urlopen(request, timeout=60) as response:
        return response.read()


def main():
    pool = json.loads(fetch(f"{BASE}/maps/pool"))["maps"]
    maps_dir = ROOT / "maps"
    maps_dir.mkdir(exist_ok=True)
    saved = 0
    for m in pool:
        data = fetch(f"{BASE}/maps/pool/{m['id']}/file")
        if m.get("sha256") and hashlib.sha256(data).hexdigest() != m["sha256"]:
            print(f"{m['name']:<24} checksum mismatch, skipped")
            continue
        (maps_dir / f"{m['id']}.map26a").write_bytes(data)
        saved += 1
        print(f"{m['name']:<24} {len(data):>7} bytes  maps/{m['id']}.map26a")
    (ROOT / "meta" / "analysis").mkdir(parents=True, exist_ok=True)
    (ROOT / "meta" / "analysis" / "pool-current.json").write_text(json.dumps({"maps": pool}, indent=1))
    print(f"\n{saved}/{len(pool)} maps saved; names and ids in meta/analysis/pool-current.json")


if __name__ == "__main__":
    main()
