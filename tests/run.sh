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
cc $flags -O3 tests/pitch_test.c source/pitch.c -lm -o "$d/pitch"
"$d/pitch"
cc $flags -O3 tests/harmonics.c source/pitch.c -lm -o "$d/harmonics"
"$d/harmonics"
sh tests/run_nx_bt_transport_test.sh
cc $flags -O2 -DPROFILE_PATH='"integration.txt"' -Itests/audio_mock tests/capture_test.c source/calibrate.c source/pitch.c -lm -o "$d/capture"
(cd "$d" && ./capture)
cc $flags -O2 tests/phrase.c source/pitch.c -lm -o "$d/phrase"
"$d/phrase"
cc $flags -O2 -DPROFILE_PATH='"aux-test.txt"' tests/calibration_test.c source/calibrate.c source/pitch.c -lm -o "$d/calibration"
(cd "$d" && ./calibration)
