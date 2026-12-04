# Decisions

Every place where what was built differs from the design document, and why.
Checked on Alpine 3.24.4 (`linux-lts` 6.18.66) in the QEMU test VM, 3 December 2026.

## Scope

| Design | Built | Reason |
|---|---|---|
| Runs on the target laptop | Developed and tested in a QEMU/KVM VM under WSL2 (`vm/`) | Owner's decision: test environment first, with a distro as the end goal. No laptop hardware output was given. |
| Hardware list derived from `lspci`, `lsusb`, `dmesg` | Only `packages/hw-vm.list`, which is empty | No real hardware yet. The file explains how to write `hw-<name>.list`. Firmware, microcode and the VA-API driver are therefore not installed anywhere so far. |
| Answers to user name, layout, time zone, lid | Defaults in `config.sh`: `tester`, `us`, lid stock | Owner said "use defaults". |

## Layout

| Design | Built | Reason |
|---|---|---|
| No `config.sh` | `config.sh` at the root | A distro needs its site settings in one place, not spread over scripts. |
| Time zone asked for | Not in `config.sh` | `setup-alpine` already sets time zone and console keymap. The scripts set only the Wayland layout (`kb_layout`). |
| — | `test.sh`, `vm/`, `packages/never.list` | Self-checks, the test VM, and one list of forbidden packages shared by `install.sh` and `bin/measure.sh`. |
| `system/` mirrors `/usr/local` | `bin/usb-mount` and `bin/battery-watch` are installed from `bin/` | The design lists them under `bin/`. `install.sh` copies them to `/usr/local/sbin` and `/usr/local/bin`. |

## Packages

| Design | Built | Reason |
|---|---|---|
| Never install `pulseaudio` | `pulseaudio-utils` and `libpulse` are installed | `pipewire-pulse` depends on them. They are the `pactl` client and the client library, not the daemon; package `pulseaudio` itself is absent. `pipewire-pulse` also *provides* the name `pulseaudio`, so the checks compare exact installed package names. Accepted by the owner on 3 December 2026. |
| `swaylock`: choose PAM or shadow build | `swaylock-shadow` | It is setgid `shadow` (not setuid root) and needs no PAM stack. The PAM build would pull in `linux-pam`. |
| `linux-lts` | Not installed by `install.sh`; it warns if missing | Installing a kernel rewrites the bootloader configuration, which the ground rules forbid. The standard ISO installs `linux-lts` anyway. |
| `sof-firmware` in the audio layer | Kept there, installed everywhere | As designed, although it is hardware-specific (Intel). Candidate to move to a hardware list. |

## Configuration

