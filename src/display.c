#include "i18n.h"
#include "display.h"
#include <errno.h>
#include <linux/input-event-codes.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>
#include "cursor-shape-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "tunables.h"
#include "viewporter-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#define BUFFERS 2

typedef struct {
    struct wl_buffer *buffer;
    bool busy;
} Slot;

struct Display {
    DisplayHandlers h;
    void *data;
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *fractional_manager;
    struct wp_cursor_shape_manager_v1 *cursor_manager;
    struct zwp_text_input_manager_v3 *text_manager;   /* input methods: optional */
    PacTextInput *text_input;

    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fractional;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;
    struct wp_cursor_shape_device_v1 *cursor;
    uint32_t pointer_serial;
    bool hand;

    int width, height;              /* logical */
    double scale;
    int buf_w, buf_h;               /* of the buffers, pixels */
    void *map;
    size_t map_size;
    Slot slot[BUFFERS];
    int drawing;                    /* the slot being drawn into */
    bool configured, closed;
    cairo_surface_t *image;

    struct xkb_context *xkb;
    struct xkb_keymap *keymap;
    struct xkb_state *xkb_state;
    struct xkb_compose_table *compose_table;
    struct xkb_compose_state *compose;
    int repeat_fd, repeat_rate, repeat_delay;
    uint32_t repeat_key;            /* the evdev code of the key held down, 0 if none */
    double pointer_x, pointer_y;
};

/* ---- buffers ---- */

static void buffer_release(void *data, struct wl_buffer *buffer) {
    Display *d = data;
    for (int i = 0; i < BUFFERS; i++)
        if (d->slot[i].buffer == buffer) d->slot[i].busy = false;
}
static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

static void buffers_free(Display *d) {
    for (int i = 0; i < BUFFERS; i++) {
        if (d->slot[i].buffer) wl_buffer_destroy(d->slot[i].buffer);
        d->slot[i] = (Slot){ 0 };
    }
    if (d->map) munmap(d->map, d->map_size);
    d->map = NULL;
}

/* One block of shared memory for both buffers; only what is drawn into becomes real memory. */
static bool buffers_make(Display *d) {
    int w = (int)lround(d->width * d->scale), h = (int)lround(d->height * d->scale);
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
    if (d->map && w == d->buf_w && h == d->buf_h) return true;
    buffers_free(d);
    size_t stride = (size_t)w * 4, size = stride * (size_t)h;
    int fd = memfd_create("pacmenu", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)(size * BUFFERS)) < 0) {
        if (fd >= 0) close(fd);
        return false;
    }
    d->map = mmap(NULL, size * BUFFERS, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (d->map == MAP_FAILED) {
        d->map = NULL;
        close(fd);
        return false;
    }
    d->map_size = size * BUFFERS;
    struct wl_shm_pool *pool = wl_shm_create_pool(d->shm, fd, (int32_t)(size * BUFFERS));
    for (int i = 0; i < BUFFERS; i++) {
        d->slot[i].buffer = wl_shm_pool_create_buffer(pool, (int32_t)(size * i), w, h, (int32_t)stride, WL_SHM_FORMAT_ARGB8888);
        wl_buffer_add_listener(d->slot[i].buffer, &buffer_listener, d);
    }
    wl_shm_pool_destroy(pool);
    close(fd);
    d->buf_w = w;
    d->buf_h = h;
    return true;
}

cairo_t *display_begin(Display *d, double *scale) {
    if (!display_configured(d)) return NULL;
    int at = -1;
    for (int i = 0; i < BUFFERS && at < 0; i++) if (!d->slot[i].busy) at = i;
    if (at < 0) return NULL;
    d->drawing = at;
    size_t stride = (size_t)d->buf_w * 4;
    d->image = cairo_image_surface_create_for_data((unsigned char *)d->map + stride * (size_t)d->buf_h * (size_t)at,
                                                   CAIRO_FORMAT_ARGB32, d->buf_w, d->buf_h, (int)stride);
    cairo_t *cr = cairo_create(d->image);
    cairo_scale(cr, d->scale, d->scale);
    *scale = d->scale;
    return cr;
}

