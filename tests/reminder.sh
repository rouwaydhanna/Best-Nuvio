#!/bin/bash
# Guide program reminders. See tests/reminder.c.
#
#   bash tests/reminder.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/reminder.c tests/reminder.c -Isrc -o /tmp/nuvio-lembrete-tests \
  -O1 -g -Wall -Wextra
/tmp/nuvio-lembrete-tests
