#!/bin/sh
# The installer ISO. Runs inside WSL2 Ubuntu.
#
#   sh vm/iso.sh build   build $VM_DIR/cervino.iso in the running test VM (sh vm/vm.sh run)
#   sh vm/iso.sh test    install from it onto a blank disk without network, boot that, measure
#   sh vm/iso.sh test uefi   the same, booted through OVMF instead of BIOS ("text": without menus)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
VM_DIR=${VM_DIR:-$HOME/cervino-vm}
out=$VM_DIR/cervino.iso
stock=alpine-standard-3.24.4-x86_64.iso
stock_sha256=92e3e4e4c6b8e265a889278de2a633c0f1456ca52820952666ecb395c3d23582
vm() { sh "$here/vm.sh" "$@"; }

case ${1:-} in
build)
	vm push
	vm ssh "set -e
mkdir -p /root/iso && cd /root/iso
[ -f $stock ] || wget -q https://dl-cdn.alpinelinux.org/alpine/v3.24/releases/x86_64/$stock
echo '$stock_sha256  $stock' | sha256sum -c -
apk add -q xorriso abuild
sh /srv/Cervino/iso/build.sh $stock cervino.iso"
	vm ssh 'cat /root/iso/cervino.iso && rm /root/iso/cervino.iso' >"$out" # the VM disk is small
	ls -l "$out"
	;;
test)
	shift
	[ -f "$VM_DIR/password" ] || (umask 077 && tr -dc a-z0-9 </dev/urandom | head -c 12 >"$VM_DIR/password")
	rm -f "$VM_DIR/isotest.qcow2"
	qemu-img create -q -f qcow2 "$VM_DIR/isotest.qcow2" 8G
	python3 "$here/isotest.py" "$out" "$VM_DIR/isotest.qcow2" "$VM_DIR/password" "$VM_DIR/isotest.png" "$@"
	;;
*)
	sed -n '2,6p' "$0" >&2
	exit 2
	;;
esac
