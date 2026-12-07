#!/bin/sh
# Root part: packages, files under /etc and /usr/local, groups, services.
# Idempotent: a second run changes nothing. Settings come from config.sh.
#
# usage: install.sh [--dry-run] [--chroot]
#   --dry-run  prints what would be done and changes nothing
#   --chroot   for a system that is not booted (iso/install runs it in a chroot of the new
#              disk): the repositories are the install media, services are enabled but not
#              started, and init is not signalled
#
# It never touches partitions, the bootloader, the kernel command line or user data.
# Every file it replaces is first copied to /var/backups/cervino/<timestamp>/.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
dry=
chroot=
for arg; do
	case $arg in
	--dry-run) dry=1 ;;
	--chroot) chroot=1 ;;
	*) sed -n '2,12p' "$0" >&2; exit 2 ;;
	esac
done
. "$here/config.sh"

say() { echo "==> $*"; }
die() { echo "install.sh: $*" >&2; exit 1; }
run() {
	if [ -n "$dry" ]; then echo "would run: $*"; else "$@"; fi
}
# list FILE...: package names, one per line, comments removed
list() { sed 's/#.*//' "$@" | tr -s ' \t' '\n\n' | sed '/^$/d'; }

[ -f /etc/alpine-release ] || die "this is not Alpine Linux"
[ -n "$dry" ] || [ "$(id -u)" -eq 0 ] || die "run as root, or use --dry-run"
id "$user_name" >/dev/null 2>&1 || die "user '$user_name' does not exist; set user_name in config.sh"

# --- repositories: stable main and community only ---------------------------
repos=$(grep -v '^#' /etc/apk/repositories)
# The install media has one repository; iso/install writes the real ones afterwards.
[ -n "$chroot" ] || echo "$repos" | grep -q '/community$' || die "enable the community repository in /etc/apk/repositories"
! echo "$repos" | grep -Eq '/(edge|testing)' || die "an edge or testing repository is enabled"
apk info -e -q linux-lts || echo "warning: linux-lts is not installed; the design expects it. Not changing the kernel."

# --- packages ---------------------------------------------------------------
say "packages"
hw=$here/packages/hw-$hardware.list
[ -f "$hw" ] || die "no $hw; set hardware in config.sh"
lists=$hw
for f in "$here"/packages/*.list; do
	case ${f##*/} in hw-* | never.list) ;; *) lists="$lists $f" ;; esac
done
# shellcheck disable=SC2086 # word lists on purpose, here and below
pkgs=$(list $lists)
never=$(list "$here/packages/never.list")

run apk update -q
missing=
for p in $pkgs; do
	[ -n "$(apk search -e "$p")" ] || missing="$missing $p"
done
[ -z "$missing" ] || die "not in the repositories:$missing"

# shellcheck disable=SC2086
plan=$(apk add --simulate $pkgs)
# Exact package names: "apk info -e" also matches what another package provides
# (pipewire-pulse provides "pulseaudio").
installed=$(apk info)
for n in $never; do
	! echo "$plan" | grep -q "Installing $n (" || die "'$n' would be installed as a dependency; nothing was changed"
	! echo "$installed" | grep -qx "$n" || die "'$n' is installed; the design forbids it"
done
# shellcheck disable=SC2086
run apk add $pkgs
# An install from before our own compositor (src/cervino-wm.c): labwc goes, and Xwayland with it.
if echo "$installed" | grep -qx labwc; then
	run apk del labwc
	echo "labwc is gone: run user.sh as the login user BEFORE the next login on tty1 (the old ~/.profile starts labwc)"
fi

# --- device manager: libinput and wlroots need udev -------------------------
if ! rc-update show sysinit | awk '{print $1}' | grep -qx udev; then
	say "device manager"
	if [ -n "$chroot" ]; then
		# What "setup-devd udev" does, without starting or stopping services.
		run apk add -q udev-init-scripts-openrc
		for s in hwdrivers mdev; do
			run rc-update -q del "$s" sysinit || true
		done
		for s in udev udev-trigger udev-settle; do
			run rc-update -q add "$s" sysinit
		done
		run rc-update -q add udev-postmount default
	else
		run setup-devd udev
	fi
fi

