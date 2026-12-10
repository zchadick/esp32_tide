#!/bin/sh
# Draws the README's screen image (docs/screen.png) in the simulator: Seattle from the test fixtures,
# Sunday Nov 22, 2026 at noon, with the settings in tools/readme/config.h. Run from the project folder.
set -e
out=$(mktemp -d)
.venv/bin/pio run -e readme
.pio/build/readme/program --replay test/fixtures --at "2026-11-22 12:00" --out "$out"
mkdir -p docs
cp "$out/latest.png" docs/screen.png
rm -rf "$out"
echo "wrote docs/screen.png"
