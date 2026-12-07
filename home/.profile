# Cervino session start. No display manager, no elogind.

# mkrundir creates a private runtime directory and prints its path.
[ -n "${XDG_RUNTIME_DIR:-}" ] || { XDG_RUNTIME_DIR=$(mkrundir) && export XDG_RUNTIME_DIR; }

# tty1 only: other ttys stay plain shells, which is also the way out of a broken session.
if [ "$(tty)" = /dev/tty1 ] && [ -z "${WAYLAND_DISPLAY:-}" ]; then
	# The keyboard layout and what GTK must not start. cervino-wm runs autostart when it is
	# up and shutdown when it ends.
	set -a
	. "$HOME/.config/cervino/environment"
	set +a
	exec dbus-run-session cervino-wm -s "sh $HOME/.config/cervino/autostart" -e "sh $HOME/.config/cervino/shutdown"
fi
