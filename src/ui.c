#include "ui.h"
#include "i18n.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "fcfont.h"
#include "icon_theme.h"
#include "palette.h"
#include "textdraw.h"
#include "utf8.h"

/* ---- sizes, designed at k = 1 ---- */
#define PANEL_W 1240
#define PANEL_H 800
#define PAD 28                  /* inside the panel */
#define GAP 14                  /* between tiles */
#define SEARCH_H 64
#define FOOTER_H 56
#define SECTION_H 34            /* a heading and the space under it */
#define TILE_MIN_W 270
#define ESSENTIAL_H 92
#define GROUP_H 72
#define ROW_H 80
#define FOOTER_BTN_W 150
#define MAX_FOOTER 8             /* buttons in the footer */
#define MARGIN 24               /* between the panel and the screen's edge */

static const PacPalette *pal(const Ui *ui) { return ui->set->high_contrast ? &PAC_PALETTE_HIGH : &PAC_PALETTE_NORMAL; }

/* The color of what is selected: blue (Okabe-Ito's sky blue), and also an outline, so it does
 * not depend on color alone (principle 33). */
static PacColor accent(const Ui *ui) {
    return ui->set->high_contrast ? (PacColor){ 0.45, 0.75, 1.0 } : (PacColor){ 0.55, 0.74, 1.0 };
}

/* The colors of paconf's windows, so that the menu looks like them: a near-black panel, cards a little
 * lighter, lighter again under the pointer. */
typedef struct { PacColor bg, card, hover, rule, dim; } Look;