| Design | Built | Reason |
|---|---|---|
| labwc `themerc` | `~/.local/share/themes/Cervino/labwc/themerc`, named in `rc.xml` | labwc loads button icons only from a theme directory. The files are rendered, not a theme package. |
| `ok`, `warn`, `critical` are status only | Also used for the three window buttons | Owner asked for round coloured buttons on 3 December 2026. Hover shows a glyph on one button only, and there is no pressed state: labwc supports neither. |
| foot `[colors]` | `[colors-dark]` | foot 1.27 renamed the section. |
| foot 16 colours derived from the palette | Magenta, cyan, dim and the bright set are computed by `mix` in `theme/palette.sh` | The palette has no such tokens; mixing existing ones avoids hand-picked colours. |
| Bar shows Wi-Fi | Matched by interface name (`wifi_if=wlan0`) | yambar 1.11's network module exposes no interface type. |
| Battery in the bar | Shows `0%` in red when `/sys/class/power_supply/BAT0` is missing | yambar's battery module exits and leaves its initial value. Only seen on machines without a battery (the VM). |
| doas: passwordless `umount` of paths under `/media` | Passwordless `usb-mount` (`doas usb-mount remove sdb1`) | doas matches arguments exactly and cannot express "any path under /media". The script checks the device itself (USB, filesystem, allow-list), so allowing the whole script is safe. |
| Screenshots | Saved as `~/Pictures/<timestamp>.png` | grim's default is the compositor's working directory. |
| autostart only | Also `~/.config/labwc/shutdown` | Without it, logging out left `wireplumber` and `battery-watch` running, and each login added a copy. |
| `/etc/network/interfaces` must not manage Wi-Fi | `install.sh` removes `wl*` stanzas and disables `wpa_supplicant` | A laptop installed over Wi-Fi by `setup-alpine` has both. The passphrase must be entered again with `iwctl`. |
| Super+L starts the locker | Super+L runs `swaylock -f`, then `wlopm --off`, `sleep 1`, `wlopm --on` | See Open risks. The off and on forces a repaint so the lock screen replaces the stale frame. |
| Bar: clock, Wi-Fi, volume, battery | Also the open windows on the left; a click focuses one. New package `wlrctl` (34 KiB, runs only on a click) | Owner asked for it on 4 December 2026. It is a window list inside the bar, not a dock. Windows are matched by application ID only, because yambar runs the click command without a shell and splits it at spaces. |
| Launch by keyboard only | A launcher button at the left of the bar (opens fuzzel) and a right-click desktop menu (`menu.xml`) with an application list from `bin/app-menu` | Owner asked for a start-like menu and a right-click application list. `labwc-menu-generator` is not in Alpine 3.24 main or community, so the list comes from a 30-line script that reads the same `.desktop` files as fuzzel. No package, no resident process. The list is flat, without categories or icons. "Suspend" uses the existing passwordless `doas zzz`; "Power off" and "Restart" use two more passwordless doas rules, `poweroff` and `reboot` without arguments, which the owner approved on 4 December 2026 (the design allows exactly two rules; there are now four). |
| One dark palette | A second, light palette in `theme/palette.sh` and `bin/theme-toggle` ("Appearance" in Settings) | Owner asked for it on 4 December 2026. The mode is one word in `~/.config/cervino/mode`; the toggle renders the templates again and reloads labwc, the bar, the wallpaper and mako. No daemon: running applications are not told, so open terminals, GTK applications and Firefox change only when started again. New token `on_accent` (white) for text on the accent colour. Each switch leaves a backup directory in `~/.cervino-backup`. |
| Built by hand in the test VM | `.github/workflows/iso.yml` builds the ISO in an `alpine:3.24` container on every push to `main` and publishes a release on a tag `v*` | Owner asked for a public repository with an automatic build on 4 December 2026. The ISO from GitHub is not install-tested there: the QEMU tests need KVM and run only locally. |
| Never install `gcompat` | `gcompat` (87 KiB) and `fuse` (289 KiB, FUSE 2) are installed, the `fuse` module is loaded at boot, and `bin/appimage-sync` lists the AppImages of `~/Applications` in the launcher and the right-click list | Owner asked for an AppImage launcher and allowed both packages on 4 December 2026, after being told that AppImages need glibc. No daemon: the list is refreshed when the launcher or the menu opens (`bin/launcher` wraps fuzzel for that). Limits: `gcompat` runs simple glibc programs only, so many AppImages will not start; entries use one generic icon; file names with characters outside letters, digits, space and `. _ + -` are skipped. `fuse` brings a setuid `fusermount`. Tested with a stand-in file only, not with a real AppImage. |
| No settings tool | `bin/cervino-settings`: an own fuzzel menu, in the launcher as "Settings" and in the right-click menu. Rows: appearance (dark, light), bar (top, bottom), lock after (1 minute to 1 hour), mouse speed (five steps), and links to the display, Wi-Fi and Bluetooth tools | Owner asked for a small settings app on 4 December 2026, with more settings to come. The forbidden settings tools are packages (`nwg-look`, `lxappearance`); this is 70 lines of shell, no package, and it runs only while open. Each setting is one file in `~/.config/cervino`. swayidle now starts through `bin/idle-lock`, which reads the lock time and becomes swayidle (no extra process). There is no "never lock" choice: nobody asked for one, and one hour is the longest time offered. Mouse speed is libinput's `pointerSpeed` for mice and touchpads alike. |
| Clock in the centre of the bar: `Fri 4 Dec 14:27` | Clock at the far right: `04/12/2026 14:27` (date first, at the owner's later request). "Bar" in Settings (`theme-toggle bar`, state in `~/.config/cervino/bar`) | Owner asked for both on 4 December 2026: with many windows open, their titles ran over the centred clock. |
| Wi-Fi by `iwctl`, Bluetooth by `bluetoothctl` | Also `bin/wifi-menu` and `bin/bt-menu`: fuzzel menus in front of those two commands, opened from bar icons | Owner asked for them on 4 December 2026. No new package and no resident process. The Wi-Fi passphrase is passed to `iwctl --passphrase` as an argument, so other local users could read it from the process list for a moment; `iwctl` offers no other way without a terminal. The Wi-Fi menu was tested with simulated radios. The Bluetooth menu was tested only up to "No Bluetooth adapter found": pairing, connecting and power are untested. |
| Applications: Firefox, foot, lf | Also `packages/apps.list`: imv, mpv (+ mpv-mpris), zathura (+ mupdf), pcmanfm, galculator, mousepad, micro, htop, 7zip, unzip, playerctl, wlr-randr, wdisplays | Owner chose them on 4 December 2026. Checked by opening and closing each one in the VM: none leaves a process of its own. Mousepad and wdisplays, like Firefox, activate the desktop portal over D-Bus; `xdg-desktop-portal`, its backend and `xdg-permission-store` then stay until logout, as the design intends for the portal. About 140 MB of disk: 1228 MB in total, inside the budget. No forbidden package comes in as a dependency (`install.sh` checks). |
| Display driver left to the kernel | `/etc/modprobe.d/cervino-hyperv.conf` blacklists `hyperv_fb`; the ISO installer then rebuilds the initramfs | On Hyper-V the old framebuffer driver took the display before `hyperv_drm`, so labwc found no GPU. Found and fixed by hand on the owner's Hyper-V Gen1 VM on 4 December 2026; the scripted form is tested only in QEMU, where it must change nothing. On an existing install with the `kms` initramfs feature, run `mkinitfs` once after `install.sh`. |
| GTK defaults | `NO_AT_BRIDGE=1` and `GTK_A11Y=none` in labwc's `environment` | Otherwise the first GTK application starts the accessibility bus (`at-spi-bus-launcher`, `at-spi2-registryd`, a second `dbus-daemon`), which stays until logout. No screen reader is installed. Anyone who installs one (Orca) must remove these two lines. |
| No theme package | `papirus-icon-theme` (community) for the launcher and the GTK applications, `Papirus-Dark` or `Papirus-Light` by mode. `install.sh` deletes most of the package's files after `apk add`: the ePapirus themes, every size of the main theme except 16, 24 and 48 pixels, the application icons of the 16 and 24 pixel sizes, and the 22 pixel size of the dark and light sets | Owner chose Papirus, trimmed, on 4 December 2026, in place of the Conflux theme the ISO carried from GitHub until v0.2.0 (so the ISO build needs only Alpine's repositories again). Icon data only: no daemon, no settings tool. Measured in the VM: 285 MB as packaged, 96 MB after the trim. The icons are SVG, so the sizes kept are scaled for the others. Consequences: `apk` still lists the deleted files as the package's, and `apk upgrade` or `apk fix` of the package restores them until `install.sh` runs again; an application that asks for a removed size gets a scaled icon. |
| Launcher opens in the centre | From the bar button it opens in the corner next to the button (`--anchor`); Super+Space still opens it in the centre | Owner asked for a start-menu feel on 4 December 2026. |
| GTK applications look as GTK ships them | `gtk-3.0/gtk.css` and `gtk-decoration-layout`: applications that draw their own title bar (GTK header bars, for example wdisplays) get the colours and the three round buttons of labwc's title bar | Owner noticed on 4 December 2026 that such windows did not match. A style file only: no package, no process. The same file puts all GTK applications into the palette (surfaces, accent for selections, flat rounded buttons and entries, menus, scroll bars): the owner found on 4 December 2026 that PCManFM did not match the theme, and it stays as the lightest graphical file manager in Alpine. Colours and shapes only: the applications keep their layout and menu bars. |
| Bar: window titles, a click focuses by application | Each entry has an icon for its application (a fixed list in the yambar config; others get a plain window) and a title cut at 18 characters. A click runs `bin/win-focus`, which matches application and title, the unfocused window first | Owner reported on 4 December 2026 that with two windows of one application the click always took the first. Limits: wlrctl knows a window by application, title and state only, so three or more windows with one title stay ambiguous; a title with two spaces in a row does not survive yambar's command splitting, and the click falls back to the application's first window (seen in the VM; an apostrophe in the title works); yambar keeps the windows in opening order, so windows of one application are not grouped. |
| Key bindings as listed | plus Super+Left, Super+Right (half screen) and Super+Up (maximize) | labwc actions, no process. Added on 4 December 2026 as a convenience. |
| Galculator as packaged | `~/.config/galculator/galculator.conf` sets the display colours from the palette | Its display colours are in its own settings file, out of reach of `gtk.css`: black digits on the dark display. The file holds only the colours; Galculator fills in the rest. Limit: every `user.sh` run (a change in Settings too) writes the file again, so changes made in Galculator's own preferences are lost. |
| No theme of our own for icons | `~/.local/share/icons/Cervino`: ten small arrow pictures (back, forward, up, go) in the text colour, set as the GTK icon theme, which inherits Papirus for everything else | Owner noticed on 4 December 2026 that the file manager's toolbar arrows did not match. PCManFM asks for GTK's old "stock" names (`go-previous-ltr` and the like); neither Adwaita 50 nor Papirus has them, so GTK drew its built-in pictures. The arrows are drawn for this repository (MIT). The launcher reads Papirus directly. |
| No theme package | `adwaita-icon-theme` (12.6 MB of data) | Without an icon theme the GTK applications show blank placeholders for folders and buttons. It is data, not a theme or settings tool. `hicolor-icon-theme` (54 KiB, main) joins it: it holds the index of the directory where applications install their own icons; without it the launcher showed no icon for foot, mpv, htop and others. |
| Launcher lists what is installed | Ten helper entries are hidden by files in `~/.local/share/applications` (`Hidden=true`); two more files there give the file manager and the terminal plain names, "Files" and "Terminal" (owner asked on 4 December 2026; typing "pcmanfm" or "foot" still finds them; window titles are unchanged) | "About Xfce", "Foot Server", "Yambar" and similar came with the packages and are not things to launch. The programs are untouched. |
| mpv defaults | `~/.config/mpv/mpv.conf`: Wayland-only output list ending in `wlshm`, `hwdec=auto-safe` | In the VM (no GPU) mpv's default order reached its X11 path and aborted. On a GPU the first entry is used. `hwdec` is not tested: no VA-API in the VM. |
| Process budget about 24 | `install.sh` comments out the gettys on tty3 to tty6 and sets `error_logger=""` for seatd and iwd | Owner chose these two cuts on 3 December 2026. seatd and iwd no longer log to syslog. `crond` and `sshd` stay enabled: the owner did not select them. |
| Groups: seat, video, audio, wheel, plus iwd and BlueZ | plus `netdev` | iwd's D-Bus policy allows `wheel` and `netdev`. BlueZ's policy allows every local user. |

