#!/usr/bin/env python3
"""Server tiruan untuk Fish Live (pengganti socialgame.doodlemobile.com:8080).

Game mengirim POST form: api=<NamaAPI>&param=<base64 protobuf>.
Balasan yang diharapkan: JSON {"code":1,"msg":"..","data":"<base64 protobuf>"}.
Semua balasan memakai protobuf berisi status = SUCEESSED (field 1, enum 0).
Untuk LocalOnStartSession, needQuery tidak diisi (false) sehingga game memakai
data awal lokal (LoadLocalGame.createDefault*).

Jalankan (Termux tidak perlu pip):  python3 mock_server.py [port]
"""
import base64, json, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
OK_DATA = base64.b64encode(b"\x08\x00").decode()   # status = SUCEESSED


class Handler(BaseHTTPRequestHandler):
    def _reply(self, body: bytes):
        self.send_response(200)
        self.send_header("Content-Type", "text/plain; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        form = parse_qs(self.rfile.read(n).decode("utf-8", "replace"))
        api = (form.get("api") or ["?"])[0]
        print("[mock] POST %s api=%s param_len=%d" % (self.path, api, len(form.get("param", [""])[0])), flush=True)
        self._reply(json.dumps({"code": 1, "msg": "ok", "data": OK_DATA}).encode())

    def do_GET(self):
        print("[mock] GET", self.path, flush=True)
        self._reply(b"fishlive mock server ok")

    def log_message(self, *a):
        pass


if __name__ == "__main__":
    print("Mock server Fish Live di 127.0.0.1:%d (Ctrl+C untuk berhenti)" % PORT, flush=True)
    ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