void display_commit(Display *d, cairo_t *cr) {
    cairo_destroy(cr);
    cairo_surface_destroy(d->image);
    d->image = NULL;
    Slot *s = &d->slot[d->drawing];
    s->busy = true;
    wl_surface_attach(d->surface, s->buffer, 0, 0);
    wl_surface_damage_buffer(d->surface, 0, 0, d->buf_w, d->buf_h);
    wl_surface_commit(d->surface);
}

bool display_buffer_free(const Display *d) {
    for (int i = 0; i < BUFFERS; i++) if (!d->slot[i].busy) return true;
    return false;
}
bool display_configured(const Display *d) { return d->configured && d->map; }

/* ---- the surface ---- */

static void use_size(Display *d) {
    if (d->width <= 0 || d->height <= 0) return;
    if (d->viewport) wp_viewport_set_destination(d->viewport, d->width, d->height);
    if (!buffers_make(d)) {
        fprintf(stderr, _("pacmenu: cannot make a buffer of %dx%d\n"), d->width, d->height);
        d->closed = true;
        return;
    }
    d->h.resize(d->data, d->width, d->height, d->scale);
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t w, uint32_t h) {
    Display *d = data;
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    d->width = (int)w;
    d->height = (int)h;
    d->configured = true;
    use_size(d);
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *layer) {
    (void)layer;
    Display *d = data;
    d->closed = true;
    d->h.closed(d->data);
}
static const struct zwlr_layer_surface_v1_listener layer_listener = { .configure = layer_configure, .closed = layer_closed };

static void preferred_scale(void *data, struct wp_fractional_scale_v1 *f, uint32_t scale120) {
    (void)f;
    Display *d = data;
    double s = scale120 / 120.0;
    d->scale = s < 1 ? 1 : s > MAX_SCALE ? MAX_SCALE : s;
    if (d->configured) use_size(d);
}
static const struct wp_fractional_scale_v1_listener fractional_listener = { .preferred_scale = preferred_scale };

/* ---- input methods ---- */

static void text_preedit(void *data, const char *text, int begin, int end) {
    Display *d = data;
    if (d->h.preedit) d->h.preedit(d->data, text, begin, end);
}

static void text_commit(void *data, const char *text) {
    Display *d = data;
    if (d->h.commit_text) d->h.commit_text(d->data, text);
}

static void text_delete(void *data, size_t bytes) {
    Display *d = data;
    if (d->h.delete_before) d->h.delete_before(d->data, bytes);
}

static const PacTextInputSink text_sink = { text_preedit, text_commit, text_delete };

void display_set_text_field(Display *d, const PacTextInputField *field) {
    pac_textinput_set_field(d->text_input, field);
}

/* ---- the keyboard ---- */

static void keymap(void *data, struct wl_keyboard *kb, uint32_t format, int fd, uint32_t size) {
    (void)kb;
    Display *d = data;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        close(fd);
        return;
    }
    char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    struct xkb_keymap *km = xkb_keymap_new_from_buffer(d->xkb, map, size - 1, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, size);
    if (!km) return;
    xkb_state_unref(d->xkb_state);
    xkb_keymap_unref(d->keymap);
    d->keymap = km;
    d->xkb_state = xkb_state_new(km);
}

