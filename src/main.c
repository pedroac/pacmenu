/* pacmenu: a menu for the desktop: apps, folders and the session, found by looking or by typing. */
#include <cairo.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "catalog.h"
#include "config_file.h"
#include "display.h"
#include "icon_theme.h"
#include "launch.h"
#include "settings.h"
#include "speech.h"
#include "account.h"
#include "i18n.h"
#include "textdraw.h"
#include "ui.h"
#include "usage.h"

#define VERSION "0.1"

static Catalog catalog;     /* about 1 MiB, in static memory that is only used as far as it is filled */
static Ui ui;
static Usage usage;
static Settings settings;

typedef struct {
    Display *display;
    bool dirty, running;
    bool speaking;          /* speech is on and connected */
    char heard_query[QUERY_MAX + 1];    /* the search when speech was last planned: a change of it is typing */
} App;


/* ---- opening something ---- */

/* The command for an entry, in a terminal if the app wants one. */
static bool command_for(const Entry *e, char *out, size_t size) {
    if (e->kind == KIND_APP && e->terminal) return launch_in_terminal(settings.terminal, e->command, out, size);
    return snprintf(out, size, "%s", e->command) < (int)size;
}

static bool run_entry(int index) {
    const Entry *e = &catalog.entry[index];
    char command[2048];
    if (!command_for(e, command, sizeof command)) {
        fprintf(stderr, _("pacmenu: cannot open %s: %s\n"), e->name, e->terminal ? _("there is no terminal") : _("the command is too long"));
        return false;
    }
    if (!launch_run(command)) {
        fprintf(stderr, _("pacmenu: cannot start %s\n"), e->name);
        return false;
    }
    if (settings.remember && catalog_remembered(e)) {      /* what was opened, to show it first next time */
        char path[1024];
        usage_bump(&usage, e->id);
        if (usage_path(path, sizeof path) && !usage_save(&usage, path))
            fprintf(stderr, _("pacmenu: cannot write %s\n"), path);
    }
    return true;
}

/* ---- from the compositor ---- */

/* Plans what to say for the state: the pacommon code says it when things have been still for a
 * moment (longer while typing than while moving about). */
static void speak(App *app, const char *intro, const char *outro) {
    if (!app->speaking) return;
    char lead[128], name[128], desc[256], rest[300];
    ui_announce(&ui, lead, sizeof lead, name, sizeof name, desc, sizeof desc);
    snprintf(rest, sizeof rest, "%s%s%s", desc, desc[0] && outro[0] ? " " : "", outro);
    unsigned settle = SPEECH_NAV_DEBOUNCE_MS;
    if (strcmp(ui_query(&ui), app->heard_query) != 0) {     /* typing: one sound for the lot */
        snprintf(app->heard_query, sizeof app->heard_query, "%s", ui_query(&ui));
        settle = SPEECH_DEBOUNCE_MS;
    }
    speech_announce(&(SpeechAnnounce){ .intro = intro, .lead = lead, .name = name, .desc = rest,
                                       .settle_ms = settle, .desc_ms = SPEECH_DESC_DELAY_MS });
}

static void handle_result(App *app, UiResult r) {
    if (r == UI_REDRAW) {
        app->dirty = true;
        speak(app, "", "");
    }
    else if (r == UI_CLOSE) app->running = false;
    else if (r == UI_RUN) {
        run_entry(ui.run);
        app->running = false;
    }
}

static void on_resize(void *data, int width, int height, double scale) {
    App *app = data;
    (void)scale;
    ui_resize(&ui, width, height);
    app->dirty = true;
}

static void on_key(void *data, uint32_t keysym, const char *text, bool ctrl, bool shift) {
    handle_result(data, ui_key(&ui, keysym, text, ctrl, shift));
}

static bool on_motion(void *data, double x, double y) {
    handle_result(data, ui_motion(&ui, x, y));
    return ui_clickable(&ui, x, y);
}

