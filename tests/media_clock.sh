#!/bin/bash
# The player's clock during a seek: the bar must not go back to where the seek began.
set -euo pipefail
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/media_clock.c tests/media_clock.c -lm -lpthread -o /tmp/bn-media-clock
/tmp/bn-media-clock
