#ifndef UI_H
#define UI_H

#include <cairo.h>
#include <stdbool.h>
#include <stdint.h>
#include "catalog.h"
#include "field.h"
#include "settings.h"
#include "textinput_wayland.h"
#include "tunables.h"

/* What the menu shows and does, with no Wayland in it: the state, the layout, the keys and the
 * drawing, so that it can be tested, and drawn to a PNG (--screenshot).
 *
 * The data: what is on the screen is a list of cells (a rectangle and what it opens), made again
 * from the state after every change, and read in order for drawing, for the pointer and for the
 * arrow keys. Body cells are in the scrolled part and have y from its top; the footer cells (log
 * out, ...) do not scroll. At most UI_MAX_CELLS. */

#define UI_MAX_CELLS (MAX_LIST + 64)
#define UI_MAX_LABELS 8

typedef enum { CELL_ENTRY, CELL_GROUP, CELL_BACK, CELL_YES, CELL_NO } CellType;

typedef struct {
    double x, y, w, h;          /* logical pixels: in the body (scrolled) or, if fixed, in the window */
    int16_t id;                 /* the entry (CELL_ENTRY) or the group (CELL_GROUP) */
    uint8_t type;
    bool fixed;                 /* not in the scrolled part: the footer, the buttons of a question */
    bool row;                   /* drawn as a row of a list, not as a tile */
} Cell;

/* A piece of text that is not a cell: a heading, or a message. */
typedef struct {
    double x, y;
    char text[96];
    uint8_t style;
} Label;
enum { LABEL_SECTION, LABEL_TITLE, LABEL_MESSAGE, LABEL_HINT };

typedef enum { MODE_HOME, MODE_GROUP, MODE_ASK } Mode;

typedef struct {
    const Catalog *cat;
    const Settings *set;
    Field query;
    Mode mode;
    Group group;
    int ask;                    /* the entry the question (MODE_ASK) is about */

    uint16_t list[MAX_LIST];    /* the results of a search, or the apps of a group */
    int list_count;
    uint16_t essentials[MAX_ESSENTIALS];
    int essentials_count;
    uint16_t recent[MAX_RECENT];
    int recent_count;

    int width, height;          /* of the window, logical pixels */
    double k;                   /* sizes are designed at k = 1 */
    double panel_x, panel_y, panel_w, panel_h;
    double body_x, body_y, body_w, body_h, content_h, scroll;
    bool bar_drag;              /* the scrollbar is being dragged, taken bar_grab below the top of its thumb */
    double bar_grab;
    double search_y, search_h;  /* the search box: as wide as the body */
    Cell cell[UI_MAX_CELLS];
    int cell_count;
    Label label[UI_MAX_LABELS];
    int label_count;
    int sel;                    /* the cell with the focus; -1 none */
    int run;                    /* the entry to open after UI_RUN */
    char text_font[128];        /* the family of the text */
    char symbol_font[128];      /* the family of the symbols (a Nerd Font); empty: no symbols */
    char user[64];              /* who is logged in, shown at the start side of the footer; empty: nothing is shown */
    cairo_surface_t *avatar;    /* their picture, or NULL; not owned */
    bool rtl;                   /* a right-to-left language: the layout is mirrored (ui_set_direction) */
    double caret_x, caret_y, caret_w, caret_h;   /* where the cursor of the search was drawn, for the input method */
} Ui;

typedef enum { UI_IDLE, UI_REDRAW, UI_CLOSE, UI_RUN } UiResult;

void ui_init(Ui *ui, const Catalog *cat, const Settings *set);
/* For a right-to-left language (Arabic, Hebrew, Persian...) the whole menu is mirrored, not only its lines of
 * text: the tiles start at the right, an icon is at the right of its text, the search icon and the scrollbar and
 * the footer change sides, and the arrow keys follow what is seen. Call it before the first draw, and again if
 * the language changes; false is the default. */
void ui_set_direction(Ui *ui, bool rtl);

/* An input method (Chinese, Japanese, Korean...) composes text in the search box: the preedit is shown after what was
 * typed, underlined, with its cursor, and is not part of the search until it is committed. ui_commit types what it
 * commits; ui_delete_before deletes at the end of the search. A question (MODE_ASK) takes none. */
void ui_set_preedit(Ui *ui, const char *utf8, int begin, int end);
void ui_commit(Ui *ui, const char *utf8);
void ui_delete_before(Ui *ui, size_t bytes);
/* Which field the input method is for, and where its cursor is as last drawn: for display_set_text_field. */
void ui_text_field(const Ui *ui, PacTextInputField *field);
/* Releases the fonts the drawing loaded (textdraw.h). Call once, when nothing will be drawn again. */
void ui_fonts_finish(void);
/* Who is running the menu, for the bottom left: shown only with resources and privacy normal.
 * The picture is not copied and must outlive the Ui. */
void ui_set_account(Ui *ui, const char *user, cairo_surface_t *avatar);
/* What a person who cannot see the screen needs to hear for the current state, in three parts: the
 * lead (the question when one is asked, the number of results, or the section), the name of what has
 * the focus, and what it is, to be told a little later. Only what is on the screen, and never the
 * text typed. Each is empty if there is nothing to say. */
void ui_announce(const Ui *ui, char *lead, size_t lead_size, char *name, size_t name_size, char *desc, size_t desc_size);
void ui_resize(Ui *ui, int width, int height);
/* Types text into the search line, as the keys would (for --screenshot and the tests). */
void ui_type(Ui *ui, const char *utf8);

/* A key: keysym is an XKB_KEY_* value; text what it types ("" if nothing). */
UiResult ui_key(Ui *ui, uint32_t keysym, const char *text, bool ctrl, bool shift);
/* The pointer, in logical pixels of the window. */
UiResult ui_motion(Ui *ui, double x, double y);
UiResult ui_click(Ui *ui, double x, double y);
/* The left button came up: ends the dragging of the scrollbar. */
void ui_release(Ui *ui);
UiResult ui_scroll(Ui *ui, double dy);
/* True if the pointer is over something that can be clicked, for the cursor's shape. */
bool ui_clickable(const Ui *ui, double x, double y);

/* Draws everything into cr, which is scaled so that one unit is a logical pixel; `scale` is the
 * device pixels per logical pixel, for the icons. */
void ui_draw(Ui *ui, cairo_t *cr, double scale);

/* The text of the search line. */
const char *ui_query(const Ui *ui);

#endif