static void on_button(void *data, double x, double y) { handle_result(data, ui_click(&ui, x, y)); }

static void on_release(void *data) { (void)data; ui_release(&ui); }

static void on_axis(void *data, double dy) { handle_result(data, ui_scroll(&ui, dy * 2)); }

static void on_closed(void *data) { ((App *)data)->running = false; }

/* An input method composing text (Chinese, Japanese, Korean...): what it shows is drawn after what was typed. */
static void on_preedit(void *data, const char *utf8, int begin, int end) {
    ui_set_preedit(&ui, utf8, begin, end);
    ((App *)data)->dirty = true;
}

static void on_commit_text(void *data, const char *utf8) {
    ui_commit(&ui, utf8);
    ((App *)data)->dirty = true;
}

static void on_delete_before(void *data, size_t bytes) {
    ui_delete_before(&ui, bytes);
    ((App *)data)->dirty = true;
}

/* ---- a picture of the menu, with no compositor ---- */

static bool screenshot(const char *file, int width, int height, const char *query) {
    ui_resize(&ui, width, height);
    if (query) ui_type(&ui, query);
    cairo_surface_t *menu = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t *cr = cairo_create(menu);
    for (int frame = 0; frame < 200; frame++) {          /* icons that are not ready come in the next frames */
        ui_draw(&ui, cr, 1);
        if (!icons_pending()) break;
    }
    cairo_destroy(cr);
    /* The menu has a see-through scrim over the desktop: put it on a plain one. */
    cairo_surface_t *out = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cr = cairo_create(out);
    cairo_set_source_rgb(cr, 0.22, 0.33, 0.45);
    cairo_paint(cr);
    cairo_set_source_surface(cr, menu, 0, 0);
    cairo_paint(cr);
    cairo_destroy(cr);
    bool ok = cairo_surface_write_to_png(out, file) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(menu);
    cairo_surface_destroy(out);
    if (!ok) fprintf(stderr, _("pacmenu: cannot write %s\n"), file);
    return ok;
}

/* ---- starting ---- */

static void usage_text(const char *prog) {
    printf(_("Usage: %s [options]\n"), prog);
    fputs(_("  -C         high contrast: black and white\n"), stdout);
    fputs(_("  -t SCALE   text size, 0.5 to 2.5 (default 1)\n"), stdout);
    fputs(_("  -h         this help\n"), stdout);
    fputs(_("  --screenshot FILE [--size WxH] [--query TEXT]\n"
            "             draw the menu to a PNG file, without a compositor\n"), stdout);
    fputs(_("Settings are in pacmenu.conf: see pacmenu.conf in /usr/share/doc/pacmenu.\n"), stdout);
}

/* One pacmenu at a time: an exclusive lock on a file in the runtime folder, held until the process
 * ends (the kernel drops it even after a crash). Close-on-exec, so what is opened does not keep it. */
