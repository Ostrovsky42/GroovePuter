#!/usr/bin/env bash
set -euo pipefail

# Cardputer and Cardputer-Adv use the M5Stack M5Cardputer board option.
# GroovePuter targets the DRAM-only configuration and huge_app partition.
# USB-OTG/TinyUSB plus CDC-on-boot keeps Serial/upload available while adding
# a class-compliant USB-MIDI interface to the native ESP32-S3 USB port.
FQBN="${FQBN:-m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=cdc,UploadMode=cdc}"
ARDUINO_CLI="${ARDUINO_CLI:-arduino-cli}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_PATH="${BUILD_PATH:-${PROJECT_ROOT}/build/cardputer-adv-current}"
ARDUINO_BUILD_PATH="${ARDUINO_BUILD_PATH:-${BUILD_PATH}/.arduino-build}"
# Genre materialization keeps several transactional pattern copies alive in
# the Arduino loop task. The ESP32 core defaults that task to 8 KiB, which is
# insufficient on the DRAM-only Cardputer build and resets the device when
# generation materializes a genre or synth pattern. The current Stage 15
# generator has over 7 KiB of nested frames before the Arduino loop/UI frames,
# so reserve 32 KiB for the control/UI task. Keep the audio task unchanged.
ARDUINO_LOOP_STACK_SIZE="${ARDUINO_LOOP_STACK_SIZE:-32768}"

if [[ -z "${SOURCE_DATE_EPOCH:-}" ]]; then
  SOURCE_DATE_EPOCH="$(git -C "${PROJECT_ROOT}" log -1 --format=%ct HEAD)"
fi
if [[ ! "${SOURCE_DATE_EPOCH}" =~ ^[0-9]+$ ]]; then
  echo "SOURCE_DATE_EPOCH must be an integer Unix timestamp" >&2
  exit 2
fi
export SOURCE_DATE_EPOCH

if ! command -v "${ARDUINO_CLI}" >/dev/null 2>&1; then
  echo "arduino-cli was not found: ${ARDUINO_CLI}" >&2
  echo "Install it or set ARDUINO_CLI=/absolute/path/to/arduino-cli" >&2
  exit 127
fi

echo "=== Building GroovePuter for Cardputer ADV ==="
echo "FQBN: ${FQBN}"
echo "Output: ${BUILD_PATH}"

# Arduino CLI requires the sketch directory name to match GroovePuter.ino.
# Keep the stage path stable under BUILD_PATH so it cannot affect __FILE__ or
# debug paths differently between builds of the same source.
BUILD_PATH="$(realpath -m "${BUILD_PATH}")"
ARDUINO_BUILD_PATH="$(realpath -m "${ARDUINO_BUILD_PATH}")"
if [[ "${BUILD_PATH}" == "/" ]]; then
  echo "BUILD_PATH must not be the filesystem root" >&2
  exit 2
fi
TEMP_ROOT="${BUILD_PATH}/.source-stage"
cleanup() {
  rm -rf "${TEMP_ROOT}"
}
trap cleanup EXIT

mkdir -p "${BUILD_PATH}"
rm -rf "${TEMP_ROOT}"
mkdir -p "${TEMP_ROOT}/GroovePuter"
mkdir -p "${BUILD_PATH}"
mkdir -p "${ARDUINO_BUILD_PATH}"
rsync -a --delete \
  --exclude '.git' \
  --exclude 'build' \
  --exclude 'platform_sdl/build' \
  "${PROJECT_ROOT}/" "${TEMP_ROOT}/GroovePuter/"

# Explicit release identities win. Local builds follow the staged snapshot.
BUILD_VERSION="${GROOVEPUTER_BUILD_VERSION:-}"
if [[ -z "${BUILD_VERSION}" ]]; then
  if [[ -f "${TEMP_ROOT}/GroovePuter/VERSION" ]]; then
    BUILD_VERSION="$(<"${TEMP_ROOT}/GroovePuter/VERSION")"
  else
    BUILD_VERSION="0.0.0-dev"
  fi
fi
# A copied build tree (the memory baseline builds from one) has no .git: record unknown.
if git -C "${PROJECT_ROOT}" rev-parse --git-dir >/dev/null 2>&1; then
  SOURCE_COMMIT="$(git -C "${PROJECT_ROOT}" rev-parse --verify HEAD)"
  SOURCE_STATE="clean"
  if [[ -n "$(git -C "${PROJECT_ROOT}" status --porcelain --untracked-files=normal)" ]]; then
    SOURCE_STATE="dirty"
  fi
