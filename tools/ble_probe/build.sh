#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export BUILD_PATH="$PWD/build/ble-066"
mkdir -p "$BUILD_PATH"
g++ -Wall -Wextra -Werror -std=c++17 tests/test_0966_ble_probe.cpp -o "$BUILD_PATH/test"
"$BUILD_PATH/test"
echo "BLE probe parser: PASS"
grep -q 'GroovePuterBleProbe::service(' GroovePuter.ino || { echo 'Missing probe hook' >&2; exit 1; }
export FQBN='m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc'
export GROOVEPUTER_BUILD_VERSION=0.9.66-ble-probe
export GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS='-DGROOVEPUTER_TILT=1 -DGROOVEPUTER_BLE_PROBE=1'
bash scripts/build_cardputer_dynbuffers.sh --jobs 4 2>&1 | tee "$BUILD_PATH/build.log"
strings "$BUILD_PATH/GroovePuter.ino.elf" > "$BUILD_PATH/strings.txt"
grep -F '[BLE066]' "$BUILD_PATH/strings.txt"
