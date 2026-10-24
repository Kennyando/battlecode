"""Serve <dir>/replays/ to the visualiser page and save the traces it posts to <dir>/traces/ (tracer.js).

    python scripts/replay_trace/server.py <dir>      # 127.0.0.1:8765, CORS open, localhost only
"""
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(sys.argv[1])


class Handler(BaseHTTPRequestHandler):
    def cors(self):
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")

    def do_OPTIONS(self):
        self.send_response(204); self.cors(); self.end_headers()

    def do_GET(self):
        name = Path(self.path).name
        path = ROOT / "replays" / name
        if self.path.startswith("/replays/") and path.exists():
            data = path.read_bytes()
            self.send_response(200); self.cors(); self.send_header("Content-Length", str(len(data))); self.end_headers()
            self.wfile.write(data)
        else:
            self.send_response(404); self.cors(); self.end_headers()

    def do_POST(self):
        name = Path(self.path).name
        body = self.rfile.read(int(self.headers["Content-Length"]))
        (ROOT / "traces" / f"{name}.json").write_bytes(body)
        self.send_response(200); self.cors(); self.end_headers()

    def log_message(self, *args):
        pass


ThreadingHTTPServer(("127.0.0.1", 8765), Handler).serve_forever()
