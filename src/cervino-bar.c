/*
 * cervino-bar: the bar and the desktop colour in one small process.
 *
 * One thread, one poll() loop. Left: the launcher button and the open windows.
 * Right: Bluetooth, Wi-Fi, volume, battery, date and time. The settings come from
 * ~/.config/cervino/bar.conf, which user.sh renders from the palette.
 *
 * usage: cervino-bar [CONFIG]    cervino-bar --test
 * SIGUSR1 reads the volume again (the volume keys send it).
 */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/wait.h>
#include <linux/input-event-codes.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>

#include <fcft/fcft.h>
#include <pixman.h>
#include <wayland-client.h>
#include "cursor-shape-v1.h"
#include "single-pixel-buffer-v1.h"
#include "viewporter.h"
#include "wlr-foreign-toplevel-management-unstable-v1.h"
#include "wlr-layer-shell-unstable-v1.h"

/* Logical pixels; multiplied by the output scale when drawing. */
enum { HEIGHT = 28, MARGIN = 16, GAP = 16, ICON_PX = 15, TITLE_MAX = 18, MAXSEG = 96 };

/* Nerd Font code points, the same ones the yambar configuration used. */
#define I_LAUNCHER "\U000F003B"
#define I_WINDOW "\U000F0614"
#define I_BLUETOOTH "\U000F00AF"
#define I_WIFI "\U000F05A9"
#define I_WIFI_OFF "\U000F05AA"
#define I_VOLUME "\U000F057E"
#define I_MUTED "\U000F0581"
#define I_BATTERY "\U000F0079"
#define I_CHARGING "\U000F0084"

static const char *const app_icons[][2] = {
	{"foot", "\U000F018D"}, {"firefox", "\U000F0239"}, {"pcmanfm", "\U000F024B"},
	{"org.xfce.mousepad", "\U000F03EB"}, {"mpv", "\U000F040A"}, {"imv", "\U000F02E9"},
	{"org.pwmt.zathura", "\U000F0226"}, {"galculator", "\U000F00EC"},
	{"network.cycles.wdisplays", "\U000F0379"},
};

static struct {
	char location[8], font[64], icons[64], wifi[32], battery[32], launcher[160];
	char font_size[8];
	pixman_color_t bg, surface, text, muted, accent, warn, critical;
} cfg;

struct toplevel {
	struct zwlr_foreign_toplevel_handle_v1 *handle;
	char title[128], app[64];
	bool active, minimized;
	struct toplevel *next;
};

struct output {
	struct wl_output *wl;
	uint32_t name;
	int scale;
	struct wl_surface *bg;
	struct zwlr_layer_surface_v1 *bg_layer;
	struct wp_viewport *bg_viewport;
	struct wl_buffer *bg_buffer;
	struct output *next;
};

struct buffer {
	struct wl_buffer *wl;
	pixman_image_t *pix;
	void *data;
	size_t size;
	int w, h;
	bool busy;
};

/* One piece of text on the bar. A click anywhere in [x0, x1 + gap) is a click on it. */
struct seg {
	char text[80];
	bool icon;
	const pixman_color_t *colour;
	int gap;
	const char *cmd;
	struct toplevel *win;
	int x0, x1;
};

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct zwlr_layer_shell_v1 *shell;
static struct zwlr_foreign_toplevel_manager_v1 *toplevel_manager;
static struct wp_single_pixel_buffer_manager_v1 *pixel_manager;
static struct wp_viewporter *viewporter;
static struct wp_cursor_shape_manager_v1 *cursor_manager;

static struct output *outputs;
static struct toplevel *toplevels;

static struct {
	struct output *out;
	struct wl_surface *surface;
	struct zwlr_layer_surface_v1 *layer;
	struct buffer buffers[2];
	int width; /* logical; 0 until the compositor has configured the surface */
	bool pointer_inside;
	int pointer_x;
} bar;

static struct fcft_font *font_ui, *font_icons;
static int font_scale;

static struct seg segs[MAXSEG];
static int nseg;
static bool dirty = true;

static char ssid[64];
static bool wifi_present;
static int volume = -1, volume_tries; /* -1: not known, nothing shown */
static bool muted;
static int battery = -1;
static bool charging;
static int timer_fd = -1;

static void die(const char *what)
{
	fprintf(stderr, "cervino-bar: %s\n", what);
	exit(1);
}

/* --- text ------------------------------------------------------------------ */

/* Next code point of a UTF-8 string; malformed bytes come back as they are. */
static uint32_t utf8_next(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	uint32_t c = *p++;
	int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
	if (more)
		c &= 0x3f >> more;
	while (more-- && (*p & 0xc0) == 0x80)
		c = c << 6 | (*p++ & 0x3f);
	*s = (const char *)p;
	return c;
}

