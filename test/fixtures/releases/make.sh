#!/bin/sh
# A release's files for test_firmware_update, written by the release itself:
#   test/fixtures/releases/make.sh v2.5.2
# Builds the simulator of that tag in a temporary checkout with make.cpp in
# place of its main() and keeps what it wrote in test/fixtures/releases/<tag>/.
# The identity in there is made up by the simulator; no device's key.
set -e
tag=$1
[ -n "$tag" ] || { echo "usage: $0 <tag>"; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(git -C "$here" rev-parse --show-toplevel)
pio=$(command -v pio || echo "$HOME/.platformio/penv/bin/pio")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git -C "$root" archive "$tag" | tar x -C "$tmp"
cp "$here/make.cpp" "$tmp/variants/sim/sim_main.cpp"
cd "$tmp"
# 2.0 to 2.3 left these out of the native simulator's list (only the browser's had them).
for src in CommonRadioPrefs CommonGpsPrefs DynamicConfigSerializer; do
  if [ -f "src/helpers/$src.cpp" ] && ! grep -q "$src.cpp" variants/sim/platformio.ini; then
    sed -i.bak "s|^  +<../src/helpers/CommonCLI.cpp>|&\\
  +<../src/helpers/$src.cpp>|" variants/sim/platformio.ini
  fi
done
"$pio" run -e sim_companion_radio >build.log 2>&1 || { grep -iE -A2 'error|undefined' build.log; exit 1; }
rm -rf sim_data
.pio/build/sim_companion_radio/program >/dev/null
rm -rf "$here/$tag"
cp -R sim_data "$here/$tag"
rm -rf "$here/$tag/rtc_save" "$here/$tag/bl"   # the clock; the adverts as only the simulator kept them
ls "$here/$tag"
