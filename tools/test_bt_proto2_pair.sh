#!/usr/bin/env bash
set -euo pipefail

main_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
bt_root="$(cd "$main_root/../VoxOneBT" && pwd)"
work_dir="$(mktemp -d)"
trap 'rm -rf "$work_dir"' EXIT

g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-omit-frame-pointer \
  -I "$bt_root/tests/native/stubs" -I "$bt_root/include" \
  -I "$bt_root/src" -I "$main_root/src" \
  "$main_root/test/bt_proto2_pair_integration.cpp" \
  "$main_root/src/core/bt_link_protocol.cpp" \
  "$bt_root/src/protocol/UartProtocol.cpp" \
  "$bt_root/src/update/VoxOneImageManifest.cpp" \
  -o "$work_dir/bt_proto2_pair"
"$work_dir/bt_proto2_pair"
printf 'BT PROTO2 pair: PASS\n'
