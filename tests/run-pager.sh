#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p .work
for test in pager_native gesture_native tinyqr_native pager_link_native offline_book mirror_native join_native lan_qr_native usb_names_native voice_native morse_native; do
  "${CXX:-clang++}" -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Ifirmware/pager -Ifirmware/pager_link -Ifirmware/common -Ifirmware/guardian \
    tests/"$test".cpp -o ".work/$test"
  ".work/$test"
done
