#!/bin/sh
# Build the Cervino installer ISO. Runs as root on Alpine with network access
# (the test VM: sh vm/iso.sh build). Needs xorriso, abuild and openssl.
#
#   sh iso/build.sh STOCK.iso OUT.iso
#
# The stock Alpine "standard" ISO is kept as it is, boot records included. Added:
#   /cervino/repo     every package of packages/*.list with its dependencies, plus
#                         what setup-alpine and setup-disk install; signed index
#   /cervino/src      this repository
#   /cervino/install  the installer (iso/install)
#   /cervino.apkovl.tar.gz   puts "setup-cervino" on the live system's PATH
# The signing key is made for this build; the private half is deleted with the work directory.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
src=$here/..
stock=$(realpath "$1")
out=$(realpath "$(dirname "$2")")/${2##*/}
list() { sed 's/#.*//' "$@" | tr -s ' \t' '\n\n' | sed '/^$/d'; }
die() { echo "build.sh: $*" >&2; exit 1; }

work=$(mktemp -d "${out%/*}/build.XXXXXX") # not /tmp: that is RAM on Alpine
trap 'rm -rf "$work"' EXIT
tree=$work/cervino
arch=$(apk --print-arch)
mkdir -p "$tree/repo/$arch" "$tree/src"

# Every hardware list goes on the ISO; config.sh picks one at install time.
lists=
for f in "$src"/packages/*.list; do
	case ${f##*/} in never.list) ;; *) lists="$lists $f" ;; esac
done
# shellcheck disable=SC2086 # word lists on purpose, here and below
pkgs=$(list $lists)
# What the stock installer adds and the stock ISO does not carry: kernel, a boot loader
# for BIOS and for UEFI, disk tools, and the udev service scripts (setup-devd udev).
installer="alpine-base linux-lts syslinux grub-bios grub-efi dosfstools sfdisk e2fsprogs udev-init-scripts-openrc"
# Firmware sets left off the ISO: Qualcomm ARM machines, server network cards, ARM boards,
# and NVIDIA cards (nouveau). Everything else stays: Wi-Fi, Bluetooth, graphics, sound.
no_firmware="qcom mellanox qed bnx2x cxgb4 liquidio vxge netronome dpaa2 s5p-mfc amlogic amphion cnm nvidia"
# The installer's menus. kbd-bkeymaps and tzdata, which they list, are on the stock ISO.
installer="$installer dialog"

echo "==> fetch packages"
apk update -q
# setup-disk installs only the sets the machine's drivers ask for, and skips a set the
# ISO does not have. It needs linux-firmware-none for a machine that asks for nothing.
firmware=$(apk search -q linux-firmware- | grep '^linux-firmware-' | sort -u)
for n in $no_firmware; do
	echo "$firmware" | grep -qx "linux-firmware-$n" || die "no firmware set '$n' to leave out: check no_firmware"
	firmware=$(echo "$firmware" | grep -vx "linux-firmware-$n")
done
echo "$firmware" | grep -qx linux-firmware-none || die "linux-firmware-none not found"
installer="$installer $firmware"
# shellcheck disable=SC2086
apk fetch -q --recursive -o "$tree/repo/$arch" $pkgs $installer
for n in $(list "$src/packages/never.list"); do
	# shellcheck disable=SC2010 # package file names have no odd characters
	! ls "$tree/repo/$arch" | grep -Eq "^$n-[0-9][^-]*-r[0-9]+\.apk$" || die "'$n' is forbidden and would be on the ISO"
done
for n in $no_firmware; do
	[ -z "$(find "$tree/repo/$arch" -name "linux-firmware-$n-[0-9]*")" ] || die "firmware set '$n' came in as a dependency"
done