else
  SOURCE_COMMIT="${GROOVEPUTER_SOURCE_COMMIT:-0000000000000000000000000000000000000000}"
  SOURCE_STATE="dirty"   # not verifiable from a copy: report as not clean
fi
python3 "${SCRIPT_DIR}/write_build_identity.py" \
  --output "${TEMP_ROOT}/GroovePuter/src/build_identity_generated.h" \
  --version "${BUILD_VERSION}" \
  --source-sha "${SOURCE_COMMIT}" \
  --source-state "${SOURCE_STATE}"
echo "Build identity: version=${BUILD_VERSION} commit=${SOURCE_COMMIT} tree=${SOURCE_STATE}"

# Arduino CLI may compile nested sketch sources from generated build paths.
# Keep the staged page directory on the include search path so quoted
# implementation fragments remain visible without compiling them separately.
# Extra flags for diagnostic-only images (memory censuses, phase traces).
# Appended to the product defaults (DUAL OSC is always on).
# DUAL OSC is part of the product build: the Felucca analog engine is enabled by default.
GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS="-DGROOVEPUTER_FELUCCA_ANALOG=1 ${GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS:-}"
# Use the same NimBLE feature set for the C host stack and its C++ wrapper.
# The archived 0.9.66 diagnostic intentionally uses the SDK's Bluedroid stack.
if [[ "${GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS}" != *-DGROOVEPUTER_BLE_PROBE* ]]; then
  if [[ -n "${GROOVEPUTER_NIMBLE_PATH:-}" ]]; then
    if ! grep -qx 'version=2.6.0' "$GROOVEPUTER_NIMBLE_PATH/library.properties"; then
      echo "GROOVEPUTER_NIMBLE_PATH must point to NimBLE-Arduino 2.6.0" >&2
      exit 2
    fi
    set -- --library "$GROOVEPUTER_NIMBLE_PATH" "$@"
  fi
  BLE_FLAGS="-DCONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED -DCONFIG_BT_NIMBLE_ROLE_OBSERVER_DISABLED -DCONFIG_BT_NIMBLE_MAX_CONNECTIONS=1 -DCONFIG_BT_NIMBLE_MAX_BONDS=1 -DCONFIG_BT_NIMBLE_MAX_CCCDS=2 -DCONFIG_BT_NIMBLE_ATT_PREFERRED_MTU=67 -DCONFIG_BT_NIMBLE_MSYS1_BLOCK_COUNT=6"
  GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS+=" $BLE_FLAGS"
  GROOVEPUTER_BUILD_EXTRA_C_FLAGS="${GROOVEPUTER_BUILD_EXTRA_C_FLAGS:-} $BLE_FLAGS"
fi
ARDUINO_REPRODUCIBLE_PATH_FLAGS="-ffile-prefix-map=${ARDUINO_BUILD_PATH}=. -ffile-prefix-map=${BUILD_PATH}=. -ffile-prefix-map=${TEMP_ROOT}/GroovePuter=."
ARDUINO_CPP_EXTRA_FLAGS="-DARDUINO_LOOP_STACK_SIZE=${ARDUINO_LOOP_STACK_SIZE} -I${TEMP_ROOT}/GroovePuter/src/ui/pages -I${TEMP_ROOT}/GroovePuter/src/dsp ${GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS} ${ARDUINO_REPRODUCIBLE_PATH_FLAGS}"
ARDUINO_C_EXTRA_FLAGS="${GROOVEPUTER_BUILD_EXTRA_C_FLAGS:-} ${ARDUINO_REPRODUCIBLE_PATH_FLAGS}"

"${ARDUINO_CLI}" compile \
  --clean \
  --fqbn "${FQBN}" \
  --build-path "${ARDUINO_BUILD_PATH}" \
  --build-property "compiler.cpp.extra_flags=${ARDUINO_CPP_EXTRA_FLAGS}" \
  --build-property "compiler.c.extra_flags=${ARDUINO_C_EXTRA_FLAGS}" \
  --output-dir "${BUILD_PATH}" \
  "$@" \
  "${TEMP_ROOT}/GroovePuter"
