#!/bin/sh
# Render the templates under home/ into DEST, replacing each @token@ with its value
# from theme/palette.sh or config.sh.
#
# usage: render.sh DEST    (DEST must be an empty or new directory)
set -eu

here=$(cd "$(dirname "$0")" && pwd)
dest=${1:?usage: render.sh DEST}
. "$here/palette.sh"
. "$here/../config.sh"
# "Keyboard layout" in Settings wins over config.sh. Two or three letters only.
_layout=$(cat "${XDG_CONFIG_HOME:-$HOME/.config}/cervino/layout" 2>/dev/null) || true
case $_layout in [a-z][a-z] | [a-z][a-z][a-z]) kb_layout=$_layout ;; esac

script=
for t in $tokens kb_layout wifi_if battery; do
	eval "v=\$$t"
	script="$script
s|@$t@|$v|g"
done

cd "$here/../home"
find . -type f | while read -r f; do
	mkdir -p "$dest/$(dirname "$f")"
	sed "$script" "$f" >"$dest/$f"
done

# Window buttons: flat circles in the status colours, a darker glyph on hover,
# grey when the window is inactive. labwc picks them up by file name.
buttons=$dest/.local/share/themes/Cervino/labwc
svg() { # svg FILL [GLYPH-PATH GLYPH-COLOUR]
	printf '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20">'
	printf '<circle cx="10" cy="10" r="6" fill="#%s"/>' "$1"
	[ -z "${2:-}" ] ||
		printf '<path d="%s" stroke="#%s" stroke-width="1.5" stroke-linecap="round" fill="none"/>' "$2" "$3"
	printf '</svg>\n'
}
while read -r name fill glyph; do
	svg "$fill" >"$buttons/$name-active.svg"
	svg "$border" >"$buttons/$name-inactive.svg"
	svg "$fill" "$glyph" "$(mix "$fill" 000000 55)" >"$buttons/${name}_hover-active.svg"
	cp "$buttons/${name}_hover-active.svg" "$buttons/${name}_hover-inactive.svg"
done <<EOF
close $critical M7.5,7.5L12.5,12.5M12.5,7.5L7.5,12.5
iconify $warn M7,10H13
max $ok M7,10H13M10,7V13
max_toggled $ok M7,10H13M10,7V13
EOF

# Lower-case only: wpctl's @DEFAULT_AUDIO_SINK@ is not a token.
if grep -rn '@[a-z][a-z0-9_]*@' "$dest"; then
	echo "render.sh: unknown token above" >&2
	exit 1
fi