echo "==> sign index"
openssl genrsa -out "$work/cervino.rsa" 2048 2>/dev/null
openssl rsa -in "$work/cervino.rsa" -pubout -out "$tree/cervino.rsa.pub" 2>/dev/null
(cd "$tree/repo/$arch" && apk index -q --rewrite-arch "$arch" -o APKINDEX.tar.gz ./*.apk &&
	abuild-sign -q -k "$work/cervino.rsa" -p cervino.rsa.pub APKINDEX.tar.gz)

# ./build.*: this script's own work directory, when OUT.iso is inside the source tree.
tar -C "$src" --exclude=.git --exclude='*.iso' --exclude='./build.*' --exclude=./vm --exclude=./icons --exclude=./docs/*.png -cf - . | tar -C "$tree/src" -xf -
install -m 755 "$here/install" "$tree/install"

# Conflux icon theme (GPL-3.0): not an Alpine package, so one pinned commit comes from
# GitHub, unmodified. Only the theme itself is kept, with its licence and credits;
# install.sh links it into /usr/share/icons.
# shortcut: GitHub makes this archive on request and does not promise the same bytes for
# ever; if the checksum fails with the commit unchanged, check the content and update it.
conflux=c1acd9963761d0a13f10eeccb4a4a4f5483aa86d
echo "==> fetch Conflux icons"
wget -q -O "$work/conflux.tar.gz" "https://github.com/MoshiurRahmanAdib/Conflux-Icon-Theme/archive/$conflux.tar.gz"
echo "4b9db9bd3dcfd29bf519bed39ab00596b22860156efc90387b95b4857f89e8b5  $work/conflux.tar.gz" | sha256sum -c - >/dev/null ||
	die "Conflux download does not match its checksum"
mkdir -p "$tree/src/icons"
tar -C "$work" -xzf "$work/conflux.tar.gz"
mv "$work/Conflux-Icon-Theme-$conflux" "$tree/src/icons/Conflux"
(cd "$tree/src/icons/Conflux" && rm -rf Workspace images preview.png .github .gitignore update.sh CONTRIBUTING.md README.md &&
	find . -name '*.sh' -exec rm {} +) # the *.sh are the author's tools, linked into Workspace
[ -f "$tree/src/icons/Conflux/index.theme" ] && [ -f "$tree/src/icons/Conflux/LICENSE" ] || die "Conflux: unexpected layout"

# Without etc/.default_boot_services the live system would start no services.
ovl=$work/ovl
mkdir -p "$ovl/etc" "$ovl/usr/local/bin"
: >"$ovl/etc/.default_boot_services"
cat >"$ovl/usr/local/bin/setup-cervino" <<'EOS'
#!/bin/sh
for f in /media/*/cervino/install; do
	[ -f "$f" ] && exec sh "$f" "$@"
done
echo "setup-cervino: the install media is not mounted under /media" >&2
exit 1
EOS
chmod 755 "$ovl/usr/local/bin/setup-cervino"
# The stock texts name setup-alpine, which would install plain Alpine. setup-disk copies
# /etc to the new system; install.sh replaces both files there (system/etc).
cat >"$ovl/etc/issue" <<'EOS'
Cervino installer (Alpine Linux, kernel \r)
Log in as root. There is no password.

EOS
cat >"$ovl/etc/motd" <<'EOS'

To install Cervino on this computer, run:

    setup-cervino

It asks every question first, including which disk to erase.

EOS
tar -C "$ovl" -czf "$work/cervino.apkovl.tar.gz" .

echo "==> write $out"
rm -f "$out"
xorriso -indev "$stock" -outdev "$out" -boot_image any replay \
	-map "$tree" /cervino \
	-map "$work/cervino.apkovl.tar.gz" /cervino.apkovl.tar.gz >"$work/xorriso.log" 2>&1 || {
	tail -5 "$work/xorriso.log" >&2
	die "xorriso failed"
}
# Both boot records must have survived.
for platform in BIOS UEFI; do
	xorriso -indev "$out" -report_el_torito plain 2>/dev/null | grep -q "boot img.* $platform " ||
		die "$out has no $platform boot record"
done
echo "packages: $(find "$tree/repo" -name '*.apk' | wc -l), ISO: $(du -m "$out" | cut -f1) MB"