static void kb_enter(void *data, struct wl_keyboard *kb, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {
    (void)data; (void)kb; (void)serial; (void)s; (void)keys;
}

static void repeat_stop(Display *d) {
    struct itimerspec off = { 0 };
    timerfd_settime(d->repeat_fd, 0, &off, NULL);
    d->repeat_key = 0;
}

static void kb_leave(void *data, struct wl_keyboard *kb, uint32_t serial, struct wl_surface *s) {
    (void)kb; (void)serial; (void)s;
    repeat_stop(data);
}

/* What a key does now: its keysym and text, with compose and dead keys applied. */
static void send_key(Display *d, uint32_t key) {
    if (!d->xkb_state) return;
    xkb_keycode_t code = key + 8;
    xkb_keysym_t sym = xkb_state_key_get_one_sym(d->xkb_state, code);
    char text[16] = "";
    if (d->compose) {
        xkb_compose_state_feed(d->compose, sym);
        switch (xkb_compose_state_get_status(d->compose)) {
        case XKB_COMPOSE_COMPOSING:
            return;                                         /* waiting for the next key */
        case XKB_COMPOSE_COMPOSED:
            xkb_compose_state_get_utf8(d->compose, text, sizeof text);
            sym = xkb_compose_state_get_one_sym(d->compose);
            xkb_compose_state_reset(d->compose);
            break;
        case XKB_COMPOSE_CANCELLED:
            xkb_compose_state_reset(d->compose);
            return;
        default:
            xkb_state_key_get_utf8(d->xkb_state, code, text, sizeof text);
            break;
        }
    } else {
        xkb_state_key_get_utf8(d->xkb_state, code, text, sizeof text);
    }
    bool ctrl = xkb_state_mod_name_is_active(d->xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    bool shift = xkb_state_mod_name_is_active(d->xkb_state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
    d->h.key(d->data, sym, text, ctrl, shift);
}

static void kb_key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    (void)kb; (void)serial; (void)time;
    Display *d = data;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        send_key(d, key);
        if (d->keymap && xkb_keymap_key_repeats(d->keymap, key + 8) && d->repeat_rate > 0) {
            d->repeat_key = key;
            struct itimerspec t = {
                .it_value = { d->repeat_delay / 1000, (d->repeat_delay % 1000) * 1000000L },
                .it_interval = { 0, 1000000000L / d->repeat_rate },
            };
            if (t.it_interval.tv_nsec >= 1000000000L) { t.it_interval.tv_sec = 1; t.it_interval.tv_nsec = 0; }
            timerfd_settime(d->repeat_fd, 0, &t, NULL);
        }
    } else if (key == d->repeat_key) {
        repeat_stop(d);
    }
}

static void kb_modifiers(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t depressed, uint32_t latched,
                         uint32_t locked, uint32_t group) {
    (void)kb; (void)serial;
    Display *d = data;
    if (d->xkb_state) xkb_state_update_mask(d->xkb_state, depressed, latched, locked, 0, 0, group);
}

static void kb_repeat_info(void *data, struct wl_keyboard *kb, int32_t rate, int32_t delay) {
    (void)kb;
    Display *d = data;
    d->repeat_rate = rate;
    d->repeat_delay = delay;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keymap, .enter = kb_enter, .leave = kb_leave, .key = kb_key,
    .modifiers = kb_modifiers, .repeat_info = kb_repeat_info,
};

/* ---- the pointer ---- */

static void set_cursor(Display *d) {
    if (d->cursor)
        wp_cursor_shape_device_v1_set_shape(d->cursor, d->pointer_serial,
            d->hand ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
}

void display_set_pointer_hand(Display *d, bool hand) {
    if (d->hand == hand) return;
    d->hand = hand;
    set_cursor(d);
}

static void ptr_enter(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)s;
    Display *d = data;
    d->pointer_serial = serial;
    d->pointer_x = wl_fixed_to_double(x);
    d->pointer_y = wl_fixed_to_double(y);
    set_cursor(d);
}
static void ptr_leave(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
    (void)data; (void)p; (void)serial; (void)s;
}
static void ptr_motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)time;
    Display *d = data;
    d->pointer_x = wl_fixed_to_double(x);
    d->pointer_y = wl_fixed_to_double(y);
    display_set_pointer_hand(d, d->h.motion(d->data, d->pointer_x, d->pointer_y));
}
static void ptr_button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
    (void)p; (void)serial; (void)time;
    Display *d = data;
    if (button != BTN_LEFT) return;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) d->h.button(d->data, d->pointer_x, d->pointer_y);
    else if (d->h.release) d->h.release(d->data);
}
static void ptr_axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value) {
    (void)p; (void)time;
    Display *d = data;
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) d->h.axis(d->data, wl_fixed_to_double(value));
}
static void ptr_frame(void *data, struct wl_pointer *p) { (void)data; (void)p; }
static void ptr_axis_source(void *data, struct wl_pointer *p, uint32_t s) { (void)data; (void)p; (void)s; }
static void ptr_axis_stop(void *data, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)data; (void)p; (void)t; (void)a; }
static void ptr_axis_discrete(void *data, struct wl_pointer *p, uint32_t a, int32_t v) { (void)data; (void)p; (void)a; (void)v; }