# --- files ------------------------------------------------------------------
say "files"
backup=/var/backups/cervino/$(date +%Y%m%d-%H%M%S)
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT

# place DEST MODE: install $tmp at DEST, unless DEST is already identical.
place() {
	if [ -f "$1" ] && cmp -s "$tmp" "$1" && [ "$(stat -c %a "$1")" = "$2" ]; then
		return 0
	fi
	if [ -f "$1" ]; then
		echo "replace $1 (original kept in $backup)"
		run mkdir -p "$backup$(dirname "$1")"
		run cp -p "$1" "$backup$1"
	else
		echo "create $1"
	fi
	[ -n "$dry" ] || install -D -m "$2" -o root -g root "$tmp" "$1"
}
# put SRC DEST MODE: render SRC (@user_name@) and place it.
put() {
	sed "s|@user_name@|$user_name|g" "$1" >"$tmp"
	place "$2" "$3"
}

(cd "$here/system" && find . -type f) | while read -r f; do
	f=${f#./}
	case $f in etc/zzz.d/*) mode=755 ;; *) mode=644 ;; esac
	put "$here/system/$f" "/$f" "$mode"
done
put "$here/bin/usb-mount" /usr/local/sbin/usb-mount 755
for f in battery-watch wifi-menu bt-menu sound-menu app-menu theme-toggle cervino-settings idle-lock appimage-sync launcher desktop-menu; do
	put "$here/bin/$f" "/usr/local/bin/$f" 755
done
# The compositor, the bar and the application grid are C programs of our own (src/). The ISO carries
# them compiled (iso/build.sh); without that they are compiled here, and the compiler
# removed again.
compile=
for p in cervino-bar cervino-apps cervino-wm; do
	if [ -f "$here/prebuilt/$p" ]; then
		cp "$here/prebuilt/$p" "$tmp"
		place "/usr/local/bin/$p" 755
	elif [ -f "/usr/local/bin/$p" ] && [ ! "$here/src/$p.c" -nt "/usr/local/bin/$p" ]; then
		: # compiled by an earlier run, source unchanged
	elif [ -n "$chroot" ]; then
		die "no prebuilt/$p on the install media and no network to compile it"
	else
		compile="$compile $p"
	fi
done
if [ -n "$compile" ]; then
	echo "compile$compile"
	build=$(list "$here/src/build.list")
	for p in $build; do
		[ -n "$(apk search -e "$p")" ] || die "not in the repositories: $p"
	done
	# shellcheck disable=SC2086
	plan=$(apk add --simulate $build)
	for n in $never; do
		! echo "$plan" | grep -q "Installing $n (" || die "'$n' would be installed to compile$compile; nothing was changed"
	done
	if [ -z "$dry" ]; then
		# shellcheck disable=SC2086
		apk add -q --virtual .cervino-build $build
		for p in $compile; do
			sh "$here/src/build.sh" "$p" "$tmp" || { apk del -q .cervino-build; die "$p did not compile"; }
			place "/usr/local/bin/$p" 755
		done
		apk del -q .cervino-build
	fi
fi
# WhiteSur icons (GPL-3.0) are not an Alpine package. The ISO carries them packed
# (iso/build.sh); without that icons/whitesur.sh fetches one pinned, checksummed commit
# from GitHub. Unpacked beside the old tree and then swapped, so a failure changes nothing.
i=/usr/share/icons
want=$(sed -n 's|^commit=||p' "$here/icons/whitesur.sh" | cut -c1-40)
if [ "$(cat $i/WhiteSur/.cervino 2>/dev/null)" != "$want" ]; then
	pack=$here/prebuilt/whitesur.tar.gz
	if [ -f "$pack" ]; then
		echo "install $i/WhiteSur from $pack"
	elif [ -n "$chroot" ]; then
		die "no prebuilt/whitesur.tar.gz on the install media and no network to fetch it"
	elif [ -n "$dry" ]; then
		echo "would download the WhiteSur icons from GitHub and install them in $i"
	else
		echo "download the WhiteSur icons from GitHub; install $i/WhiteSur"
		pack=$(mktemp)
		sh "$here/icons/whitesur.sh" "$pack" || { rm -f "$pack"; die "the WhiteSur icons could not be fetched; nothing was changed"; }
	fi
	if [ -z "$dry" ]; then
		rm -rf $i/.cervino-new
		mkdir -p $i/.cervino-new
		tar -xzf "$pack" -C $i/.cervino-new || die "$pack did not unpack"
		[ "$(cat $i/.cervino-new/WhiteSur/.cervino)" = "$want" ] || die "$pack holds another version of the icons"
		rm -rf $i/WhiteSur $i/WhiteSur-dark $i/WhiteSur-light
		mv $i/.cervino-new/WhiteSur $i/.cervino-new/WhiteSur-dark $i/.cervino-new/WhiteSur-light $i/
		rmdir $i/.cervino-new
		[ -f "$here/prebuilt/whitesur.tar.gz" ] || rm -f "$pack"
	fi
fi
# Packages this repository installed once and no longer uses. Removed on every run, and
# only now that the icons above are in place: Papirus was the icon theme before them.
for p in papirus-icon-theme yambar swaybg wlrctl zathura-pdf-mupdf zathura; do
	apk info -e -q "$p" || continue
	echo "remove package $p (no longer used)"
	run apk del -q "$p" || echo "warning: $p is still needed by another package; left installed"
done
rm_old=$i/Conflux
if [ -e "$rm_old" ] || [ -L "$rm_old" ]; then
	echo "remove $rm_old"
	run rm -rf "$rm_old"
fi
[ -n "$dry" ] || udevadm control --reload 2>/dev/null || true # no udevd running yet: rules load at boot

# Lid: the stock acpid handler suspends on lid close only on battery.
handler=/etc/acpi/handler.sh
stock='power-supply-ac || suspend'
always='suspend # Cervino: lid_suspend_on_ac=yes'
if [ -f "$handler" ]; then
	if [ "$lid_suspend_on_ac" = yes ]; then
		sed "s/^\t$stock\$/\t$always/" "$handler" >"$tmp"
	else
		sed "s/^\t$always\$/\t$stock/" "$handler" >"$tmp"
	fi
	place "$handler" "$(stat -c %a "$handler")"
fi

# Wi-Fi belongs to iwd alone: drop wireless stanzas from /etc/network/interfaces
# and the wpa_supplicant service that setup-alpine enables for them.
interfaces=/etc/network/interfaces
if grep -Eq '^(auto|iface|allow-hotplug)[[:space:]]+wl' "$interfaces"; then
	awk 'BEGIN { RS = ""; ORS = "\n\n" } !/(^|\n)(auto|iface|allow-hotplug)[ \t]+wl/' "$interfaces" >"$tmp"
	place "$interfaces" "$(stat -c %a "$interfaces")"
	echo "note: Wi-Fi moved to iwd. Connect again with: iwctl station $wifi_if connect <network>"
fi
if rc-update show | awk '{print $1}' | grep -qx wpa_supplicant; then
	run rc-update -a del wpa_supplicant
fi

# Fewer resident processes (owner's decision, 3 December 2026):
# seatd and iwd each pipe their log through a logger process of their own.
for svc in seatd iwd; do
	conf=/etc/conf.d/$svc
	[ -f "$conf" ] || continue
	{ grep -v '^error_logger=' "$conf"; echo 'error_logger=""'; } >"$tmp"
	place "$conf" "$(stat -c %a "$conf")"
done
# Keep the gettys on tty1 (the session) and tty2 (the way out of a broken session).
sed 's/^tty[3-6]::respawn:/#&/' /etc/inittab >"$tmp"
if ! cmp -s "$tmp" /etc/inittab; then
	place /etc/inittab "$(stat -c %a /etc/inittab)"
	[ -n "$chroot" ] || run kill -HUP 1 # init reads inittab again
fi

# --- groups -----------------------------------------------------------------
say "groups"
for g in $user_groups; do
	id -nG "$user_name" | tr ' ' '\n' | grep -qx "$g" || run addgroup "$user_name" "$g"
done

# --- services ---------------------------------------------------------------
say "services"
for s in dbus seatd iwd bluetooth tlp acpid ntpd zram-init; do
	rc-update show default | awk '{print $1}' | grep -qx "$s" || run rc-update add "$s" default
done

say "done"
[ -n "$chroot" ] || echo "Reboot, log in on tty1 as $user_name, and run: sh $here/user.sh"
