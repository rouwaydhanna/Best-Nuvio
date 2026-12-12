#!/usr/bin/env python3
"""Range + CORS server restricted to the harness's ASS fixture folder."""
import http.server
import os
import socketserver
import sys
import threading
from urllib.parse import parse_qs, urlsplit

if len(sys.argv) != 2:
    raise SystemExit("usage: tools/tizen-ass-server.py <fixture-folder>")

FOLDER = os.path.realpath(sys.argv[1])
BIND = os.environ.get("NUVIO_ASS_BIND", "0.0.0.0")
contagem = 0
comando = ""
lock = threading.Lock()


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def _cors(self):
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, HEAD, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Range, Content-Type")
        self.send_header("Access-Control-Expose-Headers", "Accept-Ranges, Content-Range, Content-Length")

    def do_OPTIONS(self):
        self.send_response(204)
        self._cors()
        self.send_header("Content-Length", "0")
        self.end_headers()

    def _path(self):
        name = self.path.split("?", 1)[0].lstrip("/")
        if not name or "/" in name or name in ("contagem", "zerar"):
            return None
        cam = os.path.realpath(os.path.join(FOLDER, name))
        return cam if os.path.dirname(cam) == FOLDER else None

    def do_HEAD(self):
        cam = self._path()
        if not cam or not os.path.isfile(cam):
            self.send_error(404)
            return
        self.send_response(200)
        self._cors()
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(os.path.getsize(cam)))
        self.end_headers()

    def do_GET(self):
        global contagem, comando
        parsed = urlsplit(self.path)
        path = parsed.path
        if path == "/controle":
            acao = parse_qs(parsed.query).get("acao", [""])[0]
            if acao in ("embedded", "reset"):
                with lock:
                    comando = "" if acao == "reset" else acao
            with lock:
                body = comando.encode()
            self.send_response(200)
            self._cors()
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if path == "/contagem":
            with lock:
                body = str(contagem).encode()
            self.send_response(200)
            self._cors()
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if path == "/zerar":
            with lock:
                contagem = 0
            body = b"ok"
            self.send_response(200)
            self._cors()
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        cam = self._path()
        if not cam or not os.path.isfile(cam):
            self.send_error(404)
            return
        with lock:
            contagem += 1
        total = os.path.getsize(cam)
        start, end = 0, total - 1
        partial = False
        track = self.headers.get("Range", "")
        if track.startswith("bytes="):
            a, _, b = track[6:].partition("-")
            start = int(a) if a else 0
            end = int(b) if b else total - 1
            end = min(end, total - 1)
            if start > end or start >= total:
                self.send_response(416)
                self._cors()
                self.send_header("Content-Range", "bytes */%d" % total)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            partial = True
        n = end - start + 1
        ext = os.path.splitext(cam)[1].lower()
        kind = "text/plain; charset=utf-8" if ext == ".ass" else "video/x-matroska"
        self.send_response(206 if partial else 200)
        self._cors()
        self.send_header("Accept-Ranges", "bytes")
        if partial:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, total))
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(n))
        self.end_headers()
        with open(cam, "rb") as file:
            file.seek(start)
            remaining = n
            while remaining:
                block = file.read(min(65536, remaining))
                if not block:
                    break
                try:
                    self.wfile.write(block)
                except BrokenPipeError:
                    return
                remaining -= len(block)


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def handle_error(self, *_):
        pass


PORT = int(os.environ.get("NUVIO_ASS_PORT", "0"))
srv = Server((BIND, PORT), Handler)
print("porta %d bind %s pasta-fixture" % (srv.server_address[1], BIND), flush=True)
srv.serve_forever()
