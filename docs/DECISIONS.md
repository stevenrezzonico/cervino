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
| Never install `pulseaudio` | `pulseaudio-utils` and `libpulse` are installed | `pipewire-pulse` depends on them. They are the `pactl` client and the client library, not the daemon; package `pulseaudio` itself is absent. `pipewire-pulse` also *provides* the name `pulseaudio`, so the checks compare exact installed package names. **Owner should confirm this is acceptable.** |
| `swaylock`: choose PAM or shadow build | `swaylock-shadow` | It is setgid `shadow` (not setuid root) and needs no PAM stack. The PAM build would pull in `linux-pam`. |
| `linux-lts` | Not installed by `install.sh`; it warns if missing | Installing a kernel rewrites the bootloader configuration, which the ground rules forbid. The standard ISO installs `linux-lts` anyway. |
| `sof-firmware` in the audio layer | Kept there, installed everywhere | As designed, although it is hardware-specific (Intel). Candidate to move to a hardware list. |

## Configuration

| Design | Built | Reason |
|---|---|---|
| labwc `themerc` | `~/.local/share/themes/AlpineBased/labwc/themerc`, named in `rc.xml` | labwc loads button icons only from a theme directory. The files are rendered, not a theme package. |
| `ok`, `warn`, `critical` are status only | Also used for the three window buttons | Owner asked for round coloured buttons on 3 December 2026. Hover shows a glyph on one button only, and there is no pressed state: labwc supports neither. |
| foot `[colors]` | `[colors-dark]` | foot 1.27 renamed the section. |
| foot 16 colours derived from the palette | Magenta, cyan, dim and the bright set are computed by `mix` in `theme/palette.sh` | The palette has no such tokens; mixing existing ones avoids hand-picked colours. |
| Bar shows Wi-Fi | Matched by interface name (`wifi_if=wlan0`) | yambar 1.11's network module exposes no interface type. |
| Battery in the bar | Shows `0%` in red when `/sys/class/power_supply/BAT0` is missing | yambar's battery module exits and leaves its initial value. Only seen on machines without a battery (the VM). |
| doas: passwordless `umount` of paths under `/media` | Passwordless `usb-mount` (`doas usb-mount remove sdb1`) | doas matches arguments exactly and cannot express "any path under /media". The script checks the device itself (USB, filesystem, allow-list), so allowing the whole script is safe. |
| Screenshots | Saved as `~/Pictures/<timestamp>.png` | grim's default is the compositor's working directory. |
| autostart only | Also `~/.config/labwc/shutdown` | Without it, logging out left `wireplumber` and `battery-watch` running, and each login added a copy. |
| `/etc/network/interfaces` must not manage Wi-Fi | `install.sh` removes `wl*` stanzas and disables `wpa_supplicant` | A laptop installed over Wi-Fi by `setup-alpine` has both. The passphrase must be entered again with `iwctl`. |
| Groups: seat, video, audio, wheel, plus iwd and BlueZ | plus `netdev` | iwd's D-Bus policy allows `wheel` and `netdev`. BlueZ's policy allows every local user. |

## Open risks

- **Lock screen may show stale content.** In the VM, with labwc's GLES2 renderer running on llvmpipe over
  virtio-gpu, the desktop stays visible after `swaylock` starts until the next key press or screen-off. Input
  is locked; the content is readable. With `WLR_RENDERER=pixman` the screen is covered at once. A real GPU
  uses neither path, so this must be checked on the laptop (see the manual checklist in the README).
- **Not tested at all:** exfat and ntfs3 mounts (no mkfs tools in the VM), Bluetooth devices, suspend and
  resume, lid, brightness keys, VA-API, Firefox screen sharing, the battery watcher on a real battery
  (`test.sh` covers its logic with a fake one).
- **yambar is unmaintained upstream.** Its whole configuration is `home/.config/yambar/config.yml` plus one
  line in labwc's `autostart`.