/* Copy at most max characters (not bytes), with an ellipsis if something was cut. */
static void truncate_chars(char *dst, size_t size, const char *src, int max)
{
	const char *p = src;
	while (*p && max > 0) {
		utf8_next(&p);
		max--;
	}
	size_t n = (size_t)(p - src);
	if (n > size - 4)
		n = size - 4; /* shortcut: may split a character of a title longer than the buffer */
	memcpy(dst, src, n);
	strcpy(dst + n, *p ? "…" : "");
}

/* Draw the string, or only measure it when dst is NULL. Returns the x after it. */
static int draw_text(pixman_image_t *dst, struct fcft_font *font, int x, int height,
		const char *s, const pixman_color_t *colour)
{
	pixman_image_t *fill = dst ? pixman_image_create_solid_fill(colour) : NULL;
	int baseline = (height + font->ascent - font->descent) / 2;
	uint32_t prev = 0;
	while (*s) {
		uint32_t c = utf8_next(&s);
		const struct fcft_glyph *g = fcft_rasterize_char_utf32(font, c, FCFT_SUBPIXEL_NONE);
		if (!g)
			continue;
		long kx = 0, ky = 0;
		if (prev && fcft_kerning(font, prev, c, &kx, &ky))
			x += (int)kx;
		if (dst && g->is_color_glyph)
			pixman_image_composite32(PIXMAN_OP_OVER, g->pix, NULL, dst, 0, 0, 0, 0,
				x + g->x, baseline - g->y, g->width, g->height);
		else if (dst)
			pixman_image_composite32(PIXMAN_OP_OVER, fill, g->pix, dst, 0, 0, 0, 0,
				x + g->x, baseline - g->y, g->width, g->height);
		x += g->advance.x;
		prev = c;
	}
	if (fill)
		pixman_image_unref(fill);
	return x;
}

static bool load_fonts(int scale)
{
	if (scale == font_scale)
		return font_ui && font_icons;
	if (font_ui)
		fcft_destroy(font_ui);
	if (font_icons)
		fcft_destroy(font_icons);
	char name[96], attrs[32];
	snprintf(name, sizeof name, "%s:size=%s", cfg.font, cfg.font_size);
	snprintf(attrs, sizeof attrs, "dpi=%d", 75 * scale); /* 75: what fontconfig assumes, and yambar did */
	font_ui = fcft_from_name(1, (const char *[]){name}, attrs);
	snprintf(name, sizeof name, "%s:pixelsize=%d", cfg.icons, ICON_PX * scale);
	font_icons = fcft_from_name(1, (const char *[]){name}, NULL);
	font_scale = scale;
	return font_ui && font_icons;
}

/* --- what the bar shows ---------------------------------------------------- */

static bool read_line(const char *path, char *buf, size_t size)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	bool ok = fgets(buf, (int)size, f) != NULL;
	fclose(f);
	if (ok)
		buf[strcspn(buf, "\n")] = 0;
	return ok;
}

static bool command_output(const char *cmd, char *buf, size_t size)
{
	FILE *f = popen(cmd, "r");
	if (!f)
		return false;
	size_t n = fread(buf, 1, size - 1, f);
	buf[n] = 0;
	return pclose(f) == 0;
}

/* The network name out of "iwctl station IF show"; empty when not connected. */
static void parse_ssid(char *out, size_t size, const char *text)
{
	char clean[2048];
	size_t n = 0;
	for (const char *p = text; *p && n < sizeof clean - 1; p++) {
		if (*p == '\033') { /* colour codes: ESC [ ... letter */
			while (*p && !(*p >= '@' && *p <= '~' && *p != '['))
				p++;
			if (!*p)
				break;
			continue;
		}
		clean[n++] = *p;
	}
	clean[n] = 0;
	out[0] = 0;
	static const char key[] = "Connected network";
	char *v = strstr(clean, key);
	if (!v)
		return;
	v += sizeof key - 1;
	v += strspn(v, " \t");
	size_t len = strcspn(v, "\n");
	char *two = strstr(v, "  "); /* the columns are padded with spaces */
	if (two && (size_t)(two - v) < len)
		len = (size_t)(two - v);
	while (len && v[len - 1] == ' ')
		len--;
	if (len > size - 1)
		len = size - 1;
	memcpy(out, v, len);
	out[len] = 0;
}

static void update_wifi(void)
{
	char path[96], buf[4096];
	snprintf(path, sizeof path, "/sys/class/net/%s", cfg.wifi);
	wifi_present = cfg.wifi[0] && access(path, F_OK) == 0;
	ssid[0] = 0;
	if (wifi_present) {
		snprintf(path, sizeof path, "iwctl station %s show 2>/dev/null", cfg.wifi);
		if (command_output(path, buf, sizeof buf))
			parse_ssid(ssid, sizeof ssid, buf);
	}
	dirty = true;
}

