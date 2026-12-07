#!/bin/sh
# Compile cervino-bar and run its self-test.
#
# usage: build.sh OUT
# Needs the packages of packages/build.list (install.sh and iso/build.sh add them).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: build.sh OUT}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Client code for the Wayland protocols the bar speaks. xdg-shell and tablet are not
# used directly: layer-shell and cursor-shape refer to their types.
wp=/usr/share/wayland-protocols
wlr=/usr/share/wlr-protocols/unstable
for xml in "$wlr/wlr-layer-shell-unstable-v1.xml" "$wlr/wlr-foreign-toplevel-management-unstable-v1.xml" \
	"$wp/staging/single-pixel-buffer/single-pixel-buffer-v1.xml" "$wp/staging/cursor-shape/cursor-shape-v1.xml" \
	"$wp/stable/viewporter/viewporter.xml" "$wp/stable/xdg-shell/xdg-shell.xml" "$wp/stable/tablet/tablet-v2.xml"; do
	name=$(basename "$xml" .xml)
	wayland-scanner client-header "$xml" "$tmp/$name.h"
	wayland-scanner private-code "$xml" "$tmp/$name.c"
done

# shellcheck disable=SC2046 # pkg-config prints several words
cc -Os -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I"$tmp" -o "$tmp/cervino-bar" \
	"$here/cervino-bar.c" "$tmp"/*.c $(pkg-config --cflags --libs fcft pixman-1 wayland-client libpng libjpeg) -s
"$tmp/cervino-bar" --test
cp "$tmp/cervino-bar" "$out"
