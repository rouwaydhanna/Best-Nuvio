#!/bin/bash
# Samsung trailer contract: executes the real EM_JS bodies of src/trailer.c.
set -eu
cd "$(dirname "$0")/.."
node tests/trailer-hero-contract.cjs