/* shortcut: the volume is read on the volume keys' signal and once a minute, so a change
 * made elsewhere (pavucontrol, an application) shows up to a minute late. Listen to
 * pipewire if that matters; it costs the pipewire client library in this process. */
static void update_volume(void)
{
	char buf[64];
	float v;
	if (command_output("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", buf, sizeof buf) &&
			sscanf(buf, "Volume: %f", &v) == 1) {
		volume = (int)(v * 100 + 0.5f);
		muted = strstr(buf, "MUTED") != NULL;
	} else {
		volume = -1;
	}
	dirty = true;
}

static void update_battery(void)
{
	char path[128], buf[32];
	battery = -1;
	if (!cfg.battery[0])
		return;
	snprintf(path, sizeof path, "/sys/class/power_supply/%s/capacity", cfg.battery);
	if (!read_line(path, buf, sizeof buf))
		return;
	battery = atoi(buf);
	snprintf(path, sizeof path, "/sys/class/power_supply/%s/status", cfg.battery);
	charging = read_line(path, buf, sizeof buf) && strcmp(buf, "Charging") == 0;
}

/* Wake at the next full minute; every two seconds while the sound server is still starting.
 * Absolute wall-clock time, so the clock is right straight after a resume or a time change. */
static void arm_timer(void)
{
	struct timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	struct itimerspec it = {0};
	if (volume < 0 && volume_tries < 15) {
		volume_tries++;
		it.it_value.tv_sec = now.tv_sec + 2;
	} else {
		it.it_value.tv_sec = now.tv_sec - now.tv_sec % 60 + 60;
	}
	timerfd_settime(timer_fd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &it, NULL);
}

static void tick(void)
{
	update_volume();
	update_battery();
	dirty = true;
	arm_timer();
}

/* --- layout and drawing ---------------------------------------------------- */

static struct seg *add(const char *text, bool icon, const pixman_color_t *colour, int gap)
{
	if (nseg == MAXSEG)
		return &segs[MAXSEG - 1];
	struct seg *s = &segs[nseg++];
	memset(s, 0, sizeof *s);
	snprintf(s->text, sizeof s->text, "%s", text);
	s->icon = icon;
	s->colour = colour;
	s->gap = gap;
	return s;
}

static const char *icon_for(const char *app)
{
	for (size_t i = 0; i < sizeof app_icons / sizeof app_icons[0]; i++)
		if (strcmp(app, app_icons[i][0]) == 0)
			return app_icons[i][1];
	return I_WINDOW;
}

/* Fill segs[]; returns how many of them belong to the left side. */
static int build(void)
{
	char buf[80];
	nseg = 0;
	add(I_LAUNCHER, true, &cfg.text, 30)->cmd = cfg.launcher;
	/* Room for the right side is kept by stopping well before MAXSEG. */
	for (struct toplevel *t = toplevels; t && nseg < MAXSEG - 16; t = t->next) {
		const pixman_color_t *c = t->active ? &cfg.text : &cfg.muted;
		add(icon_for(t->app), true, &cfg.text, 6)->win = t;
		truncate_chars(buf, sizeof buf, t->title, TITLE_MAX);
		add(buf, false, c, GAP)->win = t;
	}
	int left = nseg;

	add(I_BLUETOOTH, true, &cfg.muted, GAP)->cmd = "bt-menu";
	if (wifi_present && ssid[0]) {
		add(I_WIFI, true, &cfg.text, 4)->cmd = "wifi-menu";
		add(ssid, false, &cfg.text, GAP)->cmd = "wifi-menu";
	} else if (wifi_present) {
		add(I_WIFI_OFF, true, &cfg.muted, GAP)->cmd = "wifi-menu";
	}
	if (volume >= 0 && muted) {
		add(I_MUTED, true, &cfg.muted, GAP);
	} else if (volume >= 0) {
		add(I_VOLUME, true, &cfg.text, 4);
		snprintf(buf, sizeof buf, "%d%%", volume);
		add(buf, false, &cfg.text, GAP);
	}
	if (battery >= 0) {
		add(charging ? I_CHARGING : I_BATTERY, true, &cfg.text, 4);
		snprintf(buf, sizeof buf, "%d%%", battery);
		add(buf, false, battery <= 10 ? &cfg.critical : battery <= 20 ? &cfg.warn : &cfg.text, GAP);
	}
	segs[nseg - 1].gap += 8;
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);
	strftime(buf, sizeof buf, "%d/%m/%Y", tm);
	add(buf, false, &cfg.muted, 8);
	strftime(buf, sizeof buf, "%H:%M", tm);
	add(buf, false, &cfg.text, 0);
	return left;
}

