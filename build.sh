#!/bin/bash
set -e
cd "$(dirname "$0")"
mkdir -p build

clang -O1 -Wall -fsanitize=address,undefined -o build/selftest \
  tests/*.c src/{gestures,motion,drawing,report,keyboard}.c -framework Carbon
build/selftest > build/selftest.txt || { grep FAIL build/selftest.txt; exit 1; }

clang -fobjc-arc -O2 -Wall -o build/trackpad src/*.c src/*.m \
  -framework AppKit -framework Carbon -framework IOKit
swiftc -parse-as-library -O -o build/settings app/*.swift
echo "Built, $(grep -c '^ok' build/selftest.txt) tests passed."
