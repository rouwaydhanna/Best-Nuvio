#!/bin/bash
# The app must not crash on its way out while the network is busy: see tests/net_leave.c.
#
#   bash tests/net_leave.sh
#   bash tests/net_leave.sh exit     # leaves the way it did until 2.13.2
set -eu
cd "$(dirname "$0")/.."
DIR="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-leave-XXXXXX")"
SRV=
trap '[ -z "$SRV" ] || kill "$SRV" 2>/dev/null || true; rm -rf "$DIR"' EXIT
cc src/net.c src/net_url.c tests/net_leave.c -Isrc -O1 -g -Wall -o "$DIR/t" -lpthread -ldl
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$DIR/key" -out "$DIR/cert" -days 2 -subj /CN=localhost 2>/dev/null
python3 - "$DIR" <<'PY' &
import socket, ssl, sys, threading
d = sys.argv[1]
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(d + "/cert", d + "/key")
s = socket.socket(); s.bind(("127.0.0.1", 0)); s.listen(128)
open(d + "/port", "w").write(str(s.getsockname()[1]))
def one(k):
    try:
        k.settimeout(5); t = c.wrap_socket(k, server_side=True); t.recv(4096)
        t.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok"); t.close()
    except OSError: k.close()   # it left in the middle: that is the test
while True: threading.Thread(target=one, args=(s.accept()[0],), daemon=True).start()
PY
SRV=$!
for i in $(seq 50); do [ -s "$DIR/port" ] && break; sleep 0.1; done
env -u https_proxy -u HTTPS_PROXY -u all_proxy -u ALL_PROXY "$DIR/t" "$(cat "$DIR/port")" "$DIR/said" "${1:-}"
