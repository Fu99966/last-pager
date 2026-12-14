#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
root="${XIAO_ARDUINO_ROOT:-$HOME/.cache/care-drawer-esp32s3}"
if [[ -x "$root/cli.sh" ]]; then cli="$root/cli.sh"; else cli=arduino-cli; fi
mkdir -p .work/pager_link .work/build-link
cp firmware/pager_link/*.h firmware/pager_link/pager_link.ino firmware/common/link_wire.h .work/pager_link/
"$cli" compile --jobs 6 --fqbn esp32:esp32:XIAO_ESP32S3:CDCOnBoot=default,PartitionScheme=default_8MB \
  --build-path "$PWD/.work/build-link" .work/pager_link
