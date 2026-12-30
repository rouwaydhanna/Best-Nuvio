#!/bin/bash
# Preview pictures that came without their color. See tests/seekr_pale.c. No network.
#
#   bash tests/seekr_pale.sh            or, to look at one: ... in.rgba W H out.rgba
set -eu
cd "$(dirname "$0")/.."
cc -std=gnu11 -Wall -Wextra -O1 -g tests/seekr_pale.c src/seekr_pale.c -lm -lpthread -o /tmp/nuvio-seekr-pale-test
/tmp/nuvio-seekr-pale-test "$@"
