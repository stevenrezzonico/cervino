# AlpineBased

Scripts and configuration that take a fresh Alpine Linux `sys` install on x86_64 to a
very light Wayland desktop: labwc, yambar, foot, fuzzel, mako, pipewire, iwd.
No display manager, no elogind, no polkit, no NetworkManager.

The end goal is a distro based on Alpine. For now it is install scripts, developed
and tested in a QEMU virtual machine. Differences from the design document are in
[docs/DECISIONS.md](docs/DECISIONS.md).

![Desktop](docs/windows.png)

## Run it

On a fresh Alpine install with the community repository enabled:

1. Edit `config.sh`: login user, keyboard layout, hardware list, Wi-Fi interface, battery name.
2. As root: `sh install.sh --dry-run` to see what would happen, then `sh install.sh`.
3. Reboot. Log in on tty1 as the login user. labwc starts; other ttys stay plain shells.
4. As the login user: `sh user.sh`, then log out and in again.

Both scripts are safe to re-run. `install.sh` copies every file it replaces to
`/var/backups/alpinebased/<timestamp>/`; `user.sh` copies to `~/.alpinebased-backup/<timestamp>/`.

Wi-Fi: `iwctl station wlan0 scan`, then `iwctl station wlan0 connect <network>`.
Bluetooth: `bluetoothctl`. USB sticks mount under `/media/<name>`; unmount with
`doas usb-mount remove <name>` (for example `sdb1`). Suspend: `doas zzz`.

## Key bindings

| Keys | Action |
|---|---|
| Super+Space | Launcher (fuzzel) |
| Super+Return | Terminal (foot) |
| Super+Q | Close window |
| Super+L | Lock (swaylock) |
| Alt+Tab, Alt+Shift+Tab | Window switcher |
| Print | Screenshot of the screen to `~/Pictures` |
| Shift+Print | Screenshot of a region to `~/Pictures` |
| Volume up, down, mute | `wpctl` on the default sink, 5% steps, capped at 100% |
| Microphone mute | `wpctl` on the default source |
| Brightness up, down | `brightnessctl`, 5% steps |

Touchpad: tap to click and natural scrolling. The session locks after 5 minutes idle
and the screen turns off 30 seconds later. Suspend locks first.

## Layout

```
config.sh            site settings
install.sh           root part: packages, services, files under /etc
user.sh              user part: files under ~/.config
packages/            one list per layer; hw-<name>.list per machine; never.list
system/              files for /etc, mirroring their paths
home/                templates for ~, mirroring their paths
theme/palette.sh     the palette and fonts: the only place a colour is written
theme/render.sh      renders home/ templates and the window buttons from the palette
bin/                 usb-mount, battery-watch, measure.sh, verify.sh
test.sh              self-checks that need no Alpine system
vm/                  the QEMU test VM (see below)
docs/DECISIONS.md    deviations from the design and their reasons
```

To change the look, edit `theme/palette.sh` and run `user.sh` again.

## Checking a machine

- `doas sh bin/measure.sh`: idle memory, process count, disk, largest processes,
  forbidden packages. Run it 60 s after login with nothing open.
- `sh bin/verify.sh`: PASS or FAIL for session bus, audio, Wi-Fi, DNS, Bluetooth,
  brightness, zram, VA-API, and on-demand start of mako, the portal and Xwayland.

### Manual checklist (needs a person at a real laptop)

- [ ] Press Super+L and touch nothing: the desktop must be hidden at once. (In the VM it
      stayed visible until the next key press; see Open risks in DECISIONS.md.)
- [ ] Wrong password stays locked; right password unlocks. Keep a second tty logged in as the way out.
- [ ] Close the lid on battery: suspends, and resume shows the lock screen.
- [ ] Volume, mute, microphone-mute and brightness keys work, and the bar follows.
- [ ] USB stick (vfat, exfat, ntfs, ext4) appears under `/media`, and `doas usb-mount remove` releases it.
- [ ] Bluetooth headset pairs with `bluetoothctl` and plays audio.
- [ ] Screen sharing works in Firefox (a WebRTC test page).
- [ ] `about:support` in Firefox shows hardware video decoding.
- [ ] Unplug the charger below 15%: a notification appears within two minutes.

## Test VM

The VM runs under QEMU with KVM inside WSL2 Ubuntu. Its disk and SSH key live in
`~/alpinebased-vm` inside WSL, not in this repository.

```
sh vm/vm.sh create      unattended Alpine install into a read-only base image
sh vm/vm.sh reset       back to the fresh install
sh vm/vm.sh run [gui]   boot (keep this running; gui opens a window)
sh vm/vm.sh push        copy the repository to /srv/AlpineBased in the VM
sh vm/vm.sh ssh [cmd]   root shell or command
sh vm/vm.sh type 'tester\n'      type on the VM keyboard
sh vm/vm.sh shot /tmp/s.png      screenshot
```

The VM has a sound card, a USB controller for hot-plugged test sticks, and
`mac80211_hwsim` for simulated Wi-Fi. It has no battery, backlight, lid or GPU.