static void buffer_release(void *data, struct wl_buffer *wl)
{
	((struct buffer *)data)->busy = false;
}
static const struct wl_buffer_listener buffer_listener = {buffer_release};

static void buffer_free(struct buffer *b)
{
	if (b->wl) {
		wl_buffer_destroy(b->wl);
		pixman_image_unref(b->pix);
		munmap(b->data, b->size);
	}
	memset(b, 0, sizeof *b);
}

/* A buffer the compositor is not reading, of the wanted size; NULL if both are in use. */
static struct buffer *buffer_get(int w, int h)
{
	struct buffer *b = !bar.buffers[0].busy ? &bar.buffers[0] : !bar.buffers[1].busy ? &bar.buffers[1] : NULL;
	if (!b || (b->wl && b->w == w && b->h == h))
		return b;
	buffer_free(b);
	size_t size = (size_t)w * h * 4;
	int fd = memfd_create("cervino-bar", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, (off_t)size) < 0)
		die("cannot allocate the bar's picture");
	b->data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (b->data == MAP_FAILED)
		die("cannot map the bar's picture");
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
	b->wl = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	wl_buffer_add_listener(b->wl, &buffer_listener, b);
	b->pix = pixman_image_create_bits_no_clear(PIXMAN_x8r8g8b8, w, h, b->data, w * 4);
	b->size = size;
	b->w = w;
	b->h = h;
	return b;
}

static void draw(void)
{
	if (!dirty || !bar.surface || !bar.width)
		return;
	int s = bar.out->scale;
	if (!load_fonts(s))
		die("a font from bar.conf cannot be loaded");
	int w = bar.width * s, h = HEIGHT * s;
	struct buffer *b = buffer_get(w, h);
	if (!b)
		return; /* stays dirty; drawn when a buffer comes back */

	int left = build();
	int widths[MAXSEG], right_width = 0;
	for (int i = 0; i < nseg; i++) {
		widths[i] = draw_text(NULL, segs[i].icon ? font_icons : font_ui, 0, h, segs[i].text, NULL);
		if (i >= left)
			right_width += widths[i] + (i < nseg - 1 ? segs[i].gap * s : 0);
	}
	int right_start = w - MARGIN * s - right_width;
	int x = MARGIN * s;
	for (int i = 0; i < nseg; i++) {
		if (i == left)
			x = right_start;
		segs[i].x0 = x;
		segs[i].x1 = x + widths[i];
		x = segs[i].x1 + segs[i].gap * s;
	}
	/* Windows that do not fit before the right side are left out, icon and title together. */
	int shown = left;
	for (int i = 1; i + 1 < left; i += 2) {
		if (segs[i + 1].x1 + 8 * s > right_start) {
			shown = i;
			break;
		}
	}

	pixman_image_fill_rectangles(PIXMAN_OP_SRC, b->pix, &cfg.surface, 1,
		&(pixman_rectangle16_t){0, 0, (uint16_t)w, (uint16_t)h});
	for (int i = 0; i < nseg; i++) {
		if (i >= shown && i < left) {
			segs[i].x0 = segs[i].x1 = -1;
			segs[i].gap = 0;
			continue;
		}
		draw_text(b->pix, segs[i].icon ? font_icons : font_ui, segs[i].x0, h, segs[i].text, segs[i].colour);
		/* The focused window: a line under its icon and title. */
		if (segs[i].win && segs[i].win->active && !segs[i].icon)
			pixman_image_fill_rectangles(PIXMAN_OP_SRC, b->pix, &cfg.accent, 1,
				&(pixman_rectangle16_t){(int16_t)segs[i - 1].x0, (int16_t)(h - 2 * s),
					(uint16_t)(segs[i].x1 - segs[i - 1].x0), (uint16_t)(2 * s)});
	}

	wl_surface_set_buffer_scale(bar.surface, s);
	wl_surface_attach(bar.surface, b->wl, 0, 0);
	wl_surface_damage_buffer(bar.surface, 0, 0, w, h);
	wl_surface_commit(bar.surface);
	b->busy = true;
	dirty = false;
}

/* --- clicks ---------------------------------------------------------------- */

/* Start a command that outlives us and leaves no zombie: fork twice. */
static void spawn(const char *cmd)
{
	pid_t pid = fork();
	if (pid == 0) {
		if (fork() == 0) {
			sigset_t none;
			sigemptyset(&none);
			sigprocmask(SIG_SETMASK, &none, NULL);
			setsid();
			execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
		}
		_exit(0);
	}
	if (pid > 0)
		waitpid(pid, NULL, 0);
}

