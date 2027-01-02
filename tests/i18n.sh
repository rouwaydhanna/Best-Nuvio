#!/bin/bash
# NO PORTUGUESE ON THE SCREEN. The app's own texts are English only (Roro, 2027-01-01)
# and there is no table of translations: what is in the code is what shows.
set -eu
cd "$(dirname "$0")/.."
python3 tools/i18n-scan.py
echo "i18n: all ok"
