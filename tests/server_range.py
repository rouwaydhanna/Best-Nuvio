#!/usr/bin/env python3
# Mini HTTP server WITH Range, for the tests that read MKV in pieces
# (tests/mkvass.sh). It exists because `python3 -m http.server` answers 200 with
# the whole file to any Range, and what we want to measure is precisely how many
# bytes a partial request brings.
#
#   python3 tests/server_range.py <folder>
#
# Prints "porta N" on the first line and serves until killed.
#   GET /<file>               -> 206 with Content-Range when there is a Range; 200 without
#   GET /norange/<file>       -> IGNORES the Range and returns 200 with everything (the case
#                                of the server that does not know Range, for the no-go)
#   GET /falhaAaB/<file>      -> 503 from the A-th to the B-th GET since /zerar (TRANSIENT
#                                failure: network/5xx in the middle of the harvest)
#   GET /limite1/<file>       -> 429 when there is already ANOTHER GET of the same mode in
#                                progress (debrid CDN that accepts one
#                                connection per link, #92)
#   GET /redir/<rest>         -> 307 to /<rest> (addon link that
#                                redirects to the CDN, #92)
#   GET /cortaN/<file>        -> 206 with Content-Range and Content-Length of the WHOLE
#                                piece, but closes the connection after
#                                N bytes (Real-Debrid's CDN in #92: always
#                                77465 bytes of a 256 KB Range, curl 18)
#   GET /conexK/<file>        -> with more than K GETs of this mode in progress, the
#                                one that went over the limit gets 206 and is cut
#                                after 4096 bytes (CDN that drops an extra
#                                connection on the same link)
#   GET /rdN/<file>           -> Real-Debrid from #92 on v1.4.7 (webOS 25): with the
#                                "video open" (/videoabrir), every Range larger
#                                than N bytes is cut at N, and the request for the REST
#                                (which starts where a cut stopped) comes back with 206
#                                and ZERO bytes (curl 18). With the video closed,
#                                it serves normally. /contagemrecusas counts the rests
#                                refused.
#   GET /rdfim/<file>         -> same, but only what touches the LAST 64 KB of the
#                                file (where the Cues live): cut in half
#                                and the rest refused. The index at the end does not come.
#   GET /semfontes/<file>     -> 503 on every Range that STARTS in the data of the
#                                Attachments element (the fonts); the rest serves
#   GET /stall/<file>         -> nothing past 40% of the file for 17 s, whoever asks and
#                                however often; its last tenth (the index) comes at once
#   GET /videoabrir, /videofechar -> turns the /rdN "video open" on/off
#   GET /contagem             -> number of GETs to files so far (text)
#   GET /contagem429          -> how many 429s /limite1 answered
#   GET /contagemredir        -> how many 307s /redir answered
#   GET /contagemcortes       -> how many responses /corta and /conex cut
#   GET /zerar                -> zeroes the counts
import http.server, os, re, socketserver, sys, threading

FOLDER = sys.argv[1]
BIND = os.environ.get("NUVIO_RANGE_BIND", "127.0.0.1")
contagem = 0
shortRequests = 0
active1 = 0
recusas429 = 0
redirs = 0
cuts = 0
activeConex = 0
videoIsOpen = False
recusasRest = 0
stalledAt = None
cutEm = set()          # (file, byte where a /rdN cut stopped)
lock = threading.Lock()
anexosCache = {}

def _vint(b, o, mask):
    p = b[o]; w = 1
    while w <= 8 and not (p & (0x80 >> (w - 1))): w += 1
    v = (p & (0xFF >> w)) if mask else p
    for i in range(1, w): v = (v << 8) | b[o + i]
    return v, w

def anexos(cam):
    """[ini, fim) dos DADOS do elemento Attachments (0x1941A469), ou None."""
    if cam in anexosCache: return anexosCache[cam]
    r = None
    with open(cam, "rb") as f:
        total = os.path.getsize(cam)
        def read_(o, n):
            f.seek(o); return f.read(n)
        b = read_(0, 64)
        _, w = _vint(b, 0, False); t, wt = _vint(b, w, True)
        o = w + wt + t
        b = read_(o, 16); _, w = _vint(b, 0, False); _, wt = _vint(b, w, True)
        o += w + wt
        while o < total:
            b = read_(o, 16)
            if len(b) < 2: break
            i, w = _vint(b, 0, False); t, wt = _vint(b, w, True)
            if i == 0x1941A469: r = (o + w + wt, o + w + wt + t); break
            o += w + wt + t
    anexosCache[cam] = r
    return r

