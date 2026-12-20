#!/bin/sh
# Builds the trackpad program and its settings app, and runs the self test (nothing is posted to the system).
set -e
cd "$(dirname "$0")"; mkdir -p build
clang -x objective-c -fobjc-arc -fblocks -O2 -Wall -o build/trackpad trackpad.c \
  -framework AppKit -framework ApplicationServices -framework IOKit -framework CoreFoundation
build/trackpad --selftest > build/selftest.txt || { grep FAIL build/selftest.txt; exit 1; }
swiftc -parse-as-library -O -o build/settings Settings.swift
echo "Built, self test passed."