static void click(int x)
{
	x *= bar.out->scale;
	for (int i = 0; i < nseg; i++) {
		struct seg *s = &segs[i];
		if (x < s->x0 || x >= s->x1 + s->gap * bar.out->scale)
			continue;
		if (s->win) {
			if (s->win->minimized)
				zwlr_foreign_toplevel_handle_v1_unset_minimized(s->win->handle);
			zwlr_foreign_toplevel_handle_v1_activate(s->win->handle, seat);
		} else if (s->cmd) {
			spawn(s->cmd);
		}
		return;
	}
}

static void pointer_enter(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface,
		wl_fixed_t x, wl_fixed_t y)
{
	bar.pointer_inside = surface == bar.surface;
	bar.pointer_x = wl_fixed_to_int(x);
	/* Without this the pointer keeps the shape of whatever it left, a resize arrow for one. */
	if (cursor_manager) {
		struct wp_cursor_shape_device_v1 *dev = wp_cursor_shape_manager_v1_get_pointer(cursor_manager, p);
		wp_cursor_shape_device_v1_set_shape(dev, serial, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
		wp_cursor_shape_device_v1_destroy(dev);
	}
}
static void pointer_leave(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface)
{
	bar.pointer_inside = false;
}
static void pointer_motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	bar.pointer_x = wl_fixed_to_int(x);
}
static void pointer_button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time,
		uint32_t button, uint32_t state)
{
	if (bar.pointer_inside && bar.surface && button == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED)
		click(bar.pointer_x);
}
static void pointer_axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value) {}
static void pointer_frame(void *data, struct wl_pointer *p) {}
static void pointer_axis_source(void *data, struct wl_pointer *p, uint32_t source) {}
static void pointer_axis_stop(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis) {}
static void pointer_axis_discrete(void *data, struct wl_pointer *p, uint32_t axis, int32_t discrete) {}
static const struct wl_pointer_listener pointer_listener = {
	pointer_enter, pointer_leave, pointer_motion, pointer_button, pointer_axis,
	pointer_frame, pointer_axis_source, pointer_axis_stop, pointer_axis_discrete,
};

/* shortcut: mouse and touchpad only. A touchscreen needs a wl_touch listener here. */
static void seat_capabilities(void *data, struct wl_seat *s, uint32_t caps)
{
	if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) {
		pointer = wl_seat_get_pointer(s);
		wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	} else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && pointer) {
		wl_pointer_destroy(pointer);
		pointer = NULL;
	}
}
static void seat_name(void *data, struct wl_seat *s, const char *name) {}
static const struct wl_seat_listener seat_listener = {seat_capabilities, seat_name};

/* --- windows --------------------------------------------------------------- */

static void toplevel_title(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *title)
{
	struct toplevel *t = data;
	snprintf(t->title, sizeof t->title, "%s", title);
}
static void toplevel_app_id(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *app)
{
	struct toplevel *t = data;
	snprintf(t->app, sizeof t->app, "%s", app);
}
static void toplevel_output(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {}
static void toplevel_state(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *states)
{
	struct toplevel *t = data;
	uint32_t *s;
	t->active = t->minimized = false;
	wl_array_for_each(s, states) {
		if (*s == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED)
			t->active = true;
		if (*s == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED)
			t->minimized = true;
	}
}
static void toplevel_done(void *data, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	dirty = true;
}
static void toplevel_closed(void *data, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	for (struct toplevel **p = &toplevels; *p; p = &(*p)->next) {
		if (*p == data) {
			*p = (*p)->next;
			break;
		}
	}
	zwlr_foreign_toplevel_handle_v1_destroy(h);
	free(data);
	nseg = 0; /* no click may reach the freed window before the next draw */
	dirty = true;
}
static void toplevel_parent(void *data, struct zwlr_foreign_toplevel_handle_v1 *h,
		struct zwlr_foreign_toplevel_handle_v1 *parent) {}
static const struct zwlr_foreign_toplevel_handle_v1_listener toplevel_listener = {
	toplevel_title, toplevel_app_id, toplevel_output, toplevel_output,
	toplevel_state, toplevel_done, toplevel_closed, toplevel_parent,
};

static void manager_toplevel(void *data, struct zwlr_foreign_toplevel_manager_v1 *m,
		struct zwlr_foreign_toplevel_handle_v1 *h)
{
	struct toplevel *t = calloc(1, sizeof *t);
	if (!t)
		die("out of memory");
	t->handle = h;
	struct toplevel **p = &toplevels;
	while (*p)
		p = &(*p)->next; /* in opening order */
	*p = t;
	zwlr_foreign_toplevel_handle_v1_add_listener(h, &toplevel_listener, t);
}
static void manager_finished(void *data, struct zwlr_foreign_toplevel_manager_v1 *m) {}
static const struct zwlr_foreign_toplevel_manager_v1_listener manager_listener = {manager_toplevel, manager_finished};

/* --- surfaces -------------------------------------------------------------- */

static void bar_create(void);

static void bar_destroy(void)
{
	if (!bar.surface)
		return;
	zwlr_layer_surface_v1_destroy(bar.layer);
	wl_surface_destroy(bar.surface);
	buffer_free(&bar.buffers[0]);
	buffer_free(&bar.buffers[1]);
	memset(&bar, 0, sizeof bar);
	nseg = 0;
}

static void bar_configure(void *data, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h)
{
	zwlr_layer_surface_v1_ack_configure(l, serial);
	bar.width = (int)w;
	dirty = true;
}
static void bar_closed(void *data, struct zwlr_layer_surface_v1 *l)
{
	bar_destroy();
	bar_create();
}
static const struct zwlr_layer_surface_v1_listener bar_listener = {bar_configure, bar_closed};

/* The bar goes on the first screen, like yambar. */
static void bar_create(void)
{
	if (bar.surface || !outputs)
		return;
	bool bottom = strcmp(cfg.location, "bottom") == 0;
	bar.out = outputs;
	bar.surface = wl_compositor_create_surface(compositor);
	bar.layer = zwlr_layer_shell_v1_get_layer_surface(shell, bar.surface, bar.out->wl,
		ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, "panel");
	zwlr_layer_surface_v1_add_listener(bar.layer, &bar_listener, NULL);
	zwlr_layer_surface_v1_set_size(bar.layer, 0, HEIGHT);
	zwlr_layer_surface_v1_set_anchor(bar.layer,
		ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT |
		(bottom ? ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM : ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP));
	zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, HEIGHT);
	wl_surface_commit(bar.surface);
}

