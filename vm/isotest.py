#!/usr/bin/env python3
"""Install from the Cervino ISO in QEMU without network, then boot the disk and measure.

usage: isotest.py ISO DISK PASSWORDFILE SHOT.png [uefi]

With "uefi" the VM boots through OVMF (Ubuntu package ovmf) instead of SeaBIOS.

The install runs on the ISO's serial console. The installed system has none: there the
logins are typed through the QEMU monitor and the commands print to ttyS0.
"""
import os
import re
import select
import subprocess
import sys
import time

iso, disk, pwfile, shot = sys.argv[1:5]
here = os.path.dirname(os.path.abspath(__file__))
password = open(pwfile).read().strip()
sock = disk + ".monitor"
share = "/usr/local/share/cervino"
firmware = []
flags = sys.argv[5:]  # "uefi": boot through OVMF; "text": setup-cervino --text, no menus
if "uefi" in flags:
    nvram = disk + ".vars"  # the boot entries the installer writes must survive the reboot
    subprocess.run(["cp", "/usr/share/OVMF/OVMF_VARS_4M.fd", nvram], check=True)
    firmware = ["-machine", "q35",
                "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
                "-drive", f"if=pflash,format=raw,file={nvram}"]

# setup-alpine's questions, answered in whatever order they come.
ANSWERS = [
    (rb"Enter system hostname[^\n]*\] ", "cervino"),
    (rb"Which one do you want to initialize\?[^\n]*\] ", ""),
    (rb"Ip address for eth0\?[^\n]*\] ", ""),
    (rb"manual network configuration\?[^\n]*\] ", ""),
    (rb"DNS domain name\?[^\n]*\) ", ""),  # asked when no interface uses DHCP
    (rb"DNS nameserver\(s\)\? ", ""),
    (rb"New password: ", password),
    (rb"Retype password: ", password),
    (rb"Which timezone[^\n]*\] ", ""),
    (rb"HTTP/FTP proxy URL\?[^\n]*\] ", ""),
    (rb"Which NTP client to run\?[^\n]*\] ", ""),
    (rb"Enter mirror number or URL:[^\n]*\] ", "skip"),
    (rb"Setup a user\?[^\n]*\] ", "tester"),
    (rb"Full name for user tester[^\n]*\] ", ""),
    (rb"Enter ssh key or URL for tester[^\n]*\] ", ""),
    (rb"Which ssh server\?[^\n]*\] ", ""),
    (rb"Allow root ssh login\?[^\n]*\] ", ""),
    (rb"Which disk\(s\) would you like to use\?[^\n]*\] ", "vda"),
    (rb"How would you like to use it\?[^\n]*\] ", "sys"),
    (rb"Erase the above disk\(s\) and continue\?[^\n]*\] ", "y"),  # the test disk only
]


