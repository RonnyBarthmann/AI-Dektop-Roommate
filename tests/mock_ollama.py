#!/usr/bin/env python3
"""Minimal fake Ollama server for testing (GET /api/tags, POST /api/chat with NDJSON streaming).
Usage: mock_ollama.py [port]   - replies with canned command scripts depending on the last user message."""
import json, sys, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

REPLIES = [
    ("startup", "EMOTE happy\nSAY Hallo, ich bin dein Desktop-Mitbewohner!\nANIM wave\n"
                "PROP chair at=70\nrect -22 0 7 56 fill=#7a4a22\nrect 15 0 7 56 fill=#7a4a22\n"
                "rect -30 50 56 10 r=4 fill=#a56b34\nanchor seat -2 60\nfacing left\nEND\nUSE chair sit\n"),
    ("petted", "EMOTE love\nSAY Mmh, das ist schoen!\n"),
    ("poked", "EMOTE surprised\nSAY Hey!\nJUMP\n"),
    ("user says", "<think>reply nicely</think>\nSAY Schoen, dass du da bist.\nANIM nod\n"),
    ("idle", "GETUP\nSAY Mir ist langweilig, ich pflanze Blumen.\nPROP flowerbed at=25\nrect -45 0 90 14 r=5 fill=#7a4a22\n"
             "circle -25 28 9 fill=#ff5a8a\nline -25 14 -25 28 sw=3 stroke=#2f8a3a\ncircle 0 34 10 fill=#ffd23a\nline 0 14 0 34 sw=3 stroke=#2f8a3a\n"
             "circle 25 26 9 fill=#b06aff\nline 25 14 25 26 sw=3 stroke=#2f8a3a\nEND\nUSE flowerbed look\nEMOTE love\nWAIT 3\nWAKE 15\n"),
    ("random event", "EMOTE surprised\nSAY Oh, was ist das?\nJUMP\n"),
]

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, fmt, *a): sys.stderr.write("[mock] " + fmt % a + "\n")
    def do_GET(self):
        body = json.dumps({"models": [{"name": "mock:latest"}, {"name": "other:7b"}]}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        req = json.loads(self.rfile.read(n))
        last = req["messages"][-1]["content"]
        sys.stderr.write("[mock] user message:\n%s\n" % last)
        text = "SAY (mock) ich verstehe nicht\n"
        for key, rep in REPLIES:
            if key in last: text = rep; break
        self.send_response(200); self.send_header("Content-Type", "application/x-ndjson")
        self.send_header("Transfer-Encoding", "chunked"); self.end_headers()
        def chunk(obj):
            b = (json.dumps(obj) + "\n").encode()
            self.wfile.write(b"%x\r\n" % len(b) + b + b"\r\n"); self.wfile.flush()
        # stream in small pieces, like real token streaming
        for i in range(0, len(text), 7):
            chunk({"model": req["model"], "message": {"role": "assistant", "content": text[i:i+7]}, "done": False})
            time.sleep(0.01)
        chunk({"model": req["model"], "message": {"role": "assistant", "content": ""}, "done": True})
        self.wfile.write(b"0\r\n\r\n"); self.wfile.flush()

if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 11999
    ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
