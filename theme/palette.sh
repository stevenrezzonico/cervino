# The palette and fonts: the single source of truth for every themed config.
# Sourced by theme/render.sh. Colours are RRGGBB without '#'; templates add what each tool needs.

bg=1C1C1E        # desktop background, terminal background
surface=2C2C2E   # bar, launcher, notifications, title bars
border=3A3A3C    # borders, inactive elements, separators
text=F5F5F7      # primary text
muted=98989D     # secondary text, inactive titles
accent=0A84FF    # selection, focus, active indicators: the only accent
ok=32D74B        # status only
warn=FFD60A
critical=FF453A

on_accent=FFFFFF  # text on the accent colour (selected rows)
gtk_dark=1        # GTK applications: 1 dark, 0 light
term_bg=$bg       # terminal background: the desktop colour when dark, white when light

# Settings (bin/cervino-settings, bin/theme-toggle) write these files and run user.sh again.
_conf=${XDG_CONFIG_HOME:-$HOME/.config}/cervino
bar_location=top  # or bottom
[ "$(cat "$_conf/bar" 2>/dev/null)" != bottom ] || bar_location=bottom
pointer_speed=0   # -1 slowest to 1 fastest
case $(cat "$_conf/pointer" 2>/dev/null) in -1) pointer_speed=-1 ;; -0.5) pointer_speed=-0.5 ;; 0.5) pointer_speed=0.5 ;; 1) pointer_speed=1 ;; esac
if [ "$(cat "$_conf/mode" 2>/dev/null)" = light ]; then
	bg=E5E5EA
	surface=F5F5F7
	border=D1D1D6
	text=1C1C1E
	muted=6E6E73
	accent=007AFF
	ok=34C759
	warn=FF9F0A
	critical=FF3B30
	gtk_dark=0
	term_bg=FFFFFF
fi

font_ui=Inter
font_ui_size=11
font_mono="DejaVu Sans Mono"
font_mono_size=11
font_icons="Symbols Nerd Font"   # bar icons only

# Conflux when the ISO installed it, else Adwaita, which is a package.
icon_theme=Adwaita
if [ -f /usr/share/icons/Conflux/index.theme ]; then icon_theme=Conflux; fi

radius=8   # corner radius: title bars, launcher, notifications
pad=8      # padding step

# mix A B PERCENT: colour PERCENT of the way from A to B.
mix() {
	_g1=${1#??} _g2=${2#??}
	printf '%02X%02X%02X' \
		$(((0x${1%????} * (100 - $3) + 0x${2%????} * $3) / 100)) \
		$(((0x${_g1%??} * (100 - $3) + 0x${_g2%??} * $3) / 100)) \
		$(((0x${1#????} * (100 - $3) + 0x${2#????} * $3) / 100))
}

# Terminal colours the palette has no token for, derived so nothing is picked by hand.
dim=$(mix $border $muted 50)
magenta=$(mix $accent $critical 50)
cyan=$(mix $accent $ok 50)
br_red=$(mix $critical $text 30)
br_green=$(mix $ok $text 30)
br_yellow=$(mix $warn $text 30)
br_blue=$(mix $accent $text 30)
br_magenta=$(mix $magenta $text 30)
br_cyan=$(mix $cyan $text 30)

# Every name a template may use as @name@.
tokens="bg surface border text muted accent ok warn critical on_accent gtk_dark term_bg bar_location pointer_speed
	font_ui font_ui_size font_mono font_mono_size font_icons icon_theme radius pad
	dim magenta cyan br_red br_green br_yellow br_blue br_magenta br_cyan"
