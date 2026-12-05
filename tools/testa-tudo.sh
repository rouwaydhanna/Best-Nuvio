#!/bin/bash
# Runs all the light tests in tests/, skipping those that don't work as a gatekeeper:
#   *_shot / cinematic / director  -> need art and GL, not logic
#   webp-tizen                     -> starts a server and NEVER exits (hangs everything)
#   tizen-clock                    -> depends on the target's clock
#   salvospainel_perf              -> a per-frame measurement to compare trees;
#                                     neither passes nor fails (the gate is salvospainel.sh)
# THE EXCEPTION FOR home.sh IS GONE. It failed on purpose at nFileiras == 17 with
# a limit of 16 — sixteen catalogs PLUS a collection — waiting for the decision on
# whether a collection and fixed rows spend the limit's budget. The decision was that they don't
# (the limit counts what requests network; see the cut in home.c), and with that the
# test passes on its own. If it fails again, it is a real regression.
# ".." because this script lives in tools/, and the suite is relative to the repository
# ROOT. It was born at the root and the `cd` from there was left behind in the move:
# the symptom was `tests/*.sh: No such file or directory`.
cd "$(dirname "$0")/.."
falhou=0
for f in tests/*.sh; do
  n=$(basename "$f")
  case "$n" in
    *_shot.sh|cinematic.sh|director.sh|webp-tizen.sh|tizen-clock.sh|salvospainel_perf.sh) continue;;
  esac
  if bash "$f" >/tmp/nvteste.log 2>&1; then
    echo "ok    $n"
  else
    echo "FALHA $n"; tail -15 /tmp/nvteste.log; falhou=1
  fi
done
exit $falhou
