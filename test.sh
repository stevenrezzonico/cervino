#!/bin/sh
# Self-checks that need no Alpine system: sh test.sh
set -eu
cd "$(dirname "$0")"
fail() { echo "FAIL: $*" >&2; exit 1; }
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT

for f in install.sh user.sh config.sh theme/*.sh bin/* vm/*.sh iso/build.sh iso/install home/.profile system/etc/zzz.d/suspend/*; do
	sh -n "$f" || fail "syntax: $f"
done

. theme/palette.sh
[ "$(mix 000000 FFFFFF 50)" = 7F7F7F ] || fail "mix midpoint"
[ "$(mix 0A84FF FF453A 0)" = 0A84FF ] || fail "mix 0%"
[ "$(mix 0A84FF FF453A 100)" = FF453A ] || fail "mix 100%"

sh theme/render.sh "$t/out"
! grep -rq '@[a-z][a-z0-9_]*@' "$t/out" || fail "render left a token"
grep -q "#$bg" "$t/out/.config/labwc/autostart" || fail "render did not apply bg"
[ "$(find "$t/out/.local/share/themes/Cervino/labwc" -name '*.svg' | wc -l)" -eq 16 ] || fail "button icons"
want=Adwaita
[ ! -f /usr/share/icons/Conflux/index.theme ] || want=Conflux
grep -q "^icon-theme=$want\$" "$t/out/.config/fuzzel/fuzzel.ini" || fail "icon theme should be $want"

# Light mode: the mode file switches the palette.
mkdir -p "$t/home/.config/cervino"
echo light >"$t/home/.config/cervino/mode"
HOME=$t/home XDG_CONFIG_HOME='' sh theme/render.sh "$t/light"
grep -q "#E5E5EA" "$t/light/.config/labwc/autostart" || fail "light mode did not apply"
grep -q "prefer-dark-theme=0" "$t/light/.config/gtk-3.0/settings.ini" || fail "light mode: GTK"
grep -q "location: top" "$t/light/.config/yambar/config.yml" || fail "bar should default to the top"
echo 9 >"$t/home/.config/cervino/pointer" # not a speed the menu offers
HOME=$t/home XDG_CONFIG_HOME='' sh theme/render.sh "$t/bad"
grep -q "<pointerSpeed>0</pointerSpeed>" "$t/bad/.config/labwc/rc.xml" || fail "pointer speed: unknown value should give 0"
echo -0.5 >"$t/home/.config/cervino/pointer"
HOME=$t/home XDG_CONFIG_HOME='' sh theme/render.sh "$t/slow"
grep -q "<pointerSpeed>-0.5</pointerSpeed>" "$t/slow/.config/labwc/rc.xml" || fail "pointer speed: -0.5"

# battery-watch against a fake battery, with notify-send and doas stubbed.
mkdir "$t/bat" "$t/stub"
for c in notify-send doas; do
	printf '#!/bin/sh\necho "%s $*" >>"%s/calls"\n' "$c" "$t" >"$t/stub/$c"
	chmod +x "$t/stub/$c"
done
watch() { # watch CAPACITY STATUS: run one check, print what it called
	echo "$1" >"$t/bat/capacity"
	echo "$2" >"$t/bat/status"
	: >"$t/calls"
	# Output to /dev/null: the watcher's "sleep 120" outlives the kill and would
	# otherwise hold the caller's pipe open.
	PATH="$t/stub:$PATH" sh bin/battery-watch "$t/bat" >/dev/null 2>&1 &
	pid=$!
	sleep 1
	kill "$pid"
	cat "$t/calls"
}
[ -z "$(watch 50 Discharging)" ] || fail "battery 50% should be silent"
watch 15 Discharging | grep -q '^notify-send .*15%' || fail "battery 15% should warn"
[ -z "$(watch 10 Charging)" ] || fail "charging should be silent"
[ "$(watch 5 Discharging)" = "doas zzz" ] || fail "battery 5% should suspend"

# app-menu: hidden entries are left out, terminal programs get a terminal,
# and a file in the first directory replaces the same name in the second.
mkdir "$t/apps1" "$t/apps2"
printf '[Desktop Entry]\nType=Application\nName=Web & Mail\nExec=web %%U\n' >"$t/apps2/web.desktop"
printf '[Desktop Entry]\nType=Application\nName=Top\nExec=htop\nTerminal=true\n' >"$t/apps2/top.desktop"
printf '[Desktop Entry]\nType=Application\nName=Junk\nExec=junk\n' >"$t/apps2/junk.desktop"
printf '[Desktop Entry]\nHidden=true\n' >"$t/apps1/junk.desktop"
want='<openbox_pipe_menu>
<item label="Top"><action name="Execute" command="foot htop" /></item>
<item label="Web &amp; Mail"><action name="Execute" command="web" /></item>
</openbox_pipe_menu>'
[ "$(sh bin/app-menu "$t/apps1" "$t/apps2")" = "$want" ] || fail "app-menu output"

# appimage-sync: an entry per AppImage, made executable; gone when the file is gone;
# a name with a character the entry could not hold is skipped.
mkdir -p "$t/ai/Applications"
echo '#!/bin/sh' >"$t/ai/Applications/My App-1.2-x86_64.AppImage" # a script: Windows file systems call only those executable
: >"$t/ai/Applications/bad\$name.AppImage"
HOME=$t/ai XDG_DATA_HOME='' sh bin/appimage-sync
e="$t/ai/.local/share/applications/appimage-My_App-1.2-x86_64.AppImage.desktop"
grep -qx 'Name=My App-1.2' "$e" || fail "appimage-sync: name"
grep -qx "Exec=\"$t/ai/Applications/My App-1.2-x86_64.AppImage\"" "$e" || fail "appimage-sync: exec"
[ -x "$t/ai/Applications/My App-1.2-x86_64.AppImage" ] || fail "appimage-sync: not made executable"
[ "$(find "$t/ai/.local/share/applications" -type f | wc -l)" -eq 1 ] || fail "appimage-sync: unsafe name not skipped"
sh bin/app-menu "$t/ai/.local/share/applications" | grep -q "label=\"My App-1.2\".*command=\"&quot;$t/ai/Applications/My App-1.2-x86_64.AppImage&quot;\"" || fail "app-menu: AppImage entry"
rm "$t/ai/Applications/My App-1.2-x86_64.AppImage"
HOME=$t/ai XDG_DATA_HOME='' sh bin/appimage-sync
[ ! -f "$e" ] || fail "appimage-sync: stale entry kept"

# win-focus: the title reaches wlrctl as one word; without a match it falls back to the
# application alone.
printf '#!/bin/sh\necho "$*" >>"%s/wl"\n[ $# -eq 3 ]\n' "$t" >"$t/stub/wlrctl"
chmod +x "$t/stub/wlrctl"
PATH="$t/stub:$PATH" sh bin/win-focus foot My two words
[ "$(cat "$t/wl")" = 'toplevel focus app_id:foot title:My two words state:inactive
toplevel focus app_id:foot title:My two words
toplevel focus app_id:foot' ] || fail "win-focus calls"

echo "all checks passed"
