#!/bin/sh
# Host test of led_indicator + outputwrite. Usage: ./run.sh [path to the library directory]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
LIB=$(cd "${1:-$HERE/../..}" && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
cd "$HERE"
status=0
for build in "IDF 5.5:-DSIM_IDF_MAJOR=5 -DSIM_IDF_MINOR=5" "IDF 5.3:-DSIM_IDF_MAJOR=5 -DSIM_IDF_MINOR=3" "ESP8266:-DCONFIG_IDF_TARGET_ESP8266 -DSIM_IDF_MAJOR=3 -DSIM_IDF_MINOR=4"; do
    name=${build%%:*}; DEF=${build#*:}
    echo "================ build: $name ================"
    gcc -O0 -g -Wall -Wno-unused-function $DEF -DLED_C="\"$LIB/led_indicator.c\"" -I"$HERE/include" -I"$HERE" -I"$LIB" \
        test_led.c lsim.c "$LIB/outputwrite.c" -o "$OUT/test_led"
    "$OUT/test_led" 2>/dev/null || status=1
    echo
done
exit $status
