#!/bin/bash
# When "Where were we?" comes and which episode it is about. See tests/recap.c.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/recap_rules.c src/js.c tests/recap.c -o /tmp/nuvio-recap-test
/tmp/nuvio-recap-test