static void bg_destroy(struct output *o)
{
	if (!o->bg)
		return;
	if (o->bg_buffer)
		wl_buffer_destroy(o->bg_buffer);
	wp_viewport_destroy(o->bg_viewport);
	zwlr_layer_surface_v1_destroy(o->bg_layer);
	wl_surface_destroy(o->bg);
	o->bg = NULL;
	o->bg_buffer = NULL;
}

/* The desktop colour: one pixel, stretched by the compositor. No memory of its own. */
static void bg_configure(void *data, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h)
{
	struct output *o = data;
	zwlr_layer_surface_v1_ack_configure(l, serial);
	if (!o->bg_buffer)
		o->bg_buffer = wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(pixel_manager,
			cfg.bg.red * 0x10001u, cfg.bg.green * 0x10001u, cfg.bg.blue * 0x10001u, 0xffffffffu);
	wl_surface_attach(o->bg, o->bg_buffer, 0, 0);
	wp_viewport_set_destination(o->bg_viewport, (int32_t)w, (int32_t)h);
	wl_surface_commit(o->bg);
}
static void bg_closed(void *data, struct zwlr_layer_surface_v1 *l)
{
	bg_destroy(data);
}
static const struct zwlr_layer_surface_v1_listener bg_listener = {bg_configure, bg_closed};

