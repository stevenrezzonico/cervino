# AlpineBased session start. No display manager, no elogind.

# mkrundir creates a private runtime directory and prints its path.
[ -n "${XDG_RUNTIME_DIR:-}" ] || export XDG_RUNTIME_DIR="$(mkrundir)"

# tty1 only: other ttys stay plain shells, which is also the way out of a broken session.
if [ "$(tty)" = /dev/tty1 ] && [ -z "${WAYLAND_DISPLAY:-}" ]; then
	exec dbus-run-session labwc
fi
