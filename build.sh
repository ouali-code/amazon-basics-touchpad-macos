#!/bin/sh
# Builds build/trackpad and runs its self test (nothing is posted to the system).
set -e
cd "$(dirname "$0")"; mkdir -p build
clang -x objective-c -fobjc-arc -fblocks -O2 -Wall -o build/trackpad trackpad.c \
  -framework AppKit -framework ApplicationServices -framework IOKit -framework CoreFoundation
build/trackpad --selftest > build/selftest.txt || { grep FAIL build/selftest.txt; exit 1; }
echo "Built, self test passed."