static void bg_create(struct output *o)
{
	/* shortcut: no desktop colour without these two protocols (wlroots 0.17 and later have
	 * them). Fall back to a full-size shm buffer if another compositor is ever used. */
	if (o->bg || !pixel_manager || !viewporter)
		return;
	o->bg = wl_compositor_create_surface(compositor);
	struct wl_region *none = wl_compositor_create_region(compositor);
	wl_surface_set_input_region(o->bg, none); /* clicks on the desktop go to labwc's menu */
	wl_region_destroy(none);
	o->bg_viewport = wp_viewporter_get_viewport(viewporter, o->bg);
	o->bg_layer = zwlr_layer_shell_v1_get_layer_surface(shell, o->bg, o->wl,
		ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "wallpaper");
	zwlr_layer_surface_v1_add_listener(o->bg_layer, &bg_listener, o);
	zwlr_layer_surface_v1_set_anchor(o->bg_layer,
		ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT |
		ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
	zwlr_layer_surface_v1_set_exclusive_zone(o->bg_layer, -1);
	wl_surface_commit(o->bg);
}

static void output_geometry(void *data, struct wl_output *w, int32_t x, int32_t y, int32_t pw, int32_t ph,
		int32_t subpixel, const char *make, const char *model, int32_t transform) {}
static void output_mode(void *data, struct wl_output *w, uint32_t flags, int32_t width, int32_t height, int32_t refresh) {}
static void output_done(void *data, struct wl_output *w)
{
	dirty = true;
}
/* shortcut: whole-number scales only. A fractional scale is drawn at the next whole
 * number and scaled down by the compositor; add wp_fractional_scale if text looks soft. */
static void output_scale(void *data, struct wl_output *w, int32_t scale)
{
	((struct output *)data)->scale = scale;
}
static void output_name(void *data, struct wl_output *w, const char *name) {}
static const struct wl_output_listener output_listener = {
	output_geometry, output_mode, output_done, output_scale, output_name, output_name,
};

/* --- registry -------------------------------------------------------------- */

static bool started; /* the first roundtrip is over: every global is known */

static void global_add(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version)
{
#define MIN(a, b) ((a) < (b) ? (a) : (b))
	if (!strcmp(iface, wl_compositor_interface.name)) {
		compositor = wl_registry_bind(r, name, &wl_compositor_interface, MIN(version, 4));
	} else if (!strcmp(iface, wl_shm_interface.name)) {
		shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	} else if (!strcmp(iface, wl_seat_interface.name) && !seat) {
		seat = wl_registry_bind(r, name, &wl_seat_interface, MIN(version, 5));
		wl_seat_add_listener(seat, &seat_listener, NULL);
	} else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name)) {
		shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, MIN(version, 4));
	} else if (!strcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name)) {
		toplevel_manager = wl_registry_bind(r, name, &zwlr_foreign_toplevel_manager_v1_interface, MIN(version, 3));
		zwlr_foreign_toplevel_manager_v1_add_listener(toplevel_manager, &manager_listener, NULL);
	} else if (!strcmp(iface, wp_single_pixel_buffer_manager_v1_interface.name)) {
		pixel_manager = wl_registry_bind(r, name, &wp_single_pixel_buffer_manager_v1_interface, 1);
	} else if (!strcmp(iface, wp_viewporter_interface.name)) {
		viewporter = wl_registry_bind(r, name, &wp_viewporter_interface, 1);
	} else if (!strcmp(iface, wp_cursor_shape_manager_v1_interface.name)) {
		cursor_manager = wl_registry_bind(r, name, &wp_cursor_shape_manager_v1_interface, 1);
	} else if (!strcmp(iface, wl_output_interface.name)) {
		struct output *o = calloc(1, sizeof *o);
		if (!o)
			die("out of memory");
		o->wl = wl_registry_bind(r, name, &wl_output_interface, MIN(version, 4));
		o->name = name;
		o->scale = 1;
		wl_output_add_listener(o->wl, &output_listener, o);
		struct output **p = &outputs;
		while (*p)
			p = &(*p)->next;
		*p = o;
		if (started) { /* a screen plugged in later */
			bg_create(o);
			bar_create();
		}
	}
#undef MIN
}

static void global_remove(void *data, struct wl_registry *r, uint32_t name)
{
	for (struct output **p = &outputs; *p; p = &(*p)->next) {
		struct output *o = *p;
		if (o->name != name)
			continue;
		*p = o->next;
		bg_destroy(o);
		if (bar.out == o)
			bar_destroy();
		wl_output_destroy(o->wl);
		free(o);
		bar_create();
		return;
	}
}
static const struct wl_registry_listener registry_listener = {global_add, global_remove};

/* --- configuration --------------------------------------------------------- */

static pixman_color_t colour(const char *hex)
{
	unsigned long v = strtoul(hex, NULL, 16);
	return (pixman_color_t){(v >> 16 & 255) * 257, (v >> 8 & 255) * 257, (v & 255) * 257, 0xffff};
}

static void load_config(const char *path)
{
	const struct { const char *key; char *text; size_t size; pixman_color_t *colour; } keys[] = {
		{"location", cfg.location, sizeof cfg.location, NULL},
		{"font", cfg.font, sizeof cfg.font, NULL},
		{"font_size", cfg.font_size, sizeof cfg.font_size, NULL},
		{"icons", cfg.icons, sizeof cfg.icons, NULL},
		{"wifi", cfg.wifi, sizeof cfg.wifi, NULL},
		{"battery", cfg.battery, sizeof cfg.battery, NULL},
		{"launcher", cfg.launcher, sizeof cfg.launcher, NULL},
		{"bg", NULL, 0, &cfg.bg}, {"surface", NULL, 0, &cfg.surface}, {"text", NULL, 0, &cfg.text},
		{"muted", NULL, 0, &cfg.muted}, {"accent", NULL, 0, &cfg.accent},
		{"warn", NULL, 0, &cfg.warn}, {"critical", NULL, 0, &cfg.critical},
	};
	FILE *f = fopen(path, "r");
	if (!f) {
		perror(path);
		die("no configuration; run user.sh");
	}
	char line[256];
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\n")] = 0;
		char *value = strchr(line, ' ');
		if (line[0] == '#' || !value)
			continue;
		*value++ = 0;
		for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
			if (strcmp(line, keys[i].key))
				continue;
			if (keys[i].colour)
				*keys[i].colour = colour(value);
			else
				snprintf(keys[i].text, keys[i].size, "%s", value);
		}
	}
	fclose(f);
	if (!cfg.font[0] || !cfg.icons[0] || !cfg.font_size[0])
		die("bar.conf names no font");
}