class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass

    def _file(self):
        name = self.path.lstrip("/")
        noRange = name.startswith("norange/")
        if noRange: name = name[len("norange/"):]
        self.limite1 = name.startswith("limite1/")
        if self.limite1: name = name[len("limite1/"):]
        lento = name.startswith("lento/")
        if lento: name = name[len("lento/"):]
        shortCues = name.startswith("curtocues/")
        if shortCues: name = name[len("curtocues/"):]
        curto = name.startswith("curto/")
        if curto: name = name[len("curto/"):]
        m = re.match(r"corta(\d+)/", name)
        self.corta = int(m.group(1)) if m else 0
        if m: name = name[m.end():]
        m = re.match(r"rd(\d+)/", name)
        self.rd = int(m.group(1)) if m else 0
        if m: name = name[m.end():]
        self.rdfim = name.startswith("rdfim/")
        if self.rdfim: name = name[len("rdfim/"):]
        self.noSources = name.startswith("semfontes/")
        if self.noSources: name = name[len("semfontes/"):]
        m = re.match(r"conex(\d+)/", name)
        self.conex = int(m.group(1)) if m else 0
        if m: name = name[m.end():]
        self.stall = name.startswith("stall/")
        if self.stall: name = name[6:]
        m = re.match(r"falha(\d+)a(\d+)/", name)
        self.falha = (int(m.group(1)), int(m.group(2))) if m else None
        if m: name = name[m.end():]
        cam = os.path.join(FOLDER, os.path.basename(name))
        return cam, noRange, lento, curto, shortCues

    def do_HEAD(self):
        cam, _, _, _, _ = self._file()
        if not os.path.isfile(cam): self.send_error(404); return
        self.send_response(200)
        self.send_header("Content-Length", str(os.path.getsize(cam)))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()

    def _text(self, v):
        body = ("%d" % v).encode()
        self.send_response(200); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)

    def do_GET(self):
        global active1
        if self.path.startswith("/redir/"):
            global redirs
            with lock: redirs += 1
            self.send_response(307)
            self.send_header("Location", self.path[len("/redir"):])
            self.send_header("Content-Length", "0"); self.end_headers(); return
        if re.match(r"/conex\d+/", self.path):
            global activeConex
            with lock: activeConex += 1
            try: self._get()
            finally:
                with lock: activeConex -= 1
            return
        if self.path.startswith("/limite1/"):
            with lock: active1 += 1
            try: self._get()
            finally:
                with lock: active1 -= 1
            return
        self._get()

    def _get(self):
        global contagem, shortRequests, recusas429, redirs, cuts, recusasRest, videoIsOpen
        if self.path == "/contagem":
            with lock: v = contagem
            self._text(v); return
        if self.path == "/contagem429":
            with lock: v = recusas429
            self._text(v); return
        if self.path == "/contagemredir":
            with lock: v = redirs
            self._text(v); return
        if self.path == "/contagemcortes":
            with lock: v = cuts
            self._text(v); return
        if self.path == "/contagemrecusas":
            with lock: v = recusasRest
            self._text(v); return
        if self.path in ("/videoabrir", "/videofechar"):
            with lock: videoIsOpen = self.path == "/videoabrir"
            self._text(1); return
        if self.path == "/zerar":
            with lock:
                contagem = 0
                shortRequests = 0
                recusas429 = 0
                redirs = 0
                cuts = 0
                recusasRest = 0
                cutEm.clear()
            self.send_response(200); self.send_header("Content-Length", "2")
            self.end_headers(); self.wfile.write(b"ok"); return
        cam, noRange, lento, curto, shortCues = self._file()
        if not os.path.isfile(cam): self.send_error(404); return
        with lock:
            contagem += 1
            if curto:
                shortRequests += 1
            shortN = shortRequests
            k = contagem
        if self.limite1:
            with lock:
                refuses = active1 > 1
                if refuses: recusas429 += 1
            if refuses:
                self.send_response(429); self.send_header("Content-Length", "0")
                self.end_headers(); return
        if self.falha and self.falha[0] <= k <= self.falha[1]:
            self.send_response(503); self.send_header("Content-Length", "0")
            self.end_headers(); return
        total = os.path.getsize(cam)
        rng = self.headers.get("Range")
        ini, fim = 0, total - 1
        partial = False
        if rng and rng.startswith("bytes=") and not noRange:
            a, _, b = rng[6:].partition("-")
            ini = int(a) if a else 0
            fim = int(b) if b else total - 1
            if fim >= total: fim = total - 1
            if ini > fim or ini >= total:
                self.send_response(416); self.send_header("Content-Range", "bytes */%d" % total)
                self.send_header("Content-Length", "0"); self.end_headers(); return
            partial = True
        if curto and os.environ.get("NUVIO_RANGE_TRACE") == "1":
            print("range-trace curto #%d %s bytes=%d-%d" %
                  (shortN, self.path, ini, fim), file=sys.stderr, flush=True)
        if lento:
            import time
            time.sleep(1.2)
        # Preserves the header and the index (the worker's first requests),
        # truncating only the first Cluster window. This way the test
        # exercises the short 206 response at the point where it really leaves
        # cues missing, instead of turning the whole MKV into an incomplete
        # header.
        if curto and partial and shortN >= 6:
            fim = min(fim, ini + 31)
        if shortCues and partial and ini > total - 16 * 1024 and fim - ini + 1 > 32:
            fim = min(fim, ini + 31)
        if partial and self.noSources:
            a = anexos(cam)
            if a and a[0] <= ini < a[1]:
                self.send_response(503); self.send_header("Content-Length", "0")
                self.end_headers(); return
        n = fim - ini + 1
        # /rdN with the video open: the request for the REST of a cut comes back empty.
        if partial and (self.rd or self.rdfim):
            with lock:
                va = videoIsOpen
                rest = (cam, ini) in cutEm
                if va and rest: recusasRest += 1
            if va and rest:
                self.send_response(206)
                self.send_header("Content-Range", "bytes %d-%d/%d" % (ini, fim, total))
                self.send_header("Content-Length", str(n)); self.end_headers()
                self.close_connection = True
                return
        # How many bytes the body REALLY carries: fewer than the Content-Length
        # promises in the modes that cut (/corta, /conex).
        sends = n
        if partial and self.corta and n > self.corta:
            sends = self.corta
        if partial and self.rd and n > self.rd:
            with lock:
                if videoIsOpen:
                    sends = self.rd
                    cutEm.add((cam, ini + self.rd))
        if partial and self.rdfim and fim >= total - 65536 and n > 64:
            with lock:
                if videoIsOpen:
                    sends = n // 2
                    cutEm.add((cam, ini + sends))
        if partial and self.conex:
            with lock: demais = activeConex > self.conex
            if demais and n > 4096: sends = 4096
        if sends < n:
            with lock: cuts += 1
            self.close_connection = True
        self.send_response(206 if partial else 200)
        if partial: self.send_header("Content-Range", "bytes %d-%d/%d" % (ini, fim, total))
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(n))
        self.send_header("Content-Type", "application/octet-stream")
        self.end_headers()
        with open(cam, "rb") as f:
            f.seek(ini)
            left = sends
            while left > 0:
                chunk = f.read(min(65536, left))
                if self.stall and total * .4 < f.tell() and ini < total * .9:
                    global stalledAt
                    import time
                    if stalledAt is None: stalledAt = time.time()
                    time.sleep(max(0, stalledAt + 17 - time.time()))
                if not chunk: break
                try: self.wfile.write(chunk)
                except BrokenPipeError: return   # the client cut at the ceiling: expected
                left -= len(chunk)

class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True
    # The client cuts the connection on purpose when the rede_baixar_trecho ceiling
    # fills up (server that ignores Range): it is not a test error, it is noise
    # in the log.
    def handle_error(self, request, client_address): pass

srv = Server((BIND, 0), H)
print("porta %d bind %s" % (srv.server_address[1], BIND), flush=True)
srv.serve_forever()
