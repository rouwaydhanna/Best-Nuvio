#!/bin/bash
set -e
echo "Record only: this rename was applied in 1.6.31. Do not run it on main."; exit 1
cd "$(dirname "$0")/../.."
git fetch -q origin main
git reset -q --hard origin/main; git clean -qfd
git checkout -q -B work origin/main
python3 $(dirname "$0")/apply.py
python3 $(dirname "$0")/strings.py
python3 $(dirname "$0")/lang_patch.py
bash $(dirname "$0")/polish.sh
python3 $(dirname "$0")/logtests.py
python3 $(dirname "$0")/fixtests.py
bash $(dirname "$0")/copy_tool.sh
git add -A
