#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
test_binary=$(mktemp /tmp/amiiguitar-uart-test.XXXXXX)
trap 'rm -f "$test_binary"' EXIT HUP INT TERM
cc -std=c11 -D_DARWIN_C_SOURCE -D_DEFAULT_SOURCE -Wall -Wextra -Werror \
  -fsanitize=address,undefined -g \
  -Itests/nx_bt_mock -Iinclude -Ivendor/esp32-switch-controller/components/btstack/src \
  tests/nx_bt_transport_test.c -o "$test_binary"
"$test_binary"
