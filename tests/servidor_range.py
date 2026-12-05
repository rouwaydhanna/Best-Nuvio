#!/usr/bin/env python3
# Mini HTTP server WITH Range, for the tests that read MKV in pieces
# (tests/mkvass.sh). It exists because `python3 -m http.server` answers 200 with
# the whole file to any Range, and what we want to measure is precisely how many
# bytes a partial request brings.
#
#   python3 tests/servidor_range.py <folder>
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
#   GET /videoabrir, /videofechar -> turns the /rdN "video open" on/off
#   GET /contagem             -> number of GETs to files so far (text)
#   GET /contagem429          -> how many 429s /limite1 answered
#   GET /contagemredir        -> how many 307s /redir answered
#   GET /contagemcortes       -> how many responses /corta and /conex cut
#   GET /zerar                -> zeroes the counts
import http.server, os, re, socketserver, sys, threading

PASTA = sys.argv[1]
BIND = os.environ.get("NUVIO_RANGE_BIND", "127.0.0.1")
contagem = 0
curtoPedidos = 0
ativos1 = 0
recusas429 = 0
redirs = 0
cortes = 0
ativosConex = 0
videoAberto = False
recusasResto = 0
cortadosEm = set()          # (arquivo, byte onde um corte do /rdN parou)
trava = threading.Lock()
anexosCache = {}

def _vint(b, o, mascara):
    p = b[o]; w = 1
    while w <= 8 and not (p & (0x80 >> (w - 1))): w += 1
    v = (p & (0xFF >> w)) if mascara else p
    for i in range(1, w): v = (v << 8) | b[o + i]
    return v, w

def anexos(cam):
    """[ini, fim) dos DADOS do elemento Attachments (0x1941A469), ou None."""
    if cam in anexosCache: return anexosCache[cam]
    r = None
    with open(cam, "rb") as f:
        total = os.path.getsize(cam)
        def ler(o, n):
            f.seek(o); return f.read(n)
        b = ler(0, 64)
        _, w = _vint(b, 0, False); t, wt = _vint(b, w, True)
        o = w + wt + t
        b = ler(o, 16); _, w = _vint(b, 0, False); _, wt = _vint(b, w, True)
        o += w + wt
        while o < total:
            b = ler(o, 16)
            if len(b) < 2: break
            i, w = _vint(b, 0, False); t, wt = _vint(b, w, True)
            if i == 0x1941A469: r = (o + w + wt, o + w + wt + t); break
            o += w + wt + t
    anexosCache[cam] = r
    return r

