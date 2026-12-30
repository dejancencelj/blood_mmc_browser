#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p lib
version=$(python3 build_version.py lib/pulse-version.h)
echo "Building Pulse $version"
for cover in games/*.jpg; do
    name=$(basename "$cover" .jpg)
    case "$name" in *[!a-z0-9_]*|'') echo "Invalid game artwork name: $name" >&2; exit 1 ;; esac
    printf 'static const unsigned char cover_%s[] = {\n' "$name"
    od -An -v -tu1 "$cover" | awk '{for (i=1; i<=NF; i++) printf "%s,", $i; print ""}'
    echo '};'
done >lib/game-covers.h
# Blood invokes its own compiler without the session's pkg-config include paths.
cflags=$(pkg-config --cflags gtk+-3.0 webkit2gtk-4.1)
for unit in tools downloads network games; do
    clang -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -Ilib $cflags -c "$unit.c" -o "lib/$unit.o"
done
ar rcs lib/libpulsetools.a lib/tools.o lib/downloads.o lib/network.o lib/games.o
blood check
blood lint
blood test
blood build --release --opt 3 --lto thin