## Installer ISO

Not in the design document. The owner asked for a bootable installer ISO on 3 December 2026 and
named the distro Cervino on 4 December 2026.

| Design | Built | Reason |
|---|---|---|
| Never touch partitions or the bootloader | `setup-cervino` on the ISO runs `setup-alpine`, which partitions a disk and installs a bootloader | That is what an installer is for. Nothing is written before the installer's last screen, "Erase the disk?", is answered with "Erase and install" (with `--text`: before `setup-alpine`'s own "Erase the above disk(s) and continue?"). `install.sh` itself still touches neither. |
| Only Alpine's stable main and community | The ISO carries a third, local repository: unmodified packages fetched from v3.24 main and community, indexed and signed with a key made for that build | A local repository needs a signed index. The private key is deleted when the build ends. After the install the new system has only the two official repositories and no ISO key. |
| `install.sh` runs on a booted system | `install.sh --chroot` | In the installer the new system is not booted: services are enabled but not started, init is not signalled, and the community check is skipped because the ISO is the only repository at that moment. |
| Check each package name on the target | Done at build time by `apk fetch`, and again by `install.sh` against the ISO | The target has no network. |
| Hardware list from `lspci` | The `linux-firmware` sets are on the ISO, except those listed in `no_firmware` in `iso/build.sh`: Qualcomm ARM machines (`qcom`), server network cards (`mellanox`, `qed`, `bnx2x`, `cxgb4`, `liquidio`, `vxge`, `netronome`), ARM boards (`dpaa2`, `s5p-mfc`, `amlogic`, `amphion`, `cnm`) and `nvidia`. `setup-disk` installs only the sets the loaded drivers ask for and skips a set the ISO lacks | Without firmware an offline laptop gets no Wi-Fi and can never go online. Owner chose the left-out sets on 4 December 2026 to shrink the ISO by about 400 MB; Wi-Fi, Bluetooth, graphics and sound sets all stay, `mrvl` too (it holds Marvell Wi-Fi). Consequence: a machine with an NVIDIA card from about 2018 on gets no firmware for the `nouveau` driver from the ISO; once online, `doas apk add linux-firmware-nvidia` adds it. Not tested on such a machine. |
| Built with Alpine's `mkimage` | The stock ISO is remastered with one `xorriso` call that replays its boot records | Far less to maintain; the boot chain stays Alpine's. The index needs `--rewrite-arch`, as `mkimage` does: otherwise apk looks for `noarch` packages in a directory that does not exist. |
| `setup-alpine` asks the questions | `setup-cervino` asks them itself in `dialog` menus (keyboard, time zone, computer name, user, passwords, disk) and runs `setup-alpine -e -f` with an answer file. New package on the ISO only: `dialog` (190 KiB) | Owner asked for a light setup UI on 4 December 2026. Consequences: (1) Alpine's "Erase the above disk(s)?" question is switched off with `ERASE_DISKS`; the installer's own last screen is the only confirmation, defaults to Cancel and names the disk with size and model. (2) Passwords are held in shell variables and reach `chpasswd` on standard input: never a file, a command line or the log. Root's password is set in the live system before the disk is written, so the copied `/etc/shadow` never has an empty one; the user account stays locked until its password is set. (3) No SSH server, no proxy, no mirror question; wired interfaces get DHCP; Wi-Fi is set up on the desktop. (4) Disk mode is always `sys` on the whole disk: no `crypt`, no `lvm`, no manual partitioning. `setup-cervino --text` is the old flow for those. (5) Without a wired interface a placeholder name server is given to `setup-alpine` and removed from the new system afterwards. (6) "Restart now" unmounts the install media and ejects it, so that the computer starts from the disk; a USB stick cannot be ejected, so the installer asks to pull it out and waits for Enter. Asked for by the owner on 4 December 2026. The kernel's tray auto-close is switched off first; with it on, the tray closed again at once. The test VM shows the tray open after the eject; QEMU closes it again at the reset, so that VM boots the ISO once more, and the last screen says what to do then. Not tested on Hyper-V or a real drive. |
| Stock login texts | The ISO has its own `/etc/issue` and `/etc/motd` (name `setup-cervino`, say root has no password); `install.sh` installs `system/etc/issue` and `system/etc/motd` | The stock texts told people to run `setup-alpine`, which installs plain Alpine. `setup-disk` copies `/etc` to the new disk, so the installed system needs its own two files; on an existing install the originals go to the backup directory. |
| Settings in `config.sh` | The installer sets `user_name` to the first user `setup-alpine` created, and `kb_layout` to the console keymap chosen there when an XKB layout of that name exists | `hardware`, `wifi_if` and `battery` keep their defaults; edit `/usr/local/share/cervino/config.sh` and run the scripts again. |

