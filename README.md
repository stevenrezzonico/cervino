# Cervino

Scripts and configuration that take a fresh Alpine Linux `sys` install on x86_64 to a
very light Wayland desktop: a small compositor and a small bar of its own, foot, fuzzel, mako, pipewire, iwd.
No display manager, no elogind, no polkit, no NetworkManager.

The end goal is a distro based on Alpine. For now it is install scripts and an offline installer
ISO ([releases](https://github.com/stevenrezzonico/cervino/releases)), developed and tested in a
QEMU virtual machine. Differences from the design document are in
[docs/DECISIONS.md](docs/DECISIONS.md).

![Desktop with a file manager and a terminal](docs/screenshots/30-desktop.png)

| | |
|---|---|
| ![Application grid](docs/screenshots/38-apps.png) Application grid | ![Settings menu](docs/screenshots/32-settings.png) Settings |
| ![Light mode](docs/screenshots/33-light.png) Light mode | ![Installer: the last question before the disk is erased](docs/screenshots/26-installer-erase.png) Installer |
| ![Application icons in the file manager](docs/screenshots/36-icons.png) WhiteSur icons | ![Settings with the Nimbus Sans font](docs/screenshots/37-font-nimbus.png) Nimbus Sans, the other font |
| ![Launcher](docs/screenshots/31-start-menu.png) Launcher | |
| ![Green accent colour](docs/screenshots/34-accent-green.png) Accent colour, one of six | ![Background picker over a picture background](docs/screenshots/35-background.png) Background picture |

More in [docs/screenshots](docs/screenshots).

## Install from the ISO

Download `cervino.iso` from the [latest release](https://github.com/stevenrezzonico/cervino/releases/latest)
and check it against `cervino.iso.sha256`. Every push to `main` also builds the ISO on GitHub
(Actions, workflow "ISO"; download it from the run's artifacts), and a tag `v*` publishes it as a release. Locally,
`sh vm/iso.sh build` makes `cervino.iso`: the stock Alpine 3.24.4 "standard" ISO, boot
records untouched, plus every package the desktop needs. No network is needed to install.

1. Write the ISO to a USB stick or attach it to a VM, and boot it (BIOS or UEFI). Secure Boot
   must be off: Alpine's boot loader is not signed. Hyper-V Gen2: VM settings, Security.
2. Log in as `root` (no password on the live system).
3. Run `setup-cervino`. Menus ask for keyboard, time zone, computer name, your user name
   and password, and the disk. Arrow keys and Enter; Esc or Cancel on any screen ends the
   installer with nothing written. The last screen asks whether to **erase** the chosen
   disk; its default is Cancel.
4. It then installs Alpine and the desktop on that disk, and offers to restart. Before
   the restart it ejects the ISO or CD, so the computer starts from the disk; for a USB
   stick it asks you to pull it out first. Log in on the first console as your user; the desktop starts by itself.

`setup-cervino --text` skips the menus: Alpine's own `setup-alpine` then asks its questions
(answer `skip` at the mirror question without network, choose `sys` as the disk mode).
The menu installer sets up no SSH server; the text one asks.

The scripts are kept on the installed system in `/usr/local/share/cervino`. The stock
`setup-alpine` is still there for a plain Alpine install.

## Run it on an existing Alpine install

On a fresh Alpine install with the community repository enabled:

1. Edit `config.sh`: login user, keyboard layout, hardware list, Wi-Fi interface, battery name.
2. As root: `sh install.sh --dry-run` to see what would happen, then `sh install.sh`.
3. Reboot. Log in on tty1 as the login user. The desktop starts there once `user.sh` has run; other ttys stay plain shells.
4. As the login user: `sh user.sh`, then log out and in again.

Both scripts are safe to re-run. `install.sh` copies every file it replaces to
`/var/backups/cervino/<timestamp>/`; `user.sh` copies to `~/.cervino-backup/<timestamp>/`.

Wi-Fi and Bluetooth: click their icons in the bar. In a terminal: `iwctl station wlan0 scan`, then
`iwctl station wlan0 connect <network>`; `bluetoothctl`. USB sticks mount under `/media/<name>`; unmount with
`doas usb-mount remove <name>` (for example `sdb1`). Suspend: `doas zzz`. Power off: `doas poweroff`. Restart: `doas reboot`.

## Key bindings

| Keys | Action |
|---|---|
| Super+Space | Launcher (fuzzel): type to filter, arrows or the wheel to move |
| The button at the left of the bar | Every application as a grid of icons over the whole screen. Click one to start it; click beside them or press Esc to close. Arrows and Enter work too; the wheel or Page Down shows the next page |
| Right click on the desktop | Menu: applications, web, files, terminal, settings, lock, suspend, log out, restart, power off |
| Super+Return | Terminal (foot) |
| Super+Q | Close window |
| Super+L | Lock (the screen blinks off for a second, see DECISIONS.md) |
| Alt+Tab, Alt+Shift+Tab | Next, previous window: it comes to the front while Alt is held |
| Super+Left, Super+Right | Window on the left or right half of the screen |
| Super+Up | Maximize, and back |
| Drag a title bar; double click on it | Move the window; maximize, and back |
| The three buttons of a title bar | Red closes, yellow minimizes (the bar's entry brings the window back), green maximizes |
| Drag a window's edge or corner | Resize |
| Super and drag with the left button; with the right button | Move the window from anywhere in it; resize it by the nearest corner |
| Print | Screenshot of the screen to `~/Pictures` |
| Shift+Print | Screenshot of a region to `~/Pictures` |
| Volume up, down, mute | `wpctl` on the default sink, 5% steps, capped at 100% |
| Microphone mute | `wpctl` on the default source |
| Brightness up, down | `brightnessctl`, 5% steps |
| Play/pause, next, previous | `playerctl` on the running player (mpv, Firefox) |

The bar lists the open windows on the left, in the order they were opened, each with an icon
for its application; the focused one is underlined. The clock is at the
far right: the date in numbers, then the time. "Settings" (in the launcher and the right-click menu) moves the bar from the bottom of the screen to the top. A click on a
name focuses that window and brings a minimized one back; a click on the focused one minimizes
it, and a middle click closes it. A click on the Wi-Fi icon opens a
menu of networks (connect, passphrase, disconnect, forget, Wi-Fi off and on); a click on the
Bluetooth icon opens a menu of devices (connect, disconnect, pair, power). On the volume: the
wheel changes it, a click mutes, a right click opens a menu of outputs and inputs. The Wi-Fi icon
shows the signal in four steps, the battery icon the charge in ten, and the Bluetooth icon is
bright while a device is connected. The part under the pointer is highlighted.

Settings is a menu, with one small file per setting in `~/.config/cervino`:

| Row | Choices |
|---|---|
| Appearance | light, dark |
| Accent colour | blue, purple, pink, orange, green, graphite |
| Background | plain colour, or a PNG or JPEG from `~/Pictures` (scaled to cover the screen) |
| Font, Text size | Inter or Nimbus Sans (like Helvetica); small, normal, large |
| Bar | bottom, top |
| Clock, Date | 24 or 12 hours; day/month/year, month/day/year, year-month-day |
| Lock after, Screen off | 1 minute to 1 hour; 30 seconds to 15 minutes after the lock, or never |
| Notifications | on, or "Do not disturb" (critical ones, such as low battery, still show) |
| Mouse speed | five steps |
| Touchpad | tap to click, natural scrolling: each on or off |
| Keyboard layout | as installed, or one of 14 layouts |
| Sound, Displays, Wi-Fi, Bluetooth | open those menus and tools |

Defaults: tap to click and natural scrolling on; the session locks after 5 minutes idle
and the screen turns off 30 seconds later. Suspend locks first.

## Applications

Installed from `packages/apps.list`; each runs only while it is open. Firefox, Mousepad and
wdisplays start the desktop portal over D-Bus the first time, and its three processes stay
until logout.

| Application | For |
|---|---|
| Firefox | web |
| PCManFM | files (terminal: `lf`) |
| mpv | video and audio |
| imv | images |
| Firefox | PDF (it is the default for PDF files) |
| Mousepad | text (terminal: `micro`) |
| Galculator | calculator |
| htop | processes |
| wdisplays | external monitors (terminal: `wlr-randr`) |
| 7zip, unzip | archives |

More pictures are in [docs/screenshots](docs/screenshots).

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
bin/                 usb-mount, battery-watch, wifi-menu, bt-menu, sound-menu, app-menu, theme-toggle, cervino-settings, idle-lock, launcher, appimage-sync, measure.sh, verify.sh
icons/whitesur.sh    fetches and packs the WhiteSur icon theme (see Icons)
src/                 cervino-wm.c: the compositor (on wlroots); cervino-bar.c: the bar and the desktop background, one C program; cervino-apps.c: the application grid; build.sh compiles them
test.sh              self-checks that need no Alpine system
iso/build.sh         builds the installer ISO (on Alpine; vm/iso.sh runs it in the test VM)
iso/install          the installer on the ISO, started by setup-cervino
vm/                  the QEMU test VM (see below)
docs/DECISIONS.md    deviations from the design and their reasons
```

To change the look, edit `theme/palette.sh` and run `user.sh` again. "Appearance" in
Settings (`theme-toggle`) switches between the two palettes in that file. Desktop, bar,
menus, launcher and notifications change at once; applications that are already open keep their
colours until they are started again.

## Checking a machine

- `doas sh bin/measure.sh`: idle memory, process count, disk, largest processes,
  what fills the compositor (its own memory or the graphics driver's), forbidden packages. Run it 60 s after login with nothing open.
- `sh bin/verify.sh`: PASS or FAIL for session bus, audio, Wi-Fi, DNS, Bluetooth,
  brightness, zram, VA-API, and on-demand start of mako and the portal.

### Measured

7 December 2026, release v0.3.0, **QEMU/KVM virtual machine, not a laptop** (2 vCPU, 2 GB RAM,
virtio-gpu without GL, Alpine 3.24.4, `linux-lts` 6.18.66). Installed from the ISO without
network, BIOS boot (`sh vm/iso.sh test`), with the applications of `packages/apps.list`.
`bin/measure.sh` runs 60 s after a tty1 login:

```
== idle memory (free -m, 'used'; target about 143 MB, acceptable 120-175)
173 MB used of 1972 MB

== resident processes, kernel threads excluded (target about 24)
23
acpid bluetoothd cervino-bar crond dbus-daemonx2 dbus-run-sessio getty init iwd labwc loginx2 ntpd
pipewire pipewire-pulse seatd shx2 swayidle syslogd udevd wireplumber

== ten largest processes by PSS
  154.3 MB  labwc
    9.2 MB  wireplumber
    4.4 MB  cervino-bar
    3.7 MB  pipewire
    2.1 MB  pipewire-pulse
    2.0 MB  udevd
    1.4 MB  bluetoothd
    1.3 MB  iwd
    0.4 MB  swayidle
    0.4 MB  dbus-daemon

== labwc by mapped file, 1 MB and above
   62.9 MB  /usr/lib/libLLVM.so.22.1
   59.1 MB  (not a file)
   12.4 MB  /usr/lib/libgallium-26.1.6.so
    2.4 MB  /usr/lib/librsvg-2.so.2.62.3
    1.9 MB  /usr/lib/libstdc++.so.6.0.34
    1.7 MB  /usr/share/fonts/inter/Inter.ttc
    1.0 MB  /usr/lib/libwlroots-0.20.so

== disk used by the system (target 1.1-1.4 GB)
/: 1283 MB
/boot: 39 MB
total: 1322 MB

== never-install packages
none present
```

The same ISO with UEFI boot (OVMF): **155 MB** idle, **23** processes, **1345 MB** on disk.

Since then (WhiteSur icons in place of Papirus, zathura removed, Nimbus Sans added), same test:
**166 MB**, 23 processes, **1265 MB** with BIOS boot; **162 MB**, 23 processes, **1288 MB** with UEFI.

With `cervino-wm`, our own compositor, in place of labwc (branch `cervino-wm`, 7 December 2026), same test:
**155 MB**, 23 processes, **1262 MB** with BIOS boot; **148 MB**, 23 processes, **1285 MB** with UEFI. The compositor
itself is 135 and 133 MB (labwc: 154 MB), of which 63 MB are LLVM and 12 MB Mesa. Started alone on the screen with one
terminal, `cervino-wm` took 117 to 127 MB over four starts and tinywl, the smallest wlroots compositor there is, 122 MB:
what is left is the software renderer, not the compositor. The listing above is still the labwc one.

How to read it:

- **Memory.** Of labwc's 154 MB, 75 MB are LLVM and Mesa's software OpenGL (llvmpipe), because the
  VM has no GPU. A laptop GPU driver will give another figure; measure it there. The idle total
  differs between boots of one install (155 to 180 MB seen); within one boot it does not move. The
  cause is not found, and it is in no process.
- **Bar and background.** `cervino-bar` (4.4 MB) stands in for yambar and swaybg (8.2 and 2.7 MB).
  A background picture adds about 5 MB to labwc at 1280x800; the plain colour adds nothing.
- **wireplumber** runs without its libcamera monitor: 9.2 MB in place of 37.3 MB.
- **Processes.** 23 counted. Two `sh` and one `login` belong to the measurement and one `getty` to
  the serial console the test installs over. An install through the ISO's menus has no `sshd`.
- **Disk.** 1322 MB with the applications and the firmware the VM asks for; a laptop's hardware
  list will change it.
- `bin/verify.sh` in the VM: 14 checks pass. Brightness and VA-API fail (no such hardware);
  Wi-Fi and DNS fail in the ISO test, which has no network.

### Enabled services

After `install.sh` on a fresh `sys` install. "Design" names the part of the design that needs it.

| Service | Runlevel | Needed for |
|---|---|---|
| devfs, dmesg | sysinit | Alpine base: `/dev`, kernel log level |
| udev, udev-trigger, udev-settle | sysinit | Design: eudev, required by libinput and wlroots |
| udev-postmount | default | eudev: saves rules that were generated before `/` was writable |
| bootmisc, hostname, modules, sysctl, seedrng, hwclock, loadkmap | boot | Alpine base |
| swap | boot | Alpine base: the disk swap partition that `setup-disk` made |
| syslog | boot | Alpine base; `usb-mount`, acpid and zzz log through it |
| networking | boot | Design: Ethernet by busybox udhcpc from `/etc/network/interfaces` |
| dbus | default | Design: system bus for iwd and BlueZ |
| seatd | default | Design: seat for the compositor without elogind |
| iwd | default | Design: Wi-Fi |
| bluetooth | default | Design: BlueZ |
| tlp | default | Design: power saving (runs once, leaves no process) |
| acpid | default | Design: lid and power button |
| ntpd | default | Design: busybox ntpd |
| zram-init | default | Design: zstd swap, half of RAM |
| killprocs, mount-ro, savecache | shutdown | Alpine base |
| crond | default | **Not in the design.** Nothing is scheduled. Enabled by `setup-alpine`. |
| sshd | default | **Not in the design.** Chosen in `setup-alpine`; the test VM is driven through it. An install through the ISO's menus has no sshd. |

### Manual checklist (needs a person at a real laptop)

- [ ] Press Super+L and touch nothing: after a one-second blink the lock screen hides the desktop.
- [ ] Run `swaylock` from a terminal and touch nothing: is the desktop hidden at once? (In the VM
      it stayed readable until the next key press; see Open risks in DECISIONS.md.)
- [ ] Wrong password stays locked; right password unlocks. Keep a second tty logged in as the way out.
- [ ] Close the lid on battery: suspends, and resume shows the lock screen, not the desktop.
- [ ] Volume, mute, microphone-mute and brightness keys work, and the bar follows.
- [ ] Touchpad: tap clicks, two-finger scroll moves content the natural way.
- [ ] USB stick (vfat, exfat, ntfs, ext4) appears under `/media`, and `doas usb-mount remove` releases it.
- [ ] Bluetooth headset pairs with `bluetoothctl` and plays audio.
- [ ] Screen sharing works in Firefox (a WebRTC test page).
- [ ] `about:support` in Firefox shows hardware video decoding.
- [ ] Unplug the charger below 15%: a notification appears within two minutes.

## Test VM

The VM runs under QEMU with KVM inside WSL2 Ubuntu. Its disk and SSH key live in
`~/cervino-vm` inside WSL, not in this repository.

```
sh vm/vm.sh create      unattended Alpine install into a read-only base image
sh vm/vm.sh reset       back to the fresh install
sh vm/vm.sh run [gui]   boot (keep this running; gui opens a window)
sh vm/vm.sh push        copy the repository to /srv/Cervino in the VM
sh vm/vm.sh ssh [cmd]   root shell or command
sh vm/vm.sh type 'tester\n'      type on the VM keyboard
sh vm/vm.sh shot /tmp/s.png      screenshot
sh vm/iso.sh build      build ~/cervino-vm/cervino.iso in the running VM
sh vm/iso.sh test       install from the ISO onto a blank disk without network, boot it, measure
sh vm/iso.sh test uefi  the same through UEFI firmware (Ubuntu package ovmf)
```

The VM has a sound card, a USB controller for hot-plugged test sticks, and
`mac80211_hwsim` for simulated Wi-Fi. It has no battery, backlight, lid or GPU.

## AppImages

Put a `*.AppImage` file into `~/Applications`. It appears in the launcher and in the
right-click application list the next time either opens, and disappears when the file is
deleted. Use letters, digits, spaces and `. _ + -` in the file name.

Many AppImages will not start: they are built for glibc and Alpine uses musl. `gcompat`
covers simple programs only. An AppImage is a downloaded program that runs with all your
rights; `~/Applications` marks every one in it as executable, so put only trusted ones there.

## Icons

The launcher and the file manager use [WhiteSur](https://github.com/vinceliuice/WhiteSur-icon-theme)
(GPL-3.0, by vinceliuice): `WhiteSur-dark` in dark mode, `WhiteSur-light` in light mode, about
100 MB. It is not an Alpine package. `icons/whitesur.sh` fetches one pinned commit from GitHub,
checks it against a checksum and packs it; the ISO carries that archive, so an install from the
ISO needs no network. `install.sh` on an existing Alpine install downloads it once. The icons
that carry Apple's logo are left out. Adwaita stays installed as the fallback.

A few pictures are this repository's own, in `home/.local/share/icons/Cervino`, the icon theme
GTK and the launcher are set to; it takes everything else from WhiteSur:

- the file manager, Settings, the image viewer and the application folder, where WhiteSur
  imitates Apple's icons, and Micro, which it lacks;
- the toolbar arrows of the GTK applications (back, forward, up, go), drawn in the text colour.

## Fonts

Inter for the desktop, DejaVu Sans Mono for the terminal. "Font" in Settings switches the
desktop to Nimbus Sans, a free look-alike of Helvetica (`font-urw-base35`).
