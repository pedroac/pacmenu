#ifndef DISPLAY_H
#define DISPLAY_H

#include <cairo.h>
#include <stdbool.h>
#include <stdint.h>
#include "textinput_wayland.h"

/* The connection to the compositor and the one surface of the menu: a wlr-layer-shell surface over
 * the whole screen, on the overlay layer, with the keyboard to itself. Drawn at the output's scale
 * through viewporter and fractional-scale, so that text stays sharp; without them at scale 1. */

typedef struct Display Display;

typedef struct {
    /* The size of the surface in logical pixels, and the buffer pixels per logical pixel. */
    void (*resize)(void *data, int width, int height, double scale);
    /* A key went down or repeated: keysym is an XKB_KEY_* value, text what it types (UTF-8, may be empty). */
    void (*key)(void *data, uint32_t keysym, const char *text, bool ctrl, bool shift);
    /* The pointer moved; returns whether something that can be clicked is there. */
    bool (*motion)(void *data, double x, double y);
    void (*button)(void *data, double x, double y);       /* the left button went down */
    void (*release)(void *data);                          /* the left button came up. May be NULL */
    void (*axis)(void *data, double dy);                  /* the wheel, in logical pixels */
    void (*closed)(void *data);                           /* the compositor took the surface away */
    /* An input method (for Chinese, Japanese, Korean, ...) is composing text: show it after what was typed, underlined; ""
     * removes it. begin and end are the cursor in it, in bytes, or -1 and -1 for none. May be NULL. */
    void (*preedit)(void *data, const char *utf8, int begin, int end);
    void (*commit_text)(void *data, const char *utf8);    /* text to type, from an input method. May be NULL */
    void (*delete_before)(void *data, size_t bytes);      /* delete this many bytes before the cursor. May be NULL */
} DisplayHandlers;

/* Connects and shows the surface. Returns NULL, having said why on stderr, if there is no
 * compositor or it has no wlr-layer-shell. */
Display *display_open(const DisplayHandlers *handlers, void *data);
void display_close(Display *d);

/* Draws a frame: returns a Cairo context scaled to logical pixels, or NULL if the surface has no
 * size yet or the compositor still holds both buffers (a redraw is asked for when one is let go:
 * display_wait returns true). display_commit shows what was drawn and destroys the context. */
cairo_t *display_begin(Display *d, double *scale);
void display_commit(Display *d, cairo_t *cr);

/* Waits up to timeout_ms (-1: forever) for events and handles them. Returns false if the
 * connection broke. `*frame_free` is set when a buffer was let go. */
bool display_wait(Display *d, int timeout_ms);
bool display_buffer_free(const Display *d);

/* Whether the compositor has sent a size yet. */
bool display_configured(const Display *d);
/* The pointer is over something clickable: the hand, else the arrow. */
void display_set_pointer_hand(Display *d, bool hand);

/* Tells the input method which field has the focus and where its cursor is (call it after drawing: it only sends what
 * changed). Nothing happens if the compositor has no input methods. */
void display_set_text_field(Display *d, const PacTextInputField *field);

#endif