## Open risks

- **Super+L may leave the desktop readable.** In the VM, after `swaylock -f` starts from the key binding,
  the old frame stays on screen until the next key press or repaint. Input is locked; the content is
  readable. Seen with labwc's GLES2 renderer on llvmpipe over virtio-gpu; with `WLR_RENDERER=pixman` the
  screen is covered at once. A real GPU also uses the GLES2 renderer, with a different driver under it, so
  it is not known whether real hardware reproduces this. It must be checked on the laptop (first item of
  the manual checklist in the README).
  The idle and suspend path is not affected: `pkill -USR1 -x swayidle` locks, turns the screen off, and
  the lock screen is shown when a key turns it back on (tested in the VM). The owner asked for
  Super+L to use that path. It did not work from a real key press: releasing the keys counts as activity,
  swayidle turns the screen back on, and the stale frame returns. Super+L therefore locks and then
  switches the output off, waits one second and switches it on, which forces a repaint. Without the
  one-second gap the result was a race (covered in one run, not in another); with it, six of six key
  presses in the VM ended with the desktop hidden. Running `swaylock` by hand from a terminal is still
  exposed. If a real laptop does not show the stale frame, the binding can go back to plain `swaylock -f`.
- **Not tested at all:** Bluetooth devices, real suspend and resume, lid, brightness keys, touchpad
  settings, VA-API, Firefox screen sharing, the battery watcher on a real battery (`test.sh` covers its
  logic with a fake one).
- **Tested only in simulation:** Wi-Fi through `mac80211_hwsim` (iwd as station and as access point in the
  same VM): scan, WPA2 connect as the login user, DHCP by iwd. USB sticks as QEMU `usb-storage` devices:
  vfat, exfat, ntfs3 and ext4 mount with the required options; ext2 is refused; pulling an ext4 stick
  without unmounting cleans up.
- **Installer ISO: tested only in QEMU,** with BIOS boot and with UEFI boot through OVMF (no Secure Boot), on a
  blank virtio disk, `sys` mode, ext4, no network (`sh vm/iso.sh test`, `sh vm/iso.sh test uefi`). One of three
  UEFI runs printed nothing after the firmware started and timed out; the retry passed and the cause is not
  known. The test sets a `gb` console keymap first and the desktop then has `XKB_DEFAULT_LAYOUT=gb`; other
  keymaps are not tried. Not tested:
  Secure Boot, a real USB stick, `crypt` and `lvm` disk modes, a disk that already holds data, and which
  firmware `setup-disk` picks on a real laptop.
- **yambar is unmaintained upstream.** Its whole configuration is `home/.config/yambar/config.yml` plus one
  line in labwc's `autostart`.
