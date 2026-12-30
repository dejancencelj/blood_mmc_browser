#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p lib
# Blood invokes its own compiler without the session's pkg-config include paths.
cflags=$(pkg-config --cflags gtk+-3.0 webkit2gtk-4.1)
for unit in tools downloads network; do
    clang -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter $cflags -c "$unit.c" -o "lib/$unit.o"
done
ar rcs lib/libpulsetools.a lib/tools.o lib/downloads.o lib/network.o
blood check
blood lint
blood test
blood build --release --opt 3 --lto thin
