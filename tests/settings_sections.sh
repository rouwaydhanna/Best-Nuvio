#!/bin/bash
# EVERY SETTINGS OPTION MUST FIT IN A CATEGORY.
#
# The Settings screen draws the rows by walking the RANGES declared in
# SECOES[]; an option outside every range is drawn by nobody, still
# receives focus and still draws its panel in the right column. That is
# what happened with "Arredondamento do cartaz" and "Memória usada por imagens":
# the owner saw the image cache panel on the right and no row on the left.
#
# The test reads the CODE, not the binary: it does not need SDL, GL or linking the
# whole screen, and it fails by reading text — which is exactly the level at which the
# defect existed.
#
#   bash tests/settings_sections.sh
set -eu
cd "$(dirname "$0")/.."
python3 tests/settings_sections.py src/settings.c
