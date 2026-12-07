#!/bin/sh
# Compile one of our C programs and run its self-test.
#
# usage: build.sh cervino-bar|cervino-apps OUT
# Needs the packages of packages/build.list (install.sh and iso/build.sh add them).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
name=${1:?usage: build.sh cervino-bar|cervino-apps OUT}
out=${2:?usage: build.sh cervino-bar|cervino-apps OUT}
case $name in
cervino-bar) libs="fcft pixman-1 wayland-client libpng libjpeg" ;;
cervino-apps) libs="librsvg-2.0 pangocairo wayland-client" ;;
*) echo "build.sh: no such program: $name" >&2; exit 1 ;;
esac
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Client code for the Wayland protocols the two programs speak. xdg-shell and tablet are not
# used directly: layer-shell and cursor-shape refer to their types.
wp=/usr/share/wayland-protocols
wlr=/usr/share/wlr-protocols/unstable
for xml in "$wlr/wlr-layer-shell-unstable-v1.xml" "$wlr/wlr-foreign-toplevel-management-unstable-v1.xml" \
	"$wp/staging/single-pixel-buffer/single-pixel-buffer-v1.xml" "$wp/staging/cursor-shape/cursor-shape-v1.xml" \
	"$wp/stable/viewporter/viewporter.xml" "$wp/stable/xdg-shell/xdg-shell.xml" "$wp/stable/tablet/tablet-v2.xml"; do
	proto=$(basename "$xml" .xml)
	wayland-scanner client-header "$xml" "$tmp/$proto.h"
	wayland-scanner private-code "$xml" "$tmp/$proto.c"
done

# shellcheck disable=SC2046,SC2086 # pkg-config prints several words
cc -Os -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I"$tmp" -o "$tmp/$name" \
	"$here/$name.c" "$tmp"/*.c $(pkg-config --cflags --libs $libs) -s
"$tmp/$name" --test
cp "$tmp/$name" "$out"
