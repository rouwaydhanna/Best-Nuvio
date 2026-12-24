#!/bin/bash
# Phone alerts for saved movies (tools/phone_alerts.py) against a pretend Trakt,
# TMDB and ntfy on this machine. See tests/phone_alerts.py.
set -eu
cd "$(dirname "$0")/.."
python3 tests/phone_alerts.py
