#!/usr/bin/env python3
"""The world of tests/nord_all.sh: PORT, and LOG for a line per request: "IN" when it came through
the pretend Nord (nord.py says so with X-From), "OUT" when it came straight."""
import http.server, sys
PORT, LOG = int(sys.argv[1]), sys.argv[2]
FILM = bytes((i * 7 + i // 251) & 255 for i in range(3000000))
AT = "http://127.0.0.1:%d" % PORT
TEXT = {
    "/hello": "hello", "/sub.srt": "1\n00:00:01,000 --> 00:00:02,000\nHi\n",
    "/main.m3u8": "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"x\",URI=\"sound.m3u8\"\n#EXT-X-STREAM-INF:BANDWIDTH=800000,AUDIO=\"a\"\n" + AT + "/low.m3u8\n",
    "/low.m3u8": "#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXT-X-KEY:METHOD=AES-128,URI=\"" + AT + "/key\"\n#EXT-X-MAP:URI=\"init.mp4\"\n#EXTINF:6,\n1.ts\n#EXTINF:6,\n" + AT + "/2.ts\n",
    "/film.mpd": "<?xml version=\"1.0\"?>\n<MPD><BaseURL>" + AT + "/2.ts</BaseURL></MPD>", "/2.ts": "G" * 1000, "/key": "0123456789abcdef",
}
TEXT["/uk.m3u8"] = "#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXTINF:6,\nuk1.ts\n"; TEXT["/uk1.ts"] = "B" * 1000   # only from the UK
TEXT["/hidden"] = TEXT["/main.m3u8"]
cuts = 0


class World(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def go(self):
        global cuts
        size = int(self.headers.get("Content-Length") or 0); sent = self.rfile.read(size)
        with open(LOG, "a") as f: f.write("%s %s %s\n" % ("IN" if self.headers.get("X-From") else "OUT", self.command, self.path))
        part, body, more = self.headers.get("Range"), None, []
        if self.path.startswith("/uk") and self.headers.get("X-From") != "GB": self.send_response(403); self.send_header("Content-Length", "0"); self.end_headers(); return
        if self.path == "/away": self.send_response(302); self.send_header("Location", AT + "/film"); self.send_header("Content-Length", "0"); self.end_headers(); return
        if self.path == "/echo": body = ("%s|%s|%s" % (self.command, self.headers.get("X-Mine"), sent.decode())).encode(); more = [("X-Answer", "yes"), ("Content-Type", "text/plain; charset=utf-8")]
        elif self.path in ("/film", "/cut"): body = FILM; more = [("Content-Type", "video/x-matroska")]
        elif self.path in TEXT: body = TEXT[self.path].encode()
        if body is None: self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers(); return
        st = 200
        if part and self.command == "GET":
            a, e = part[6:].split("-"); a, e = int(a), min(int(e or len(body) - 1), len(body) - 1)
            more.append(("Content-Range", "bytes %d-%d/%d" % (a, e, len(body)))); body, st = body[a:e + 1], 206
        self.send_response(st)
        for k, v in more: self.send_header(k, v)
        self.send_header("Content-Length", str(len(body))); self.end_headers()
        if self.path == "/cut" and cuts < 2 and len(body) > 1000000: cuts += 1; body = body[:1000000]; self.close_connection = True
        try: self.wfile.write(body)
        except OSError: pass
    do_GET = do_POST = do_PUT = do_DELETE = go


http.server.ThreadingHTTPServer(("127.0.0.1", PORT), World).serve_forever()
