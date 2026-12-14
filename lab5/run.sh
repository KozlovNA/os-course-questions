#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
"${CC:-gcc}" -std=c11 -O2 -Wall -Wextra -pthread spinlocks.c -o build/spinlocks
./build/spinlocks
