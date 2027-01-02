#!/bin/bash
# Servers have to prove who they are (src/net.c), against certificates of every kind.
#   bash tests/servers.sh
set -eu
cd "$(dirname "$0")/.."
dir="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-servers.XXXXXX")"
pid=""
trap '[ -z "$pid" ] || kill $pid 2>/dev/null; rm -rf "$dir"' EXIT
asan=$([ "$(uname)" = Linux ] && echo "-fsanitize=address,undefined" || true)
cc -D_GNU_SOURCE tests/servers.c src/net.c src/net_url.c -Isrc -o "$dir/t" -Wall -g -lpthread -ldl $asan
cc -D_GNU_SOURCE -DNOT_BEFORE=4102444800L tests/servers.c src/net.c src/net_url.c -Isrc -o "$dir/past" -Wall -g -lpthread -ldl $asan
python3 tests/servers.py "$dir" & pid=$!
for _ in $(seq 200); do [ -f "$dir/ports" ] && break; sleep .05; done
read -r -a p < "$dir/ports"
export ASAN_OPTIONS="detect_leaks=0" no_proxy="localhost,127.0.0.1" NO_PROXY="localhost,127.0.0.1"
unset https_proxy HTTPS_PROXY http_proxy HTTP_PROXY all_proxy ALL_PROXY
"$dir/t" all "$dir/roots.pem" "$dir/asked" "${p[@]}"
"$dir/t" cant "$dir/roots.pem" "$dir/asked" "${p[@]}"
"$dir/t" nolist "$dir/roots.pem" "$dir/asked" "${p[@]}"
head -c 60000 /dev/zero | tr '\0' 'x' > "$dir/rubbish.pem"
"$dir/t" broken "$dir/rubbish.pem" "$dir/asked" "${p[@]}"
"$dir/past" clock "$dir/roots.pem" "$dir/asked" "${p[@]}"
