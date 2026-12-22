#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
V=vendor/switch-pro-port
B=vendor/esp32-switch-controller/components/btstack
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
flags="-std=gnu11 -Wall -Wextra -Werror -Iinclude -I$V -I$B/src -I$B/platform/embedded -I$B/platform/posix -Ivendor/btstack/chipset/bcm -DCONFIG_SWITCH_CONTROLLER_BTSTACK=1"
cc $flags -fsyntax-only "$V"/*.c source/pro_port.c
cc $flags tests/report_test.c "$V"/controller_state.c "$V"/switch_proto.c "$V"/spi_flash.c "$V"/input_report.c -o "$d/reports"
"$d/reports"
cc $flags tests/deck_test.c source/deck.c source/relay.c -lm -o "$d/deck"
"$d/deck" "$d/screen.rgba"
cc $flags tests/guitar_host.c -o "$d/guitar"
"$d/guitar"
sh tests/run_nx_bt_transport_test.sh
