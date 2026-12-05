#!/bin/bash
# STALLED CONNECTION in rede.c (24/09/2026). On C9 the Apple TV art started
# blowing the deadline (curl 28) in the app while the TV's own curl downloaded
# the same JPEG in 0.29 s. This test sets up, on a local HTTP/1.1 server, the
# ways a connection can stop without warning and checks that rede.c does not
# wait the whole deadline for them:
#   A. reused connection that the other side silently abandoned (no FIN: NAT
#      that forgot the entry, server that vanished) after sitting idle;
#   B. body that stops in the middle, with the connection open;
#   C. server that closes the idle connection WITH FIN (libcurl already notices);
#   D. burst of consecutive requests stays on a single connection (the gain
#      from reuse).
# The server counts connections and "freezes" the ones the test tells it to
# freeze: it reads the request and never answers or closes. A new connection
# works normally.
#   bash tests/rede_parada.sh
set -eu
cd "$(dirname "$0")/.."
DIR=$(mktemp -d /tmp/nuvio-rede-parada.XXXXXX)
trap 'kill $SRV 2>/dev/null || true; rm -rf "$DIR"' EXIT
python3 - "$DIR/porta" <<'PY' &
import socket, socketserver, sys, threading, time
conexoes = 0
cortes = {}
trava = threading.Lock()
CORPO = b"x" * 65536
class H(socketserver.StreamRequestHandler):
    def handle(self):
        global conexoes
        with trava: conexoes += 1
        congelada = False
        while True:
            linha = self.rfile.readline()
            if not linha: return
            caminho = linha.split(b" ")[1].decode() if b" " in linha else "/"
            while True:
                h = self.rfile.readline()
                if not h or h in (b"\r\n", b"\n"): break
            if congelada:
                # Reads and vanishes: neither response nor FIN, like a peer that died.
                time.sleep(60); return
            if caminho.startswith("/conexoes"):
                corpo = str(conexoes).encode()
            elif caminho.startswith("/corte/"):
                with trava:
                    n = cortes.get(caminho, 0); cortes[caminho] = n + 1
                if n == 0:
                    # Header and a quarter of the body, then silence.
                    self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n" % len(CORPO))
                    self.wfile.write(CORPO[:16384]); self.wfile.flush()
                    time.sleep(60); return
                corpo = CORPO
            else:
                corpo = CORPO
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n" % len(corpo) + corpo)
            self.wfile.flush()
            if "congelar=1" in caminho: congelada = True
            if "fechar=1" in caminho:
                time.sleep(0.2)
                self.connection.shutdown(socket.SHUT_RDWR); return
class S(socketserver.ThreadingMixIn, socketserver.TCPServer):
    daemon_threads = True
    allow_reuse_address = True
    def handle_error(self, *a): pass   # cliente que desistiu da congelada
s = S(("127.0.0.1", 0), H)
open(sys.argv[1], "w").write(str(s.server_address[1]))
s.serve_forever()
PY
SRV=$!
for i in $(seq 50); do [ -s "$DIR/porta" ] && break; sleep 0.1; done
cc -Isrc tests/rede_parada.c src/rede.c src/redeurl.c -lpthread -o "$DIR/t" -O1 -g -Wall
# Short idle limit only so the test doesn't take long (the default is 20 s).
NUVIO_REDE_OCIOSO_MS=1000 "$DIR/t" "$(cat "$DIR/porta")"