static const struct wl_pointer_listener pointer_listener = {
    .enter = ptr_enter, .leave = ptr_leave, .motion = ptr_motion, .button = ptr_button, .axis = ptr_axis,
    .frame = ptr_frame, .axis_source = ptr_axis_source, .axis_stop = ptr_axis_stop, .axis_discrete = ptr_axis_discrete,
};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    Display *d = data;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !d->keyboard) {
        d->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(d->keyboard, &keyboard_listener, d);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !d->pointer) {
        d->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(d->pointer, &pointer_listener, d);
        if (d->cursor_manager) d->cursor = wp_cursor_shape_manager_v1_get_pointer(d->cursor_manager, d->pointer);
    }
}
static void seat_name(void *data, struct wl_seat *seat, const char *name) { (void)data; (void)seat; (void)name; }
static const struct wl_seat_listener seat_listener = { .capabilities = seat_capabilities, .name = seat_name };

/* ---- starting ---- */

static void global(void *data, struct wl_registry *reg, uint32_t name, const char *interface, uint32_t version) {
    Display *d = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0)
        d->compositor = wl_registry_bind(reg, name, &wl_compositor_interface, version < 4 ? version : 4);
    else if (strcmp(interface, wl_shm_interface.name) == 0)
        d->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    else if (strcmp(interface, wl_seat_interface.name) == 0 && !d->seat) {
        d->seat = wl_registry_bind(reg, name, &wl_seat_interface, version < 5 ? version : 5);
        wl_seat_add_listener(d->seat, &seat_listener, d);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0)
        d->layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, version < 4 ? version : 4);
    else if (strcmp(interface, wp_viewporter_interface.name) == 0)
        d->viewporter = wl_registry_bind(reg, name, &wp_viewporter_interface, 1);
    else if (strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0)
        d->fractional_manager = wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1);
    else if (strcmp(interface, wp_cursor_shape_manager_v1_interface.name) == 0)
        d->cursor_manager = wl_registry_bind(reg, name, &wp_cursor_shape_manager_v1_interface, 1);
    else if (strcmp(interface, zwp_text_input_manager_v3_interface.name) == 0)
        d->text_manager = wl_registry_bind(reg, name, &zwp_text_input_manager_v3_interface, 1);   /* version 1: every compositor has it */
}
static void global_remove(void *data, struct wl_registry *reg, uint32_t name) { (void)data; (void)reg; (void)name; }
static const struct wl_registry_listener registry_listener = { .global = global, .global_remove = global_remove };