class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass

    def _arquivo(self):
        nome = self.path.lstrip("/")
        semRange = nome.startswith("norange/")
        if semRange: nome = nome[len("norange/"):]
        self.limite1 = nome.startswith("limite1/")
        if self.limite1: nome = nome[len("limite1/"):]
        lento = nome.startswith("lento/")
        if lento: nome = nome[len("lento/"):]
        curtoCues = nome.startswith("curtocues/")
        if curtoCues: nome = nome[len("curtocues/"):]
        curto = nome.startswith("curto/")
        if curto: nome = nome[len("curto/"):]
        m = re.match(r"corta(\d+)/", nome)
        self.corta = int(m.group(1)) if m else 0
        if m: nome = nome[m.end():]
        m = re.match(r"rd(\d+)/", nome)
        self.rd = int(m.group(1)) if m else 0
        if m: nome = nome[m.end():]
        self.rdfim = nome.startswith("rdfim/")
        if self.rdfim: nome = nome[len("rdfim/"):]
        self.semFontes = nome.startswith("semfontes/")
        if self.semFontes: nome = nome[len("semfontes/"):]
        m = re.match(r"conex(\d+)/", nome)
        self.conex = int(m.group(1)) if m else 0
        if m: nome = nome[m.end():]
        m = re.match(r"falha(\d+)a(\d+)/", nome)
        self.falha = (int(m.group(1)), int(m.group(2))) if m else None
        if m: nome = nome[m.end():]
        cam = os.path.join(PASTA, os.path.basename(nome))
        return cam, semRange, lento, curto, curtoCues

    def do_HEAD(self):
        cam, _, _, _, _ = self._arquivo()
        if not os.path.isfile(cam): self.send_error(404); return
        self.send_response(200)
        self.send_header("Content-Length", str(os.path.getsize(cam)))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()

    def _texto(self, v):
        corpo = ("%d" % v).encode()
        self.send_response(200); self.send_header("Content-Length", str(len(corpo)))
        self.end_headers(); self.wfile.write(corpo)

    def do_GET(self):
        global ativos1
        if self.path.startswith("/redir/"):
            global redirs
            with trava: redirs += 1
            self.send_response(307)
            self.send_header("Location", self.path[len("/redir"):])
            self.send_header("Content-Length", "0"); self.end_headers(); return
        if re.match(r"/conex\d+/", self.path):
            global ativosConex
            with trava: ativosConex += 1
            try: self._get()
            finally:
                with trava: ativosConex -= 1
            return
        if self.path.startswith("/limite1/"):
            with trava: ativos1 += 1
            try: self._get()
            finally:
                with trava: ativos1 -= 1
            return
        self._get()

    def _get(self):
        global contagem, curtoPedidos, recusas429, redirs, cortes, recusasResto, videoAberto
        if self.path == "/contagem":
            with trava: v = contagem
            self._texto(v); return
        if self.path == "/contagem429":
            with trava: v = recusas429
            self._texto(v); return
        if self.path == "/contagemredir":
            with trava: v = redirs
            self._texto(v); return
        if self.path == "/contagemcortes":
            with trava: v = cortes
            self._texto(v); return
        if self.path == "/contagemrecusas":
            with trava: v = recusasResto
            self._texto(v); return
        if self.path in ("/videoabrir", "/videofechar"):
            with trava: videoAberto = self.path == "/videoabrir"
            self._texto(1); return
        if self.path == "/zerar":
            with trava:
                contagem = 0
                curtoPedidos = 0
                recusas429 = 0
                redirs = 0
                cortes = 0
                recusasResto = 0
                cortadosEm.clear()
            self.send_response(200); self.send_header("Content-Length", "2")
            self.end_headers(); self.wfile.write(b"ok"); return
        cam, semRange, lento, curto, curtoCues = self._arquivo()
        if not os.path.isfile(cam): self.send_error(404); return
        with trava:
            contagem += 1
            if curto:
                curtoPedidos += 1
            curtoN = curtoPedidos
            k = contagem
        if self.limite1:
            with trava:
                recusa = ativos1 > 1
                if recusa: recusas429 += 1
            if recusa:
                self.send_response(429); self.send_header("Content-Length", "0")
                self.end_headers(); return
        if self.falha and self.falha[0] <= k <= self.falha[1]:
            self.send_response(503); self.send_header("Content-Length", "0")
            self.end_headers(); return
        total = os.path.getsize(cam)
        rng = self.headers.get("Range")
        ini, fim = 0, total - 1
        parcial = False
        if rng and rng.startswith("bytes=") and not semRange:
            a, _, b = rng[6:].partition("-")
            ini = int(a) if a else 0
            fim = int(b) if b else total - 1
            if fim >= total: fim = total - 1
            if ini > fim or ini >= total:
                self.send_response(416); self.send_header("Content-Range", "bytes */%d" % total)
                self.send_header("Content-Length", "0"); self.end_headers(); return
            parcial = True
        if curto and os.environ.get("NUVIO_RANGE_TRACE") == "1":
            print("range-trace curto #%d %s bytes=%d-%d" %
                  (curtoN, self.path, ini, fim), file=sys.stderr, flush=True)
        if lento:
            import time
            time.sleep(1.2)
        # Preserves the header and the index (the worker's first requests),
        # truncating only the first Cluster window. This way the test
        # exercises the short 206 response at the point where it really leaves
        # cues missing, instead of turning the whole MKV into an incomplete
        # header.
        if curto and parcial and curtoN >= 6:
            fim = min(fim, ini + 31)
        if curtoCues and parcial and ini > total - 16 * 1024 and fim - ini + 1 > 32:
            fim = min(fim, ini + 31)
        if parcial and self.semFontes:
            a = anexos(cam)
            if a and a[0] <= ini < a[1]:
                self.send_response(503); self.send_header("Content-Length", "0")
                self.end_headers(); return
        n = fim - ini + 1
        # /rdN with the video open: the request for the REST of a cut comes back empty.
        if parcial and (self.rd or self.rdfim):
            with trava:
                va = videoAberto
                resto = (cam, ini) in cortadosEm
                if va and resto: recusasResto += 1
            if va and resto:
                self.send_response(206)
                self.send_header("Content-Range", "bytes %d-%d/%d" % (ini, fim, total))
                self.send_header("Content-Length", str(n)); self.end_headers()
                self.close_connection = True
                return
        # How many bytes the body REALLY carries: fewer than the Content-Length
        # promises in the modes that cut (/corta, /conex).
        manda = n
        if parcial and self.corta and n > self.corta:
            manda = self.corta
        if parcial and self.rd and n > self.rd:
            with trava:
                if videoAberto:
                    manda = self.rd
                    cortadosEm.add((cam, ini + self.rd))
        if parcial and self.rdfim and fim >= total - 65536 and n > 64:
            with trava:
                if videoAberto:
                    manda = n // 2
                    cortadosEm.add((cam, ini + manda))
        if parcial and self.conex:
            with trava: demais = ativosConex > self.conex
            if demais and n > 4096: manda = 4096
        if manda < n:
            with trava: cortes += 1
            self.close_connection = True
        self.send_response(206 if parcial else 200)
        if parcial: self.send_header("Content-Range", "bytes %d-%d/%d" % (ini, fim, total))
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(n))
        self.send_header("Content-Type", "application/octet-stream")
        self.end_headers()
        with open(cam, "rb") as f:
            f.seek(ini)
            resta = manda
            while resta > 0:
                pedaco = f.read(min(65536, resta))
                if not pedaco: break
                try: self.wfile.write(pedaco)
                except BrokenPipeError: return   # o cliente cortou no teto: esperado
                resta -= len(pedaco)

class Servidor(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True
    # The client cuts the connection on purpose when the rede_baixar_trecho ceiling
    # fills up (server that ignores Range): it is not a test error, it is noise
    # in the log.
    def handle_error(self, request, client_address): pass

srv = Servidor((BIND, 0), H)
print("porta %d bind %s" % (srv.server_address[1], BIND), flush=True)
srv.serve_forever()
