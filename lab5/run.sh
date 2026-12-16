#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
"${CC:-gcc}" -std=c11 -O2 -Wall -Wextra -pthread tsc.c -o build/tsc
./build/tsc
clocksource=/sys/devices/system/clocksource/clocksource0/current_clocksource
if [ -r "$clocksource" ]; then
    printf 'current_clocksource = '
    cat "$clocksource"
fi
"${CC:-gcc}" -std=c11 -O2 -Wall -Wextra -pthread spinlocks.c -o build/spinlocks
./build/spinlocks
if [ -r /sys/power/mem_sleep ]; then
    printf 'mem_sleep = '
    cat /sys/power/mem_sleep
fi
