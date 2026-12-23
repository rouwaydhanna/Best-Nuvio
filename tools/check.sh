#!/bin/bash
# Everything that is worth knowing before a release, in one go:
#
#   bash tools/check.sh          # all of it, about 10 minutes on 4 cores
#   bash tools/check.sh quick    # the first four, about 4 minutes: for any push
#
#   1. words     every phrase on screen has its Portuguese (tests/i18n.sh)
#   2. build     the whole app compiles
#   3. tests     the test suite (tools/test-all.sh)
#   4. walks     the main journeys in the real app, with the memory checker
#   5. presses   rounds of random remote keys, new ones every day
#   6. motion    the journeys filmed: what jumps, blinks or stutters. A list to
#                look at, not a failure: pictures of each one are in the report
#
# The first failure does not stop the others. Reports in /tmp/nuvio-check.
# Another checkout: NV_SRC=/other/tree bash tools/check.sh (steps 4 to 6 only).
set -uo pipefail
cd "$(dirname "$0")/.."
quick=0; [ "${1:-}" = quick ] && quick=1
src="${NV_SRC:-$PWD}"
out="${NV_CHECK_OUT:-/tmp/nuvio-check}"; mkdir -p "$out"
rounds="${NV_CHECK_ROUNDS:-12}"; seed="${NV_CHECK_SEED:-$(date +%y%m%d)}"
bad=0; summary=()

step() {   # step NAME COMMAND...: runs it, one line for the result
  local name="$1" t0=$SECONDS rc=0; shift
  "$@" > "$out/$name.txt" 2>&1 || rc=$?
  local line; line="$(printf '%-8s %-6s %4ds' "$name" "$([ $rc = 0 ] && echo ok || echo FAIL)" $((SECONDS - t0)))"
  echo "$line"; summary+=("$line")
  if [ $rc != 0 ]; then
    bad=1
    echo "         see $out/$name.txt; its last lines:"; tail -n 25 "$out/$name.txt" | cut -c1-200 | sed 's/^/         /'
  fi
}

if [ "$src" = "$PWD" ]; then
  step words bash tests/i18n.sh
  step build bash tools/build-linux.sh
  step tests bash tools/test-all.sh
fi
step walks python3 tools/walk/walk.py --src "$src" -o "$out/walks"
if [ $quick = 0 ]; then
  step presses python3 tools/walk/walk.py --mash "$rounds" --seed "$seed" --src "$src" -o "$out/presses"
  step motion python3 tools/walk/walk.py --film --src "$src" -o "$out/motion"
  grep -m1 "an eye could trip over" "$out/motion/report.txt" 2>/dev/null | sed "s|^|         |; s|\$| $out/motion/report.txt|"
fi
echo; [ $bad = 0 ] && echo "all good" || echo "something failed: see above"
exit $bad