static PacColor mix(PacColor a, PacColor b, double t) {
    return (PacColor){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

static Look look(const Ui *ui) {
    const PacPalette *p = pal(ui);
    bool high = ui->set->high_contrast;
    return (Look){
        .bg = high ? p->background : (PacColor){ 0.045, 0.045, 0.06 },
        .card = mix(p->background, p->text, high ? 0 : 0.10),
        .hover = mix(p->background, p->text, high ? 0.18 : 0.16),
        .rule = high ? p->rule : (PacColor){ 0.52, 0.53, 0.58 },
        .dim = high ? p->dim : (PacColor){ 0.78, 0.79, 0.83 },
    };
}

/* ---- the state ---- */

static void refresh_lists(Ui *ui) {
    const Catalog *c = ui->cat;
    if (ui->query.len > 0) {
        ui->list_count = catalog_search(c, ui->query.text, ui->list, MAX_LIST);
    } else if (ui->mode == MODE_GROUP) {
        ui->list_count = catalog_group_list(c, ui->group, ui->list, MAX_LIST);
    } else {
        ui->list_count = 0;
    }
}

/* Keeps the scroll inside the content. */
static void clamp_scroll(Ui *ui) {
    double most = ui->content_h > ui->body_h ? ui->content_h - ui->body_h : 0;
    if (ui->scroll > most) ui->scroll = most;
    if (ui->scroll < 0) ui->scroll = 0;
}

static void set_label(Ui *ui, double x, double y, uint8_t style, const char *text) {
    if (ui->label_count >= UI_MAX_LABELS) return;
    Label *l = &ui->label[ui->label_count++];
    l->x = x;
    l->y = y;
    l->style = style;
    snprintf(l->text, sizeof l->text, "%s", text);
}

static Cell *add_cell(Ui *ui, CellType type, int id, double x, double y, double w, double h, bool fixed, bool row) {
    if (ui->cell_count >= UI_MAX_CELLS) return NULL;
    Cell *c = &ui->cell[ui->cell_count++];
    *c = (Cell){ x, y, w, h, (int16_t)id, (uint8_t)type, fixed, row };
    return c;
}

/* A grid of tiles from the top of `y`; returns where it ends. */
static double tiles(Ui *ui, const uint16_t *ids, int count, CellType type, double y, double h, int cols) {
    double k = ui->k, gap = GAP * k;
    double w = (ui->body_w - (cols - 1) * gap) / cols;
    for (int i = 0; i < count; i++)
        add_cell(ui, type, ids[i], (i % cols) * (w + gap), y + (i / cols) * (h + gap), w, h, false, false);
    int rows = (count + cols - 1) / cols;
    return y + rows * (h + gap);
}

static void layout_home(Ui *ui) {
    double k = ui->k, y = 0;
    int cols = (int)((ui->body_w + GAP * k) / ((TILE_MIN_W + GAP) * k));
    if (cols < 1) cols = 1;
    if (ui->essentials_count > 0) {
        set_label(ui, 0, y, LABEL_SECTION, _("Essentials"));
        y = tiles(ui, ui->essentials, ui->essentials_count, CELL_ENTRY, y + SECTION_H * k, ESSENTIAL_H * k, cols);
    }
    if (ui->recent_count > 0) {
        set_label(ui, 0, y, LABEL_SECTION, _("Used lately"));
        y = tiles(ui, ui->recent, ui->recent_count, CELL_ENTRY, y + SECTION_H * k, ESSENTIAL_H * k, cols);
    }
    uint16_t groups[GROUP_COUNT];
    int n = 0;
    for (int g = 0; g < GROUP_COUNT; g++)
        if (catalog_group_size(ui->cat, (Group)g) > 0) groups[n++] = (uint16_t)g;
    if (n > 0) {
        set_label(ui, 0, y, LABEL_SECTION, _("All apps, by kind"));
        y = tiles(ui, groups, n, CELL_GROUP, y + SECTION_H * k, GROUP_H * k, cols);
    }
    ui->content_h = y - GAP * k;
}

static void layout_list(Ui *ui) {
    double k = ui->k, y = 0;
    if (ui->query.len == 0) {                   /* a group: a way back, and what it is */
        add_cell(ui, CELL_BACK, 0, 0, 0, 200 * k, 50 * k, false, false);
        set_label(ui, 224 * k, 0, LABEL_TITLE, group_name(ui->group));
        y = 66 * k;
    }
    if (ui->list_count == 0) {
        char message[sizeof ((Label *)0)->text];
        snprintf(message, sizeof message, _("Nothing found for \"%.60s\"."), ui->query.text);
        set_label(ui, 0, y + 20 * k, LABEL_MESSAGE, message);
        set_label(ui, 0, y + 56 * k, LABEL_HINT, _("Try another word, like internet, music or downloads."));
        ui->content_h = y + 90 * k;
        return;
    }
    for (int i = 0; i < ui->list_count; i++)
        add_cell(ui, CELL_ENTRY, ui->list[i], 0, y + i * (ROW_H + 6) * k, ui->body_w, ROW_H * k, false, true);
    ui->content_h = y + ui->list_count * (ROW_H + 6) * k - 6 * k;
}

static void layout_footer(Ui *ui) {
    double k = ui->k, gap = 8 * k;
    int found[MAX_FOOTER], n = 0;
    for (int i = 0; i < ui->cat->count && n < MAX_FOOTER; i++)       /* the session actions, in the catalog's order */
        if (ui->cat->entry[i].kind == KIND_ACTION) found[n++] = i;
    if (n == 0) return;
    double w = FOOTER_BTN_W * k;
    if (n * (w + gap) > ui->body_w) w = (ui->body_w - n * gap) / n;
    double x = ui->body_x + ui->body_w - n * (w + gap) + gap, y = ui->panel_y + ui->panel_h - PAD * k - FOOTER_H * k;
    for (int i = 0; i < n; i++)
        add_cell(ui, CELL_ENTRY, found[i], x + i * (w + gap), y, w, FOOTER_H * k, true, false);
}

static void layout_ask(Ui *ui) {
    double k = ui->k, w = 230 * k, h = 64 * k, gap = 20 * k;
    double x = ui->panel_x + ui->panel_w / 2 - w - gap / 2, y = ui->panel_y + ui->panel_h / 2 + 70 * k;
    add_cell(ui, CELL_YES, ui->ask, x, y, w, h, true, false);
    add_cell(ui, CELL_NO, ui->ask, x + w + gap, y, w, h, true, false);
}

static void relayout(Ui *ui) {
    double k = ui->k;
    ui->panel_w = fmin(PANEL_W * k, ui->width - 2 * MARGIN * k);
    ui->panel_h = fmin(PANEL_H * k, ui->height - 2 * MARGIN * k);
    if (ui->panel_w < 200) ui->panel_w = ui->width;
    if (ui->panel_h < 200) ui->panel_h = ui->height;
    ui->panel_x = (ui->width - ui->panel_w) / 2;
    ui->panel_y = (ui->height - ui->panel_h) / 2;
    ui->body_x = ui->panel_x + PAD * k;
    ui->body_w = ui->panel_w - 2 * PAD * k;
    ui->search_y = ui->panel_y + PAD * k;
    ui->search_h = SEARCH_H * k;
    ui->body_y = ui->panel_y + (PAD + SEARCH_H + 20) * k;
    ui->body_h = ui->panel_y + ui->panel_h - (PAD + FOOTER_H + 14) * k - ui->body_y;
    if (ui->body_h < 0) ui->body_h = 0;
    ui->cell_count = 0;
    ui->label_count = 0;
    refresh_lists(ui);

    if (ui->mode == MODE_ASK) {
        layout_ask(ui);
        ui->content_h = 0;
    } else {
        if (ui->query.len == 0 && ui->mode == MODE_HOME) layout_home(ui);
        else layout_list(ui);
        layout_footer(ui);
    }
    /* A right-to-left language: what was laid out from the left is turned over, about the middle of the body
     * (the body and the panel have the same middle). The labels are not moved: their x is the distance from the
     * start side, which draw_labels measures from the right. */
    if (ui->rtl)
        for (int i = 0; i < ui->cell_count; i++) {
            Cell *c = &ui->cell[i];
            c->x = c->fixed ? 2 * ui->body_x + ui->body_w - c->x - c->w : ui->body_w - c->x - c->w;
        }
    clamp_scroll(ui);
    if (ui->sel >= ui->cell_count) ui->sel = ui->cell_count - 1;
}

static void changed(Ui *ui);

void ui_set_preedit(Ui *ui, const char *utf8, int begin, int end) {
    if (ui->mode == MODE_ASK) utf8 = "";
    field_set_preedit(&ui->query, utf8, begin, end);
}

void ui_commit(Ui *ui, const char *utf8) {
    field_clear_preedit(&ui->query);
    if (utf8 && utf8_plain(utf8, strlen(utf8)) && ui->mode != MODE_ASK) ui_type(ui, utf8);   /* what comes from outside: whole or not at all */
}

void ui_delete_before(Ui *ui, size_t bytes) {
    if (ui->mode == MODE_ASK || field_delete_before(&ui->query, bytes) == 0) return;
    changed(ui);
}

void ui_text_field(const Ui *ui, PacTextInputField *field) {
    *field = (PacTextInputField){ .enabled = ui->mode != MODE_ASK, .purpose = PAC_TEXTINPUT_NORMAL,
                                  .x = (int)ui->caret_x, .y = (int)ui->caret_y, .w = (int)ceil(ui->caret_w), .h = (int)ceil(ui->caret_h) };
}

void ui_set_direction(Ui *ui, bool rtl) {
    if (ui->rtl == rtl) return;
    ui->rtl = rtl;
    relayout(ui);
}

/* Where a cell is in the window now. */
static void place(const Ui *ui, const Cell *c, double *x, double *y) {
    *x = c->fixed ? c->x : ui->body_x + c->x;
    *y = c->fixed ? c->y : ui->body_y + c->y - ui->scroll;
}

static void show_selected(Ui *ui) {
    if (ui->sel < 0 || ui->sel >= ui->cell_count) return;
    const Cell *c = &ui->cell[ui->sel];
    if (c->fixed) return;
    double k = ui->k;
    if (c->y - ui->scroll < 0) ui->scroll = fmax(0, c->y - (c->y < 100 * k ? c->y : SECTION_H * k));
    else if (c->y + c->h - ui->scroll > ui->body_h) ui->scroll = c->y + c->h - ui->body_h;
    clamp_scroll(ui);
}

void ui_init(Ui *ui, const Catalog *cat, const Settings *set) {
    memset(ui, 0, sizeof *ui);
    ui->cat = cat;
    ui->set = set;
    ui->k = set->text_scale;
    fonts_pick_text(set->font, ui->text_font, sizeof ui->text_font);
    fonts_pick_symbols(ui->text_font, ui->symbol_font, sizeof ui->symbol_font);
    ui->width = 1280;
    ui->height = 720;
    ui->essentials_count = catalog_pick(cat, set, ui->essentials, MAX_ESSENTIALS);
    ui->recent_count = catalog_recent(cat, ui->essentials, ui->essentials_count, ui->recent, MAX_RECENT);
    relayout(ui);
}

void ui_set_account(Ui *ui, const char *user, cairo_surface_t *avatar) {
    bool show = user && settings_show_account(ui->set);
    snprintf(ui->user, sizeof ui->user, "%s", show ? user : "");
    ui->avatar = show ? avatar : NULL;
}

void ui_resize(Ui *ui, int width, int height) {
    double fit = fmin(width / 1600.0, height / 900.0);
    ui->width = width;
    ui->height = height;
    ui->k = ui->set->text_scale * (fit < 0.8 ? 0.8 : fit > 1.35 ? 1.35 : fit);
    relayout(ui);
}

const char *ui_query(const Ui *ui) { return ui->query.text; }

/* ---- keys ---- */

static void changed(Ui *ui) {
    ui->sel = 0;
    ui->scroll = 0;
    relayout(ui);
    /* A group starts with a way back, but Enter should open the first app, not go back. */
    if (ui->mode == MODE_GROUP && ui->query.len == 0 && ui->list_count > 0) ui->sel = 1;
    /* Nothing found: nothing has the focus, so that Enter does not open what is in the footer. */
    if (ui->query.len > 0 && ui->list_count == 0) ui->sel = -1;
}

static UiResult go_home(Ui *ui) {
    ui->mode = MODE_HOME;
    changed(ui);
    return UI_REDRAW;
}

static UiResult activate(Ui *ui, int index) {
    if (index < 0 || index >= ui->cell_count) return UI_IDLE;
    const Cell *c = &ui->cell[index];
    switch (c->type) {
    case CELL_GROUP:
        ui->mode = MODE_GROUP;
        ui->group = (Group)c->id;
        changed(ui);
        return UI_REDRAW;
    case CELL_BACK:
    case CELL_NO:
        return go_home(ui);
    case CELL_YES:
        ui->run = c->id;
        return UI_RUN;
    default:
        if (ui->cat->entry[c->id].confirm) {        /* hard to undo: asks a second time */
            ui->ask = c->id;
            ui->mode = MODE_ASK;
            changed(ui);
            return UI_REDRAW;
        }
        ui->run = c->id;
        return UI_RUN;
    }
}

/* Where a cell is for the arrow keys: its middle, as if nothing were scrolled. The footer is taken
 * to be one row below all that scrolls, and its x is made relative to the body like the others. */
static void centre(const Ui *ui, const Cell *c, double *x, double *y) {
    double below = (ui->content_h > ui->body_h ? ui->content_h : ui->body_h) + 40 * ui->k;
    *x = (c->fixed ? c->x - ui->body_x : c->x) + c->w / 2;
    *y = (c->fixed ? below : c->y) + c->h / 2;
}

/* The cell to go to from the focused one in a direction (dx, dy: -1, 0 or 1): up and down go to the
 * nearest row and, in it, the cell nearest across; left and right to the nearest in the same row.
 * -1 if there is none. */
static int neighbour(const Ui *ui, int dx, int dy) {
    if (ui->sel < 0 || ui->sel >= ui->cell_count) return ui->cell_count > 0 ? 0 : -1;
    const Cell *s = &ui->cell[ui->sel];
    double sx, sy, tol = s->h / 2;
    centre(ui, s, &sx, &sy);
    int best = -1;
    double best_main = 0, best_cross = 0;
    for (int i = 0; i < ui->cell_count; i++) {
        if (i == ui->sel) continue;
        double x, y;
        centre(ui, &ui->cell[i], &x, &y);
        if (dy) {
            double main = (y - sy) * dy, cross = fabs(x - sx);
            if (main < tol) continue;                       /* not in another row, in that direction */
            if (best < 0 || main < best_main - tol || (main <= best_main + tol && cross < best_cross)) {
                best = i;
                best_main = main;
                best_cross = cross;
            }
        } else {
            double main = (x - sx) * dx;
            if (fabs(y - sy) > tol || main <= 0) continue;  /* not in this row, in that direction */
            if (best < 0 || main < best_main) {
                best = i;
                best_main = main;
            }
        }
    }
    if (best < 0 && dx && !s->row) {                        /* the end of a row of tiles: the next row's, or the one before's */
        int next = ui->sel + (ui->rtl ? -dx : dx);          /* the order of reading: right to left in an rtl language */
        if (next >= 0 && next < ui->cell_count && ui->cell[next].fixed == s->fixed) best = next;
    }
    return best;
}

static UiResult move_to(Ui *ui, int index) {
    if (index < 0 || index == ui->sel) return UI_IDLE;
    ui->sel = index;
    show_selected(ui);
    return UI_REDRAW;
}

/* Where the sections of the first screen begin, as indexes of cells: Essentials, Used lately, the
 * kinds of apps, the footer. Only those that exist. */
static int section_starts(const Ui *ui, int *start) {
    int n = 0, at = 0;
    if (ui->essentials_count > 0) { start[n++] = at; at += ui->essentials_count; }
    if (ui->recent_count > 0) { start[n++] = at; at += ui->recent_count; }
    if (at < ui->cell_count && ui->cell[at].type == CELL_GROUP) start[n++] = at;
    for (int i = at; i < ui->cell_count; i++)
        if (ui->cell[i].fixed) { start[n++] = i; break; }
    return n;
}

/* Page Down and Page Up on the first screen: to the first of the next or the previous section. */
static UiResult move_section(Ui *ui, int step) {
    int start[4], n = section_starts(ui, start), now = -1;
    for (int i = 0; i < n; i++)
        if (start[i] <= ui->sel) now = i;
    int to = now + step;
    return to >= 0 && to < n ? move_to(ui, start[to]) : UI_IDLE;
}

void ui_type(Ui *ui, const char *utf8) {
    if (ui->query.len + strlen(utf8) >= QUERY_MAX) return;
    if (field_append(&ui->query, utf8)) changed(ui);
}

UiResult ui_key(Ui *ui, uint32_t keysym, const char *text, bool ctrl, bool shift) {
    switch (keysym) {
    case XKB_KEY_Escape:
        if (ui->mode == MODE_ASK) return go_home(ui);
        if (ui->query.len > 0) {
            field_clear(&ui->query);
            changed(ui);
            return UI_REDRAW;
        }
        return ui->mode == MODE_GROUP ? go_home(ui) : UI_CLOSE;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        return activate(ui, ui->sel);
    case XKB_KEY_BackSpace:
        if (ui->mode == MODE_ASK) return UI_IDLE;
        if (ui->query.len == 0) return ui->mode == MODE_GROUP ? go_home(ui) : UI_IDLE;
        break;   /* it edits the query, below */
    case XKB_KEY_Up: return move_to(ui, neighbour(ui, 0, -1));
    case XKB_KEY_Down: return move_to(ui, neighbour(ui, 0, 1));
    case XKB_KEY_Left: return move_to(ui, neighbour(ui, -1, 0));
    case XKB_KEY_Right: return move_to(ui, neighbour(ui, 1, 0));
    case XKB_KEY_ISO_Left_Tab:
    case XKB_KEY_Tab:
        if (shift || keysym == XKB_KEY_ISO_Left_Tab) return move_to(ui, ui->sel > 0 ? ui->sel - 1 : ui->cell_count - 1);
        return move_to(ui, ui->sel + 1 < ui->cell_count ? ui->sel + 1 : 0);
    case XKB_KEY_Home: return move_to(ui, 0);
    case XKB_KEY_End: {
        int last = ui->cell_count - 1;
        while (last > 0 && ui->cell[last].fixed) last--;    /* the end of the list, not the footer */
        return move_to(ui, last);
    }
    case XKB_KEY_Page_Down:
    case XKB_KEY_Page_Up: {
        if (ui->mode == MODE_HOME && ui->query.len == 0) return move_section(ui, keysym == XKB_KEY_Page_Down ? 1 : -1);
        int step = keysym == XKB_KEY_Page_Down ? 1 : -1, at = ui->sel;
        double y = ui->cell[at].y;
        while (at + step >= 0 && at + step < ui->cell_count && !ui->cell[at + step].fixed &&
               fabs(ui->cell[at + step].y - y) < ui->body_h * 0.8)
            at += step;
        return move_to(ui, at);
    }
    default:
        break;
    }
    if (ui->mode == MODE_ASK) return UI_IDLE;
    /* The editing keys are the shared ones, so that this field behaves like the others. */
    FieldKey edit = field_edit_key(&ui->query, &(FieldKeyEvent){ keysym, text, 0, 0, ctrl ? FIELD_CTRL : 0 }, QUERY_MAX - 1);
    if (edit == FIELD_KEY_EDITED) changed(ui);
    return edit == FIELD_KEY_IGNORED ? UI_IDLE : UI_REDRAW;
}

/* ---- the pointer ---- */

static int cell_at(const Ui *ui, double x, double y) {
    bool in_body = x >= ui->body_x && x < ui->body_x + ui->body_w && y >= ui->body_y && y < ui->body_y + ui->body_h;
    for (int i = 0; i < ui->cell_count; i++) {
        const Cell *c = &ui->cell[i];
        if (!c->fixed && !in_body) continue;
        double cx, cy;
        place(ui, c, &cx, &cy);
        if (x >= cx && x < cx + c->w && y >= cy && y < cy + c->h) return i;
    }
    return -1;
}

bool ui_clickable(const Ui *ui, double x, double y) { return cell_at(ui, x, y) >= 0; }

/* The scrollbar's thumb: its top and height, and the left edge of the part that takes the pointer (wider than what is drawn). */
static bool bar_geometry(const Ui *ui, double *at, double *bar, double *x0) {
    if (ui->content_h <= ui->body_h || ui->body_h <= 0) return false;
    double k = ui->k;
    *bar = ui->body_h * ui->body_h / ui->content_h;
    *at = (ui->body_h - *bar) * ui->scroll / (ui->content_h - ui->body_h);
    *x0 = (ui->rtl ? ui->body_x - 13 * k : ui->body_x + ui->body_w + 8 * k) - 6 * k;
    return true;
}

/* Puts the thumb's top at y. */
static UiResult bar_to(Ui *ui, double y) {
    double at, bar, x0, old = ui->scroll, room;
    if (!bar_geometry(ui, &at, &bar, &x0) || (room = ui->body_h - bar) <= 0) return UI_IDLE;
    ui->scroll = (y - ui->bar_grab - ui->body_y) / room * (ui->content_h - ui->body_h);
    clamp_scroll(ui);
    return ui->scroll != old ? UI_REDRAW : UI_IDLE;
}

void ui_release(Ui *ui) { ui->bar_drag = false; }

UiResult ui_motion(Ui *ui, double x, double y) {
    if (ui->bar_drag) return bar_to(ui, y);
    int at = cell_at(ui, x, y);
    if (at < 0 || at == ui->sel) return UI_IDLE;
    ui->sel = at;
    return UI_REDRAW;
}

UiResult ui_click(Ui *ui, double x, double y) {
    double top, bar, x0;
    if (bar_geometry(ui, &top, &bar, &x0) && x >= x0 && x < x0 + 18 * ui->k && y >= ui->body_y && y < ui->body_y + ui->body_h) {
        ui->bar_drag = true;
        ui->bar_grab = y >= ui->body_y + top && y < ui->body_y + top + bar ? y - ui->body_y - top : bar / 2;   /* on the track: the thumb comes to the pointer */
        return bar_to(ui, y);
    }
    int at = cell_at(ui, x, y);
    if (at >= 0) return activate(ui, at);
    bool inside = x >= ui->panel_x && x < ui->panel_x + ui->panel_w && y >= ui->panel_y && y < ui->panel_y + ui->panel_h;
    return inside ? UI_IDLE : UI_CLOSE;         /* a click outside the panel puts the menu away */
}

UiResult ui_scroll(Ui *ui, double dy) {
    double old = ui->scroll;
    ui->scroll += dy;
    clamp_scroll(ui);
    return ui->scroll != old ? UI_REDRAW : UI_IDLE;
}

/* ---- drawing ---- */

static void rect(cairo_t *cr, double x, double y, double w, double h) {
    cairo_new_path(cr);
    cairo_rectangle(cr, x, y, w, h);
}

static void rrect(cairo_t *cr, double x, double y, double w, double h, double r) {
    cairo_new_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

static void color(cairo_t *cr, PacColor c, double alpha) { cairo_set_source_rgba(cr, c.r, c.g, c.b, alpha); }

/* The text font, regular and bold, as faces that textdraw.h shapes with: the file fontconfig has for the
 * family. Loaded the first time one is wanted; Cairo's own lookup stands in where there is no file. */
static cairo_font_face_t *font_face[2];
static char font_family[2][96];

static cairo_font_face_t *text_face(const Ui *ui, bool bold) {
    int i = bold;
    if (font_face[i] && strcmp(font_family[i], ui->text_font) == 0) return font_face[i];
    if (font_face[i]) cairo_font_face_destroy(font_face[i]);
    snprintf(font_family[i], sizeof font_family[i], "%s", ui->text_font);
    char path[512];
    int index = 0;
    font_face[i] = pac_font_init() && font_file(ui->text_font, bold, path, sizeof path, &index) ? pac_font_load(path, NULL, index) : NULL;
    if (!font_face[i])
        font_face[i] = cairo_toy_font_face_create(ui->text_font, CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    return font_face[i];
}

void ui_fonts_finish(void) {
    pac_font_finish(font_face, 2);
    font_face[0] = font_face[1] = NULL;
}

static void font(cairo_t *cr, const Ui *ui, double size, bool bold) {
    cairo_set_font_face(cr, text_face(ui, bold));
    cairo_set_font_size(cr, size);
}

/* `text` cut with an ellipsis to fit `width`, written to out. */
static void fit(cairo_t *cr, const char *text, double width, char *out, size_t size) {
    pac_font_fit(cr, text, width, false, out, size);
}

/* Text with its left edge at x and the middle of its line at y. */
static void text_at(cairo_t *cr, double x, double y, const char *text) {
    cairo_font_extents_t fe;
    cairo_font_extents(cr, &fe);
    cairo_move_to(cr, x, y + (fe.ascent - fe.descent) / 2);
    pac_font_show(cr, text);
}

/* Where something `w` wide is, `off` from the start edge of a box at x0 that is w0 wide: the left edge in a
 * left-to-right language, the right one in the others. */
static double side(const Ui *ui, double x0, double w0, double off, double w) {
    return ui->rtl ? x0 + w0 - off - w : x0 + off;
}

/* The same turned over: the x of a point drawn from the left, in the box x0, w0. */
static double flip(const Ui *ui, double x0, double w0, double v) {
    return ui->rtl ? 2 * x0 + w0 - v : v;
}

/* Text in the box at x that is `width` wide, with the middle of its line at y: at the start side of the box,
 * which is the left in a left-to-right language and the right in the others. */
static void text_fit(cairo_t *cr, const Ui *ui, double x, double y, double width, const char *text) {
    char buf[320];
    fit(cr, text, width, buf, sizeof buf);
    text_at(cr, ui->rtl ? x + width - pac_font_width(cr, buf) : x, y, buf);
}

static void draw_letter(cairo_t *cr, const Ui *ui, const char *name, double x, double y, double size);

/* The Nerd Font symbol that stands for one of the menu's own icons (the kinds of apps, the folders,
 * the session), so that they look alike; 0 for any other, which is an app's own picture. */
static uint32_t symbol_of(const char *spec) {
    static const struct { const char *spec; uint32_t code; } map[] = {
        { "applications-internet", 0xF0AC }, { "applications-office", 0xF15C }, { "applications-multimedia", 0xF001 },
        { "applications-graphics", 0xF03E }, { "applications-games", 0xF11B }, { "applications-development", 0xF121 },
        { "applications-education", 0xF19D }, { "preferences-system", 0xF013 }, { "applications-system", 0xF108 },
        { "applications-utilities", 0xF0AD }, { "applications-other|applications-utilities", 0xF009 },
        { "user-home|folder", 0xF015 }, { "folder-documents|folder", 0xF15B }, { "folder-download|folder", 0xF019 },
        { "folder-pictures|folder", 0xF03E }, { "folder-music|folder", 0xF001 }, { "folder-videos|folder", 0xF03D },
        { "user-desktop|folder", 0xF108 }, { "folder", 0xF07B },
        { "go-previous", 0xF060 }, { "system-lock-screen", 0xF023 }, { "system-log-out", 0xF08B },
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (strcmp(spec, map[i].spec) == 0) return map[i].code;
    return 0;
}

/* One symbol of the Nerd Font, centered in the square of size at x, y. False if there is no such font. */
/* The symbols that point somewhere or lean to a side: turned over in a right-to-left language, as the menu is
 * (back, leave, the magnifying glass). The others (a lock, a folder, a gear) look the same either way. */
static bool directional(uint32_t code) {
    return code == 0xF060 || code == 0xF08B || code == 0xF002;
}

static bool draw_symbol(cairo_t *cr, const Ui *ui, uint32_t code, double x, double y, double size, PacColor c) {
    if (!ui->symbol_font[0]) return false;
    char s[5] = { (char)(0xE0 | code >> 12), (char)(0x80 | (code >> 6 & 0x3F)), (char)(0x80 | (code & 0x3F)), 0, 0 };
    cairo_select_font_face(cr, ui->symbol_font, CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size * 0.8);
    cairo_text_extents_t e;
    cairo_text_extents(cr, s, &e);
    color(cr, c, 1);
    cairo_save(cr);
    if (ui->rtl && directional(code)) {                 /* turned over about the middle of its square */
        cairo_translate(cr, x + size / 2, 0);
        cairo_scale(cr, -1, 1);
        cairo_translate(cr, -(x + size / 2), 0);
    }
    cairo_move_to(cr, x + (size - e.x_advance) / 2, y + size / 2 - (e.y_bearing + e.height / 2));
    cairo_show_text(cr, s);
    cairo_restore(cr);
    return true;
}

/* The picture of an icon, size logical pixels wide at x, y; a letter on a colored square when the
 * theme has none. */
static void draw_icon(cairo_t *cr, const Ui *ui, const char *spec, const char *name, double x, double y, double size, double scale) {
    cairo_surface_t *s;
    bool symbolic;
    uint32_t code = symbol_of(spec);
    if (code && draw_symbol(cr, ui, code, x, y, size, pal(ui)->text)) return;
    int px = (int)ceil(size * scale);
    IconState st = icon_get(spec, px, &s, &symbolic);
    if (st == ICON_READY) {
        cairo_save(cr);
        cairo_translate(cr, round(x * scale) / scale, round(y * scale) / scale);
        cairo_scale(cr, 1 / scale, 1 / scale);
        if (symbolic) {
            color(cr, pal(ui)->text, 1);
            cairo_mask_surface(cr, s, 0, 0);
        } else {
            cairo_set_source_surface(cr, s, 0, 0);
            cairo_paint(cr);
        }
        cairo_restore(cr);
        return;
    }
    if (st == ICON_PENDING) return;
    draw_letter(cr, ui, name, x, y, size);
}

/* A letter on a colored square, the color from the name. */
static void draw_letter(cairo_t *cr, const Ui *ui, const char *name, double x, double y, double size) {
    static const PacColor tints[] = {
        { 0.90, 0.62, 0.00 }, { 0.34, 0.71, 0.91 }, { 0.00, 0.62, 0.45 },
        { 0.94, 0.89, 0.26 }, { 0.80, 0.47, 0.65 }, { 0.84, 0.37, 0.00 },
    };
    unsigned h = 0;
    for (const char *p = name; *p; p++) h = h * 31 + (unsigned char)*p;
    PacColor t = ui->set->high_contrast ? (PacColor){ 1, 1, 1 } : tints[h % (sizeof tints / sizeof *tints)];
    rect(cr, x, y, size, size);
    color(cr, t, 1);
    cairo_fill(cr);
    char letter[8] = "?";
    size_t n = 1;
    if (name[0]) {
        while (name[n] && ((unsigned char)name[n] & 0xC0) == 0x80 && n < 4) n++;
        memcpy(letter, name, n);
        letter[0] = (char)((name[0] >= 'a' && name[0] <= 'z') ? name[0] - 32 : name[0]);
        letter[n] = '\0';
    }
    font(cr, ui, size * 0.5, true);
    cairo_set_source_rgb(cr, 0.07, 0.07, 0.09);
    text_at(cr, x + (size - pac_font_width(cr, letter)) / 2, y + size / 2, letter);
}

/* The background of a cell: a card, lighter under the pointer, and a ring in the accent color on the one
 * with the focus. A cell that can lose the person's work (Leave) turns red only when it has the focus or the pointer. */
static void draw_frame(cairo_t *cr, const Ui *ui, double x, double y, double w, double h, bool selected, bool danger) {
    Look l = look(ui);
    double k = ui->k;
    PacColor err = pal(ui)->error;
    danger = danger && selected;
    rrect(cr, x, y, w, h, 8 * k);
    color(cr, danger ? mix(selected ? l.hover : l.card, err, 0.22) : selected ? l.hover : l.card, 1);
    cairo_fill(cr);
    if (selected) {
        color(cr, accent(ui), 1);
        cairo_set_line_width(cr, 2 * k);
        rrect(cr, x + k, y + k, w - 2 * k, h - 2 * k, 8 * k);
    } else {
        color(cr, danger ? err : l.rule, 1);
        cairo_set_line_width(cr, k);
        rrect(cr, x + 0.5 * k, y + 0.5 * k, w - k, h - k, 8 * k);
    }
    cairo_stroke(cr);
}

typedef struct { const char *name, *desc, *icon, *tag; } Item;

/* Leaving ends the session, and what the other apps have not saved with it. */
static bool is_danger(const Ui *ui, const Cell *c) {
    return c->type == CELL_ENTRY && ui->cat->entry[c->id].action == ACTION_LOGOUT;
}

static Item item_of(const Ui *ui, const Cell *c, char *buf, size_t size) {
    Item it = { "", "", "folder", "" };
    if (c->type == CELL_BACK) {
        it = (Item){ _("Back"), "", "go-previous", "" };
    } else if (c->type == CELL_GROUP) {
        int n = catalog_group_size(ui->cat, (Group)c->id);
        snprintf(buf, size, ngettext("%d app", "%d apps", n), n);
        it = (Item){ group_name((Group)c->id), buf, group_icon((Group)c->id), "" };
    } else if (c->type == CELL_ENTRY) {
        const Entry *e = &ui->cat->entry[c->id];
        const char *tag = e->kind == KIND_FOLDER ? _("Folder") : e->kind == KIND_ACTION ? _("Session") : group_name((Group)e->group);
        it = (Item){ e->name, e->desc[0] ? e->desc : tag, e->icon, tag };
    }
    return it;
}

static void draw_cell(cairo_t *cr, const Ui *ui, const Cell *c, double x, double y, bool selected, double scale) {
    const PacPalette *p = pal(ui);
    double k = ui->k;
    char buf[64];
    Item it = item_of(ui, c, buf, sizeof buf);
    draw_frame(cr, ui, x, y, c->w, c->h, selected, is_danger(ui, c));
    if (c->fixed || c->type == CELL_BACK) {             /* a button of the footer, or the way back: quiet and small */
        double icon = 26 * k, room = c->w - icon - 38 * k;
        draw_icon(cr, ui, it.icon, it.name, side(ui, x, c->w, 14 * k, icon), y + (c->h - icon) / 2, icon, scale);
        font(cr, ui, 14 * k, false);
        color(cr, look(ui).dim, 1);
        text_fit(cr, ui, side(ui, x, c->w, 14 * k + icon + 10 * k, room), y + c->h / 2, room, it.name);
        return;
    }
    double icon = (c->row ? 52 : c->h > 80 * k ? 60 : 44) * k, left = 18 * k;
    draw_icon(cr, ui, it.icon, it.name, side(ui, x, c->w, left, icon), y + (c->h - icon) / 2, icon, scale);
    double start = left + icon + 16 * k, end = 16 * k, tag_w = 0;      /* from the start edge, and from the end edge */
    if (c->row && it.tag[0]) {                          /* what kind of thing it is, at the end */
        font(cr, ui, 13 * k, false);
        double tag_text_w = pac_font_width(cr, it.tag);
        tag_w = tag_text_w + 16 * k;
        color(cr, look(ui).dim, 1);
        text_at(cr, side(ui, x, c->w, c->w - end - tag_text_w, tag_text_w), y + c->h / 2, it.tag);   /* `end` from the far edge */
    }
    double room = c->w - start - end - tag_w, tx = side(ui, x, c->w, start, room);
    double name_size = (c->row ? 20 : 18) * k;
    font(cr, ui, name_size, true);
    color(cr, p->text, 1);
    text_fit(cr, ui, tx, y + c->h / 2 - 12 * k, room, it.name);
    font(cr, ui, 14.5 * k, false);
    color(cr, look(ui).dim, 1);
    text_fit(cr, ui, tx, y + c->h / 2 + 13 * k, room, it.desc);
}

static bool composing_now(const char *preedit) { return preedit[0] != '\0'; }

static void draw_search(cairo_t *cr, Ui *ui) {
    const PacPalette *p = pal(ui);
    double k = ui->k, x = ui->body_x, y = ui->search_y, w = ui->body_w, h = ui->search_h;
    Look l = look(ui);
    rrect(cr, x, y, w, h, 8 * k);
    color(cr, l.card, 1);
    cairo_fill(cr);
    color(cr, ui->set->high_contrast ? p->text : l.rule, 1);
    cairo_set_line_width(cr, (ui->set->high_contrast ? 2 : 1) * k);
    rrect(cr, x + 0.5 * k, y + 0.5 * k, w - k, h - k, 8 * k);
    cairo_stroke(cr);

    color(cr, look(ui).dim, 1);                               /* the magnifying glass, at the start side */
    if (!draw_symbol(cr, ui, 0xF002, side(ui, x, w, 16 * k, 36 * k), y + (h - 36 * k) / 2, 36 * k, p->dim)) {
        cairo_set_line_width(cr, 3 * k);
        cairo_arc(cr, flip(ui, x, w, x + 34 * k), y + h / 2 - 3 * k, 9 * k, 0, 2 * M_PI);
        cairo_stroke(cr);
        cairo_move_to(cr, flip(ui, x, w, x + 40.5 * k), y + h / 2 + 3.5 * k);
        cairo_line_to(cr, flip(ui, x, w, x + 48 * k), y + h / 2 + 11 * k);
        cairo_stroke(cr);
    }

    double room = w - 100 * k, caret;                   /* the left edge of the caret */
    const char *preedit = field_preedit(&ui->query);    /* what an input method is composing, if anything */
    font(cr, ui, 26 * k, false);
    if (ui->query.len == 0 && !preedit[0]) {
        color(cr, look(ui).dim, 1);
        text_fit(cr, ui, side(ui, x, w, 76 * k, room), y + h / 2, room, _("Search apps, folders and settings"));
        caret = ui->rtl ? x + w - 66 * k - 4.5 * k : x + 66 * k + 2 * k;      /* the start of the line, at its start side */
    } else {
        color(cr, p->text, 1);
        char composed[QUERY_MAX + FIELD_PREEDIT_MAX + 8], buf[sizeof composed];
        snprintf(composed, sizeof composed, "%s%s", ui->query.text, preedit);
        pac_font_fit(cr, composed, room, preedit[0] != '\0', buf, sizeof buf);   /* what is being composed stays in view */
        double box = side(ui, x, w, 66 * k, room), text_x = ui->rtl ? box + room - pac_font_width(cr, buf) : box;
        text_at(cr, text_x, y + h / 2, buf);
        if (composing_now(preedit)) {
            /* The composing part is underlined, and the part the input method is on (its cursor, when it spans some)
             * more; the cursor is inside it, or none is drawn when the input method asks for none. */
            cairo_font_extents_t fe;
            cairo_font_extents(cr, &fe);
            double cursor = pac_font_preedit(cr, text_x, y + h / 2 + (fe.ascent - fe.descent) / 2 + 4 * k, buf, strlen(preedit),
                                             ui->query.preedit_begin, ui->query.preedit_end, 1.5 * k);
            caret = isnan(cursor) ? -1e9 : cursor - 1.25 * k;
        } else {
            /* The caret, always there: nothing blinks. At the end of what was typed, where the layout puts it: at the
             * right of left-to-right letters and at the left of right-to-left ones, in either language of the menu. */
            caret = pac_font_caret_x(cr, text_x, buf, 2 * k, 2.5 * k);
        }
    }
    ui->caret_x = caret > -1e8 ? caret : x + 66 * k;     /* for the input method's window of candidates */
    ui->caret_y = y + h / 2 - 15 * k;
    ui->caret_w = 2.5 * k;
    ui->caret_h = 30 * k;
    if (caret > -1e8) {
        color(cr, accent(ui), 1);
        cairo_rectangle(cr, caret, y + h / 2 - 15 * k, 2.5 * k, 30 * k);
        cairo_fill(cr);
    }
}

static void draw_labels(cairo_t *cr, const Ui *ui) {
    const PacPalette *p = pal(ui);
    double k = ui->k;
    for (int i = 0; i < ui->label_count; i++) {
        const Label *l = &ui->label[i];
        double y = l->y + (l->style == LABEL_SECTION ? 12 : l->style == LABEL_TITLE ? 25 : 0) * k;
        switch (l->style) {
        case LABEL_SECTION: font(cr, ui, 15 * k, true); color(cr, look(ui).dim, 1); break;
        case LABEL_TITLE: font(cr, ui, 30 * k, true); color(cr, p->text, 1); break;
        case LABEL_MESSAGE: font(cr, ui, 22 * k, true); color(cr, p->text, 1); break;
        default: font(cr, ui, 16 * k, false); color(cr, look(ui).dim, 1); break;
        }
        text_fit(cr, ui, ui->rtl ? 0 : l->x, y, ui->body_w - l->x, l->text);   /* the box ends where the start offset says */
    }
}

static void draw_scrollbar(cairo_t *cr, const Ui *ui) {
    if (ui->content_h <= ui->body_h) return;
    double k = ui->k, track = ui->body_h, bar = track * ui->body_h / ui->content_h;
    double at = (track - bar) * ui->scroll / (ui->content_h - ui->body_h);
    rrect(cr, ui->rtl ? ui->body_x - 13 * k : ui->body_x + ui->body_w + 8 * k, ui->body_y + at, 5 * k, bar, 2.5 * k);
    color(cr, look(ui).dim, 0.8);
    cairo_fill(cr);
}

static void draw_question(cairo_t *cr, const Ui *ui, double scale) {
    const PacPalette *p = pal(ui);
    const Entry *e = &ui->cat->entry[ui->ask];
    double k = ui->k, mid = ui->panel_x + ui->panel_w / 2, top = ui->panel_y + ui->panel_h / 2 - 190 * k;
    char buf[160];
    draw_icon(cr, ui, e->icon, e->name, mid - 48 * k, top, 96 * k, scale);
    /* TRANSLATORS: asks whether to do what the name says, such as "Leave?"; keep the %s, and use your
     * language's question marks. It is also what is said aloud. */
    snprintf(buf, sizeof buf, _("%s?"), e->name);
    font(cr, ui, 38 * k, true);
    color(cr, p->text, 1);
    text_at(cr, mid - pac_font_width(cr, buf) / 2, top + 150 * k, buf);
    font(cr, ui, 20 * k, false);
    color(cr, look(ui).dim, 1);
    text_at(cr, mid - pac_font_width(cr, e->desc) / 2, top + 196 * k, e->desc);
    for (int i = 0; i < ui->cell_count; i++) {
        const Cell *c = &ui->cell[i];
        bool yes = c->type == CELL_YES, sel = i == ui->sel;
        draw_frame(cr, ui, c->x, c->y, c->w, c->h, sel, yes);
        font(cr, ui, 22 * k, true);
        color(cr, yes ? p->error : p->text, 1);        /* and the word: color is not the only sign */
        const char *label = yes ? e->name : _("Cancel");
        text_at(cr, c->x + (c->w - pac_font_width(cr, label)) / 2, c->y + c->h / 2, label);
    }
}

/* Bottom left: the picture and the name of who is logged in. */
static void draw_account(cairo_t *cr, const Ui *ui) {
    if (!ui->user[0]) return;
    double k = ui->k, size = 40 * k, y = ui->panel_y + ui->panel_h - PAD * k - FOOTER_H * k / 2 - size / 2;
    double x = side(ui, ui->body_x, ui->body_w, 0, size);
    int px = ui->avatar ? cairo_image_surface_get_width(ui->avatar) : 0;
    if (px > 0) {
        cairo_save(cr);
        cairo_translate(cr, x, y);
        cairo_scale(cr, size / px, size / px);
        cairo_set_source_surface(cr, ui->avatar, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        draw_letter(cr, ui, ui->user, x, y, size);
    }
    font(cr, ui, 16 * k, false);
    color(cr, pal(ui)->text, 1);
    text_fit(cr, ui, side(ui, ui->body_x, ui->body_w, size + 12 * k, 200 * k), y + size / 2, 200 * k, ui->user);
}

void ui_draw(Ui *ui, cairo_t *cr, double scale) {
    double k = ui->k;
    icons_new_frame();

    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, ui->set->high_contrast ? 0.8 : 0.5);   /* the scrim over the desktop */
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    Look l = look(ui);
    rrect(cr, ui->panel_x, ui->panel_y, ui->panel_w, ui->panel_h, 14 * k);
    color(cr, l.bg, 0.98);
    cairo_fill(cr);
    color(cr, l.rule, 1);
    cairo_set_line_width(cr, k);
    rrect(cr, ui->panel_x + 0.5 * k, ui->panel_y + 0.5 * k, ui->panel_w - k, ui->panel_h - k, 14 * k);
    cairo_stroke(cr);

    if (ui->mode == MODE_ASK) {
        draw_question(cr, ui, scale);
        return;
    }
    draw_search(cr, ui);

    cairo_save(cr);                                     /* the part that scrolls */
    cairo_rectangle(cr, ui->body_x - 6 * k, ui->body_y, ui->body_w + 12 * k, ui->body_h);
    cairo_clip(cr);
    cairo_translate(cr, ui->body_x, ui->body_y - ui->scroll);     /* from here on, cells and labels are in body coordinates */
    draw_labels(cr, ui);
    for (int i = 0; i < ui->cell_count; i++) {
        const Cell *c = &ui->cell[i];
        if (c->fixed) continue;
        double y = c->y - ui->scroll;
        if (y + c->h < 0 || y > ui->body_h) continue;   /* what is not seen is not drawn, nor its icon loaded */
        draw_cell(cr, ui, c, c->x, c->y, i == ui->sel, scale);
    }
    cairo_restore(cr);
    draw_scrollbar(cr, ui);

    for (int i = 0; i < ui->cell_count; i++)
        if (ui->cell[i].fixed) draw_cell(cr, ui, &ui->cell[i], ui->cell[i].x, ui->cell[i].y, i == ui->sel, scale);
    if (ui->mode != MODE_ASK) draw_account(cr, ui);

}

void ui_announce(const Ui *ui, char *lead, size_t lead_size, char *name, size_t name_size, char *desc, size_t desc_size) {
    lead[0] = name[0] = desc[0] = '\0';
    if (ui->mode == MODE_ASK) snprintf(lead, lead_size, _("%s?"), ui->cat->entry[ui->ask].name);
    else if (ui->query.len > 0)
        snprintf(lead, lead_size, ui->list_count == 0 ? _("Nothing found.") : ngettext("%d result.", "%d results.", ui->list_count), ui->list_count);
    else if (ui->mode == MODE_GROUP)
        /* TRANSLATORS: said aloud: the name of the section that was opened, with the full stop of your language. */
        snprintf(lead, lead_size, _("%s."), group_name(ui->group));
    if (ui->sel < 0 || ui->sel >= ui->cell_count) return;
    const Cell *c = &ui->cell[ui->sel];
    if (c->type == CELL_BACK) snprintf(name, name_size, "%s", _("Back"));
    else if (c->type == CELL_NO) snprintf(name, name_size, "%s", _("Cancel"));
    else if (c->type == CELL_YES) snprintf(name, name_size, "%s", ui->cat->entry[ui->ask].name);
    else {
        char buf[64];
        Item it = item_of(ui, c, buf, sizeof buf);
        snprintf(name, name_size, "%s", it.name);
        snprintf(desc, desc_size, "%s", it.desc);
    }
}