def boot(*media):
    return subprocess.Popen(
        ["qemu-system-x86_64", "-enable-kvm", "-cpu", "host", "-m", "2048", "-smp", "2", *firmware,
         "-drive", f"file={disk},if=virtio,format=qcow2", "-nic", "none",
         "-device", "virtio-vga", "-display", "none",
         "-audiodev", "none,id=snd", "-device", "intel-hda", "-device", "hda-duplex,audiodev=snd",
         "-serial", "stdio", "-monitor", f"unix:{sock},server=on,wait=off", *media],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def mon(*args):
    subprocess.run([sys.executable, os.path.join(here, "mon.py"), *args], check=True)


def keys(text):
    mon("--type", sock, text)


def send(qemu, line):
    qemu.stdin.write(line.encode() + b"\n")
    qemu.stdin.flush()


def read(qemu, seconds):
    """Return what the serial port prints within `seconds`, echoing it."""
    fd = qemu.stdout.fileno()
    if not select.select([fd], [], [], seconds)[0]:
        return b""
    data = os.read(fd, 65536)
    sys.stdout.buffer.write(data)
    sys.stdout.buffer.flush()
    return data


def until(qemu, pattern, timeout, answers=()):
    """Read until `pattern`; type the answer to each question that shows up on the way."""
    buf = b""
    end = time.time() + timeout
    while time.time() < end:
        buf += read(qemu, 1)
        if re.search(pattern, buf):
            return
        for question, answer in answers:
            m = re.search(question, buf)
            if m:
                buf = buf[m.end():]
                time.sleep(0.5)
                send(qemu, answer)
                break
    qemu.kill()
    sys.exit(f"\nisotest.py: no {pattern!r} within {timeout}s")


def login(qemu, command, marker):
    """Log in as root on the current tty and run `command`; retry until the system has booted."""
    for _ in range(12):
        time.sleep(10)
        keys("root\n")
        time.sleep(2)
        keys(password + "\n")
        time.sleep(2)
        keys(command + "\n")
        buf = b""
        for _ in range(10):
            buf += read(qemu, 1)
            if re.search(marker, buf):
                return
    qemu.kill()
    sys.exit(f"\nisotest.py: {command!r} never printed {marker!r}")


# 1. Install, offline.
qemu = boot("-cdrom", iso, "-boot", "d")
until(qemu, rb"login: ", 180)
send(qemu, "root")  # the live root has no password
until(qemu, rb":~# ", 30)
# setup-alpine asks for the keyboard only on a real console, not on this serial one.
# gb keeps letters and digits where us has them, so the typed test password still works.
if "text" in flags:
    send(qemu, "setup-keymap gb gb")
    until(qemu, rb":~# ", 30)
    send(qemu, "setup-cervino --text")
    until(qemu, rb"Done\. Remove the install media|setup-cervino: ", 1500, ANSWERS)
    until(qemu, rb":~# ", 30)
    send(qemu, "poweroff")
else:
    # The menus, one screen per entry. They redraw only what changed, so the screens
    # cannot be told apart by their text: wait a fixed time after each key instead.
    send(qemu, "setup-cervino")
    time.sleep(15)  # installs dialog from the ISO
    for typed in ("g", "\r", "\r",  # keyboard: g moves to gb, Enter takes it, Enter for its variant
                  "\r", "z", "\r",  # time zone: Europe, a city with z
                  "\r",             # computer name: the default
                  "tester\r", password + "\r", password + "\r",
                  "\r",             # same password for root: yes
                  "\r",             # the only disk
                  "\t", "\r"):      # erase: the default is Cancel, so move to the other button
        qemu.stdin.write(typed.encode())
        qemu.stdin.flush()
        time.sleep(2)
    until(qemu, rb"Restart now|Installation failed|Installation cancelled|setup-cervino: ", 1500)
    qemu.stdin.write(b"\r")  # restart now: the installer must eject the ISO first
    qemu.stdin.flush()
    # QEMU closes the drive tray again at a reset, so this VM would boot the ISO once
    # more: catch the open tray before the reset, then stop the VM.
    until(qemu, rb"Letting go of the install media", 60)
    for _ in range(60):
        drives = subprocess.run([sys.executable, os.path.join(here, "mon.py"), sock, "info block"],
                                capture_output=True, text=True).stdout
        if "tray open" in drives:
            break
        time.sleep(0.2)
    else:
        qemu.kill()
        sys.exit("\nisotest.py: the installer did not open the drive tray")
    print("\nisotest.py: tray open after 'Restart now'")
    mon(sock, "quit")
qemu.wait(120)

# 2. Boot the disk, log in on tty1 (labwc starts), idle, then measure from tty2.
qemu = boot()
time.sleep(30)
keys("tester\n")
time.sleep(2)
keys(password + "\n")
time.sleep(70)
mon(sock, f"screendump {shot} -f png", "sendkey ctrl-alt-f2")
login(qemu,
      # Typed on a gb console with us key codes: no double quote, it is on another key there.
      f"(sh {share}/bin/measure.sh; su tester -c 'sh {share}/bin/verify.sh'; "
      "cat /etc/apk/repositories; ls /etc/apk/keys /etc/cervino-installer; "
      f"grep kb_layout= {share}/config.sh; grep XKB /home/tester/.config/labwc/environment; "
      "ls -ld /usr/share/icons/Conflux /usr/share/icons/Conflux/apps*; ls /usr/share/icons/Conflux; "
      "grep icon-theme /home/tester/.config/fuzzel/fuzzel.ini; ls -l /dev/fuse; apk info -e gcompat fuse; echo ISOTEST-END) >/dev/ttyS0 2>&1",
      rb"== idle memory")
until(qemu, rb"ISOTEST-END", 180)
keys("poweroff\n")
qemu.wait(120)