static bool lock_instance(void) {
    char path[256];
    const char *run = getenv("XDG_RUNTIME_DIR");
    if (run && run[0] == '/') snprintf(path, sizeof path, "%s/pacmenu.lock", run);
    else snprintf(path, sizeof path, "/tmp/pacmenu-%u.lock", (unsigned)getuid());
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return true;                    /* no place for a lock: better to run than not */
    return flock(fd, LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK;
}

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    i18n_init();
    settings_defaults(&settings);
    settings_load(&settings);
    if (!i18n_set_language(settings.language))
        fprintf(stderr, _("pacmenu: cannot use the language \"%s\"\n"), settings.language);

    const char *shot = NULL, *query = NULL;
    int width = 1920, height = 1080;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage_text(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "-C") == 0) {
            settings_set("contrast", "high", &settings);
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            if (!settings_set("text_scale", argv[++i], &settings)) {
                fprintf(stderr, _("pacmenu: text size must be from %.1f to %.1f\n"), PAC_TEXT_SCALE_MIN, PAC_TEXT_SCALE_MAX);
                return 2;
            }
        } else if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            shot = argv[++i];
        } else if (strcmp(argv[i], "--query") == 0 && i + 1 < argc) {
            query = argv[++i];
        } else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &width, &height) != 2 || width < 200 || height < 200 || width > 8192 || height > 8192) {
                fprintf(stderr, _("pacmenu: --size is WIDTHxHEIGHT, like 1920x1080\n"));
                return 2;
            }
        } else {
            fprintf(stderr, _("pacmenu: unknown option %s (try -h)\n"), argv[i]);
            return 2;
        }
    }

    if (!shot && !lock_instance()) return 0;        /* already running */

    const char *language = settings.language[0] ? settings.language : getenv("LC_ALL");
    if (!language || !language[0]) language = getenv("LC_MESSAGES");
    if (!language || !language[0]) language = getenv("LANG");
    DesktopLang lang;
    desktop_lang(&lang, language);
    pac_font_set_language(language);                /* for the shaping, and for which Chinese face draws the ideographs */

    catalog_init(&catalog);
    catalog_scan_apps(&catalog, &lang);
    catalog_add_folders(&catalog);
    catalog_add_actions(&catalog, &settings);
    catalog_add_commands(&catalog, &settings);
    catalog_read_defaults(&catalog);
    char path[1024];
    if (settings.remember && usage_path(path, sizeof path)) {
        if (!usage_load(&usage, path)) fprintf(stderr, _("pacmenu: ignoring %s: it is not private to you\n"), path);
        catalog_apply_usage(&catalog, &usage);
    }
    icons_init(settings.theme_icons, "pacmenu");
    ui_init(&ui, &catalog, &settings);
    ui_set_direction(&ui, pac_text_language_rtl(language));   /* a right-to-left language mirrors the menu */
    icons_set_direction(pac_text_language_rtl(language));     /* and takes the right-to-left variants of the icons */
    cairo_surface_t *avatar = NULL;
    char user[64];
    if (settings_show_account(&settings) && account_name(user, sizeof user)) {
        avatar = account_avatar(user, 96);
        ui_set_account(&ui, user, avatar);
    }

    if (shot) {
        bool ok = screenshot(shot, width, height, query);
        ui_fonts_finish();
        return ok ? 0 : 1;
    }

    signal(SIGCHLD, SIG_IGN);       /* what is opened is never waited for */
    App app = { .running = true, .dirty = true };
    DisplayHandlers handlers = {
        .resize = on_resize, .key = on_key, .motion = on_motion, .button = on_button, .release = on_release, .axis = on_axis, .closed = on_closed,
        .preedit = on_preedit, .commit_text = on_commit_text, .delete_before = on_delete_before,
    };
    if (settings.speech) {
        app.speaking = speech_open("pacmenu", settings.language);
        if (app.speaking) {
            char hello[128] = "";
            if (ui.user[0]) snprintf(hello, sizeof hello, _("Logged in as %s."), ui.user);
            speak(&app, hello, _("Type to search. Page Down and Page Up change section."));
        }
    }
    app.display = display_open(&handlers, &app);
    if (!app.display) return 1;

    while (app.running) {
        if (app.dirty && display_configured(app.display)) {
            double scale;
            cairo_t *cr = display_begin(app.display, &scale);
            if (cr) {
                ui_draw(&ui, cr, scale);
                display_commit(app.display, cr);
                PacTextInputField field;                    /* the input method: where the cursor of the search is now */
                ui_text_field(&ui, &field);
                display_set_text_field(app.display, &field);
                app.dirty = icons_pending();                /* more icons are waiting for the next frame */
            }
        }
        int wait = speech_next_ms();
        if (app.dirty && display_buffer_free(app.display)) wait = 0;
        if (!display_wait(app.display, wait)) break;
        speech_tick();
    }
    display_close(app.display);
    speech_close();
    if (avatar) cairo_surface_destroy(avatar);
    icons_free();
    ui_fonts_finish();
    return 0;
}
