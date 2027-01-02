#!/bin/bash
# All of Roroflix through NordVPN (nord_all in src/nord.c): that every request goes that way, that
# none goes another way when Nord is gone, and that it comes back. Against a pretend Nord and a
# pretend world that writes down which way each request came.
#   bash tests/nord_all.sh
set -eu
cd "$(dirname "$0")/.."
dir="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-nordall.XXXXXX")"
pids=""
trap '[ -z "$pids" ] || kill $pids 2>/dev/null; rm -rf "$dir"' EXIT
cc -D_GNU_SOURCE -DNV_MAC_VIDEO tests/nord_all.c src/nord.c src/net.c src/net_url.c src/live_relay.c \
  -Isrc -o "$dir/t" -Wall -g -lpthread -ldl -lm $([ "$(uname)" = Linux ] && echo "-fsanitize=address,undefined")
read -r world p1 a1 p2 a2 se < <(python3 - <<'P'
import socket
s = [socket.socket() for _ in range(6)]
for x in s: x.bind(("127.0.0.1", 0))
print(*[x.getsockname()[1] for x in s])
P
)
mkdir "$dir/1" "$dir/2"; : > "$dir/world"
python3 tests/nord_all.py "$world" "$dir/world" & pids="$!"
python3 tests/nord.py "$dir/1" "$p1" "$a1" "" "$se" & one="$!"; pids="$pids $one"
python3 tests/nord.py "$dir/2" "$p2" "$a2" refuses & pids="$pids $!"
python3 - "$world" "$p1" "$a1" "$p2" "$a2" "$se" <<'P'
import socket, sys, time
for p in sys.argv[1:]:
    for _ in range(200):
        try: socket.create_connection(("127.0.0.1", int(p)), 1).close(); break
        except OSError: time.sleep(.05)
P
export no_proxy="127.0.0.1" NO_PROXY="127.0.0.1" ASAN_OPTIONS="detect_leaks=0" NV_WORLD="$world" WORLD_LOG="$dir/world"
unset https_proxy HTTPS_PROXY http_proxy HTTP_PROXY all_proxy ALL_PROXY
bad=0
NV_FAKE_NORD="$p2 http://127.0.0.1:$a2 $dir/2/nord.pem" "$dir/t" refuses > "$dir/log2" & r="$!"
NV_FAKE_NORD="$p1 http://127.0.0.1:$a1 $dir/2/nord.pem" "$dir/t" stranger > "$dir/log3" || bad=1
wait "$r" || bad=1
NORD_DIR="$dir/1" NORD_PORT="$p1" NORD_SE="$se" NORD_API="$a1" NORD_PID="$one" NV_FAKE_NORD="$p1 http://127.0.0.1:$a1 $dir/1/nord.pem $se" "$dir/t" | tee "$dir/log1" || bad=1
cat "$dir/log2" "$dir/log3"
if grep -qE "abcdefghijklmnop|zyxwvutsrqponml" "$dir"/log?; then echo "FAIL the login is in the log"; exit 1; fi
echo "ok   the login is not in the log"
exit "$bad"