Display *display_open(const DisplayHandlers *handlers, void *data) {
    Display *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->h = *handlers;
    d->data = data;
    d->scale = 1;
    d->repeat_rate = DEFAULT_REPEAT_RATE;
    d->repeat_delay = DEFAULT_REPEAT_DELAY;
    d->repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    d->display = wl_display_connect(NULL);
    if (!d->display) {
        fprintf(stderr, _("pacmenu: cannot connect to a Wayland compositor\n"));
        display_close(d);
        return NULL;
    }
    d->xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    const char *locale = setlocale(LC_CTYPE, NULL);      /* main() has set it from the environment */
    d->compose_table = d->xkb ? xkb_compose_table_new_from_locale(d->xkb, locale, XKB_COMPOSE_COMPILE_NO_FLAGS) : NULL;
    if (d->compose_table) d->compose = xkb_compose_state_new(d->compose_table, XKB_COMPOSE_STATE_NO_FLAGS);

    d->registry = wl_display_get_registry(d->display);
    wl_registry_add_listener(d->registry, &registry_listener, d);
    wl_display_roundtrip(d->display);
    wl_display_roundtrip(d->display);       /* the seat's capabilities */
    if (!d->compositor || !d->shm || !d->layer_shell) {
        fprintf(stderr, _("pacmenu: the compositor has no %s\n"), !d->layer_shell ? "wlr-layer-shell" : "compositor or shm");
        display_close(d);
        return NULL;
    }
    d->text_input = pac_textinput_create(d->text_manager, d->seat, &text_sink, d);
    d->surface = wl_compositor_create_surface(d->compositor);
    if (d->viewporter && d->fractional_manager) {
        d->viewport = wp_viewporter_get_viewport(d->viewporter, d->surface);
        d->fractional = wp_fractional_scale_manager_v1_get_fractional_scale(d->fractional_manager, d->surface);
        wp_fractional_scale_v1_add_listener(d->fractional, &fractional_listener, d);
    }
    d->layer = zwlr_layer_shell_v1_get_layer_surface(d->layer_shell, d->surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "pacmenu");
    zwlr_layer_surface_v1_add_listener(d->layer, &layer_listener, d);
    zwlr_layer_surface_v1_set_anchor(d->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                               ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(d->layer, 0);        /* in the working area: beside the bars, not over them */
    zwlr_layer_surface_v1_set_keyboard_interactivity(d->layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    wl_surface_commit(d->surface);
    wl_display_roundtrip(d->display);
    return d;
}

void display_close(Display *d) {
    if (!d) return;
    pac_textinput_destroy(d->text_input);
    buffers_free(d);
    if (d->compose) xkb_compose_state_unref(d->compose);
    if (d->compose_table) xkb_compose_table_unref(d->compose_table);
    if (d->xkb_state) xkb_state_unref(d->xkb_state);
    if (d->keymap) xkb_keymap_unref(d->keymap);
    if (d->xkb) xkb_context_unref(d->xkb);
    if (d->layer) zwlr_layer_surface_v1_destroy(d->layer);
    if (d->surface) wl_surface_destroy(d->surface);
    if (d->display) {
        wl_display_flush(d->display);
        wl_display_disconnect(d->display);
    }
    if (d->repeat_fd >= 0) close(d->repeat_fd);
    free(d);
}

bool display_wait(Display *d, int timeout_ms) {
    while (wl_display_prepare_read(d->display) != 0)
        if (wl_display_dispatch_pending(d->display) < 0) return false;
    if (wl_display_flush(d->display) < 0 && errno != EAGAIN) {
        wl_display_cancel_read(d->display);
        return false;
    }
    struct pollfd fds[2] = {
        { .fd = wl_display_get_fd(d->display), .events = POLLIN },
        { .fd = d->repeat_fd, .events = POLLIN },
    };
    int r = poll(fds, 2, timeout_ms);
    if (r < 0 && errno != EINTR) {
        wl_display_cancel_read(d->display);
        return false;
    }
    if (r > 0 && (fds[0].revents & POLLIN)) {
        if (wl_display_read_events(d->display) < 0) return false;
    } else {
        wl_display_cancel_read(d->display);
    }
    if (wl_display_dispatch_pending(d->display) < 0) return false;
    if (r > 0 && (fds[1].revents & POLLIN)) {
        uint64_t expirations;
        if (read(d->repeat_fd, &expirations, sizeof expirations) == (ssize_t)sizeof expirations && d->repeat_key) {
            if (expirations > 5) expirations = 5;             /* the program was busy: not a burst of keys */
            while (expirations-- && d->repeat_key) send_key(d, d->repeat_key);
        }
    }
    return !d->closed;
}
