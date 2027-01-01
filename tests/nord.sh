#!/bin/bash
# Channels of another country through NordVPN (src/nord.c), against a pretend Nord.
#   bash tests/nord.sh
set -eu
cd "$(dirname "$0")/.."
dir="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-nord.XXXXXX")"
pids=""
trap '[ -z "$pids" ] || kill $pids 2>/dev/null; rm -rf "$dir"' EXIT
cc -D_GNU_SOURCE -DNV_MAC_VIDEO tests/nord.c src/nord.c src/net.c src/net_url.c src/live_relay.c \
  -Isrc -o "$dir/t" -Wall -g -lpthread -ldl -lm $([ "$(uname)" = Linux ] && echo "-fsanitize=address,undefined")
read -r p1 a1 p2 a2 p3 a3 < <(python3 - <<'P'
import socket
s = [socket.socket() for _ in range(6)]
for x in s: x.bind(("127.0.0.1", 0))
print(*[x.getsockname()[1] for x in s])
P
)
mkdir "$dir/1" "$dir/2" "$dir/3"
python3 tests/nord.py "$dir/1" "$p1" "$a1" & pids="$!"
python3 tests/nord.py "$dir/2" "$p2" "$a2" refuses & pids="$pids $!"
python3 tests/nord.py "$dir/3" "$p3" "$a3" blocked & pids="$pids $!"
python3 - "$p1" "$a1" "$p2" "$a2" "$p3" "$a3" <<'P'
import socket, sys, time
for p in sys.argv[1:]:
    for _ in range(200):
        try: socket.create_connection(("127.0.0.1", int(p)), 1).close(); break
        except OSError: time.sleep(.05)
P
export no_proxy="127.0.0.1" NO_PROXY="127.0.0.1" ASAN_OPTIONS="detect_leaks=0"
unset https_proxy HTTPS_PROXY http_proxy HTTP_PROXY all_proxy ALL_PROXY
NV_FAKE_NORD="$p1 http://127.0.0.1:$a1 $dir/1/nord.pem" "$dir/t" | tee "$dir/log"
NV_FAKE_NORD="$p2 http://127.0.0.1:$a2 $dir/2/nord.pem" "$dir/t" refuses | tee -a "$dir/log"
NV_FAKE_NORD="$p3 http://127.0.0.1:$a3 $dir/3/nord.pem" "$dir/t" blocked | tee -a "$dir/log"
# Its certificate is not the one we know: as if somebody else sat in between.
NV_FAKE_NORD="$p1 http://127.0.0.1:$a1 $dir/2/nord.pem" "$dir/t" stranger | tee -a "$dir/log"
if grep -qE "abcdefghijklmnop|zyxwvutsrqponml" "$dir/log"; then echo "FAIL the login is in the log"; exit 1; fi
echo "ok   the login is not in the log"