static void self_test(void)
{
	const char *s = "aé…" I_WINDOW;
	assert(utf8_next(&s) == 'a' && utf8_next(&s) == 0xe9 && utf8_next(&s) == 0x2026 && utf8_next(&s) == 0xF0614 && !*s);
	char buf[32];
	truncate_chars(buf, sizeof buf, "été indien", 3);
	assert(!strcmp(buf, "été…"));
	truncate_chars(buf, sizeof buf, "abc", 3);
	assert(!strcmp(buf, "abc"));
	truncate_chars(buf, 8, "abcdefghij", 9);
	assert(strlen(buf) < 8);
	parse_ssid(buf, sizeof buf, "  Scanning   no\n\033[1m  Connected network\033[0m     Casa Rossi          \n  Frequency  5180\n");
	assert(!strcmp(buf, "Casa Rossi"));
	parse_ssid(buf, sizeof buf, "  State   disconnected\n");
	assert(!buf[0]);
	pixman_color_t c = colour("0A84FF");
	assert(c.red == 0x0a0a && c.green == 0x8484 && c.blue == 0xffff);
	puts("cervino-bar: self-test passed");
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "--test")) {
		self_test();
		return 0;
	}
	char path[512];
	const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
	if (argc > 1)
		snprintf(path, sizeof path, "%s", argv[1]);
	else if (xdg && xdg[0])
		snprintf(path, sizeof path, "%s/cervino/bar.conf", xdg);
	else
		snprintf(path, sizeof path, "%s/.config/cervino/bar.conf", home ? home : "");
	load_config(path);

	/* Before anything is started: children must not get these from us blocked, see spawn(). */
	sigset_t mask;
	sigemptyset(&mask);
	sigaddset(&mask, SIGUSR1);
	sigprocmask(SIG_BLOCK, &mask, NULL);
	int signal_fd = signalfd(-1, &mask, SFD_CLOEXEC);
	timer_fd = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC);
	/* Link changes from the kernel: no polling for Wi-Fi. */
	int link_fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
	struct sockaddr_nl addr = {.nl_family = AF_NETLINK, .nl_groups = RTMGRP_LINK};
	if (link_fd >= 0)
		bind(link_fd, (struct sockaddr *)&addr, sizeof addr);

	display = wl_display_connect(NULL);
	if (!display)
		die("no Wayland display; start it from labwc's autostart");
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (!compositor || !shm || !shell)
		die("the compositor lacks wl_compositor, wl_shm or layer-shell");
	fcft_init(FCFT_LOG_COLORIZE_NEVER, false, FCFT_LOG_CLASS_ERROR);
	started = true;
	for (struct output *o = outputs; o; o = o->next)
		bg_create(o);
	bar_create();
	update_wifi();
	tick();

	struct pollfd fds[] = {
		{wl_display_get_fd(display), POLLIN, 0}, {timer_fd, POLLIN, 0},
		{signal_fd, POLLIN, 0}, {link_fd, POLLIN, 0},
	};
	for (;;) {
		while (wl_display_prepare_read(display) != 0)
			wl_display_dispatch_pending(display);
		draw();
		if (wl_display_flush(display) < 0 && errno != EAGAIN)
			break;
		if (poll(fds, 4, -1) < 0 && errno != EINTR)
			break;
		if (fds[0].revents & POLLIN) {
			if (wl_display_read_events(display) < 0)
				break;
		} else {
			wl_display_cancel_read(display);
			if (fds[0].revents & (POLLERR | POLLHUP))
				break; /* labwc is gone */
		}
		if (wl_display_dispatch_pending(display) < 0)
			break;
		char scratch[4096];
		if (fds[1].revents & POLLIN) {
			if (read(timer_fd, scratch, 8) < 0 && errno != ECANCELED && errno != EAGAIN)
				break;
			tick();
		}
		if (fds[2].revents & POLLIN) {
			if (read(signal_fd, scratch, sizeof(struct signalfd_siginfo)) > 0)
				update_volume();
		}
		if (fds[3].revents & POLLIN) {
			while (recv(link_fd, scratch, sizeof scratch, 0) > 0)
				;
			update_wifi();
		}
	}
	return 0;
}
