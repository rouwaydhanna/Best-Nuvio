#!/bin/bash
# What the controls call an audio track. See tests/audio_kind.c. No network.
#
#   bash tests/audio_kind.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc src/audio_kind.c tests/audio_kind.c -o /tmp/nuvio-audio-kind
/tmp/nuvio-audio-kind
