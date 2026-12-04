/* Unit tests for what needs no Wayland connection: the parsers, the search, the catalog, the
 * remembered usage, the settings and the menu's state and keys. Run by `make test`. */
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "catalog.h"
#include "desktop.h"
#include "i18n.h"
#include "icon_theme.h"
#include "launch.h"
#include "paths.h"
#include "search.h"
#include "settings.h"
#include "textdraw.h"
#include "ui.h"
#include "usage.h"

static int failures, checks;

/* LeakSanitizer (make sanitize): Cairo keeps the fontconfig pattern of a font family it was asked for
 * (the symbols' toy font face) for the whole run. It is the only thing ignored; a face of ours that is
 * not freed is still reported. Not called otherwise. */
const char *__lsan_default_suppressions(void) { return "leak:FcPatternDuplicate\n"; }

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { checks++; const char *x_ = (a), *y_ = (b); \
    if (strcmp(x_, y_) != 0) { failures++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, x_, y_); } } while (0)

static Catalog cat;     /* big: static, like the program's */
static Settings set;

/* ---- search ---- */

static void test_fold(void) {
    char out[64];
    search_fold("Câmera ÀÉÎÕÜ Ñandú", out, sizeof out);
    CHECK_STR(out, "camera aeiou nandu");
    search_fold("a\xC3\x97" "b", out, sizeof out);                  /* the multiplication sign is not a letter: kept */
    CHECK_STR(out, "a\xC3\x97" "b");
    search_fold("ABCDEFGH", out, 5);                                /* cut to fit, ended */
    CHECK_STR(out, "abcd");
    CHECK(search_fold("x", out, 0) == 0);
    search_fold("\xC3", out, sizeof out);                           /* a lone lead byte is kept, not read past */
    CHECK(strlen(out) == 1);
    search_fold("Ok\xC3\xFF", out, sizeof out);                     /* a bad second byte */
    CHECK(strncmp(out, "ok", 2) == 0);
}

static void test_score(void) {
    Query q;
    query_parse(&q, "  Fire  FOX ");
    CHECK(q.count == 2);
    CHECK_STR(q.word[0], "fire");
    CHECK_STR(q.word[1], "fox");

    query_parse(&q, "fire");
    int in_name = search_score(&q, "firefox", "web browser");
    int word_start = search_score(&q, "mozilla firefox", "web browser");
    int inside = search_score(&q, "campfire", "web browser");
    int other = search_score(&q, "browser", "fire web");
    CHECK(in_name > word_start && word_start > inside && inside > 0);
    CHECK(other > 0 && other < inside + 1);
    CHECK(search_score(&q, "browser", "web") == 0);

    query_parse(&q, "web fox");
    CHECK(search_score(&q, "firefox", "web browser") > 0);
    CHECK(search_score(&q, "firefox", "mail") == 0);                /* every word must be found */

    query_parse(&q, "");
    CHECK(q.count == 0 && search_score(&q, "a", "b") == 0);

    char many[512] = "";
    for (int i = 0; i < 100; i++) strcat(many, "w ");
    query_parse(&q, many);
    CHECK(q.count == QUERY_WORDS);
    char longword[300];
    memset(longword, 'x', sizeof longword - 1);
    longword[sizeof longword - 1] = '\0';
    query_parse(&q, longword);
    CHECK(q.count == 1 && strlen(q.word[0]) < sizeof q.word[0]);
}

/* ---- .desktop files ---- */

static void test_desktop(void) {
    DesktopLang pt, none;
    desktop_lang(&pt, "pt_BR.UTF-8");
    desktop_lang(&none, NULL);
    CHECK_STR(pt.full, "pt_BR");
    CHECK_STR(pt.base, "pt");

    char text[] =
        "# a comment\n[Desktop Entry]\nType=Application\nName=Files\nName[pt]=Arquivos\nName[pt_BR]=Meus arquivos\n"
        "Name[de]=Dateien\nGenericName=File Manager\nComment=Browse\\sfiles.\nKeywords=folder;explorer;\n"
        "Categories=System;FileManager;\nIcon=system-file-manager\nExec=nautilus %U\nTerminal=false\n"
        "[Desktop Action new]\nName=New window\nExec=nautilus --new-window\n";
    DesktopEntry e;
    CHECK(desktop_parse(text, &pt, &e));
    CHECK(e.shown);
    CHECK_STR(e.name, "Meus arquivos");
    CHECK_STR(e.generic, "File Manager");
    CHECK_STR(e.comment, "Browse files.");
    CHECK_STR(e.exec, "nautilus %U");
    CHECK_STR(e.icon, "system-file-manager");
    CHECK(!e.terminal);

    char again[] = "[Desktop Entry]\nType=Application\nName=Files\nName[pt]=Arquivos\nName[pt_BR]=Meus\nExec=f\n";
    CHECK(desktop_parse(again, &none, &e) && strcmp(e.name, "Files") == 0);
    char base[] = "[Desktop Entry]\nType=Application\nName=Files\nName[pt]=Arquivos\nExec=f\n";
    DesktopLang pt_pt;
    desktop_lang(&pt_pt, "pt_PT");
    CHECK(desktop_parse(base, &pt_pt, &e) && strcmp(e.name, "Arquivos") == 0);   /* the language, when the country has none */

    char hidden1[] = "[Desktop Entry]\nType=Application\nName=A\nExec=a\nNoDisplay=true\n";
    CHECK(desktop_parse(hidden1, &none, &e) && !e.shown);
    char hidden2[] = "[Desktop Entry]\nType=Application\nName=A\nExec=a\nHidden=true\n";
    CHECK(desktop_parse(hidden2, &none, &e) && !e.shown);
    char only[] = "[Desktop Entry]\nType=Application\nName=A\nExec=a\nOnlyShowIn=GNOME;\n";
    CHECK(desktop_parse(only, &none, &e) && !e.shown);
    char link[] = "[Desktop Entry]\nType=Link\nName=A\nURL=http://x\n";
    CHECK(!desktop_parse(link, &none, &e));
    char none_group[] = "[Other]\nType=Application\nName=A\nExec=a\n";
    CHECK(!desktop_parse(none_group, &none, &e));
    char noexec[] = "[Desktop Entry]\nType=Application\nName=A\n";
    CHECK(desktop_parse(noexec, &none, &e) && !e.shown);
    char crlf[] = "[Desktop Entry]\r\nType=Application\r\nName=A\r\nExec=a\r\nTerminal=true\r\n";
    CHECK(desktop_parse(crlf, &none, &e) && e.shown && e.terminal && strcmp(e.name, "A") == 0);

    /* hostile: a long exec is refused whole (a cut command would run something else), a long name is cut at a character */
    char big[4096];
    strcpy(big, "[Desktop Entry]\nType=Application\nName=");
    for (int i = 0; i < 300; i++) strcat(big, "\xC3\xA9");
    strcat(big, "\nExec=");
    for (int i = 0; i < 1000; i++) strcat(big, "x");
    strcat(big, "\n");
    CHECK(desktop_parse(big, &none, &e) && !e.shown);
    CHECK(strlen(e.name) < sizeof e.name && strlen(e.name) % 2 == 0);                  /* not in the middle of an e-acute */
    char empty[] = "";
    CHECK(!desktop_parse(empty, &none, &e));
    char junk[] = "[Desktop Entry\n=\n=[\nName[=x\nName[]=y\n[Desktop Entry]\nType=Application\nName=ok\nExec=a\n";
    CHECK(desktop_parse(junk, &none, &e) && e.shown);

    char cmd[64];
    CHECK(desktop_command("firefox %u", cmd, sizeof cmd) && strcmp(cmd, "firefox") == 0);
    CHECK(desktop_command("  env A=1 app --x %F %%done ", cmd, sizeof cmd) && strcmp(cmd, "env A=1 app --x  %done") == 0);
    CHECK(!desktop_command("%U", cmd, sizeof cmd));
    CHECK(!desktop_command("abcdefghij", cmd, 5));
    CHECK(desktop_command("a %", cmd, sizeof cmd) && strcmp(cmd, "a %") == 0);          /* a lone % at the end is text */
    CHECK(desktop_has_item("Network;WebBrowser;", "WebBrowser"));
    CHECK(!desktop_has_item("Network;WebBrowser;", "Web"));
    CHECK(!desktop_has_item("", "x"));
}

/* ---- the catalog ---- */

static void add_app(const char *id, const char *body) {
    DesktopLang none;
    char text[2048];
    desktop_lang(&none, NULL);
    snprintf(text, sizeof text, "[Desktop Entry]\nType=Application\n%s", body);
    CHECK(catalog_add_desktop(&cat, id, text, &none));
}

static void fill_catalog(void) {
    catalog_init(&cat);
    add_app("firefox.desktop", "Name=Firefox\nGenericName=Web Browser\nCategories=Network;WebBrowser;\nExec=firefox %u\nIcon=firefox\n");
    add_app("chromium.desktop", "Name=Chromium\nGenericName=Web Browser\nCategories=Network;WebBrowser;\nExec=chromium\n");
    add_app("mail.desktop", "Name=Thunderbird\nGenericName=Mail Client\nCategories=Network;Email;\nExec=thunderbird\n");
    add_app("kitty.desktop", "Name=kitty\nComment=Fast terminal. More text\nCategories=System;TerminalEmulator;\nExec=kitty\n");
    add_app("vim.desktop", "Name=Vim\nCategories=Utility;TextEditor;\nExec=vim\nTerminal=true\n");
    add_app("chess.desktop", "Name=Chess\nCategories=Game;BoardGame;\nExec=chess\n");
    add_app("camera.desktop", "Name=C\xC3\xA2mera\nCategories=Graphics;Photography;\nExec=cam\n");
    add_app("gimp.desktop", "Name=GIMP\nGenericName=Image Editor\nKeywords=photo;paint;\nCategories=Graphics;RasterGraphics;\nExec=gimp\n");
    add_app("settings.desktop", "Name=Settings\nCategories=Settings;\nExec=settings\n");
    add_app("tool.desktop", "Name=Tool\nCategories=Utility;\nExec=tool\n");
    add_app("odd.desktop", "Name=Odd\nExec=odd\n");
    settings_defaults(&set);
    catalog_add_actions(&cat, &set);
    Entry down = { .id = "folder:downloads", .name = "Downloads", .desc = "Files from the internet", .icon = "folder",
                   .command = "xdg-open /tmp", .kind = KIND_FOLDER, .group = GROUP_NONE };
    catalog_add(&cat, &down, "downloads download files");
    Entry pics = { .id = "folder:pictures", .name = "Pictures", .desc = "Photos and images", .icon = "folder",
                   .command = "xdg-open /tmp", .kind = KIND_FOLDER, .group = GROUP_NONE };
    catalog_add(&cat, &pics, "pictures images photos");
}

static int top(const char *typed) {
    uint16_t out[MAX_LIST];
    return catalog_search(&cat, typed, out, MAX_LIST) > 0 ? out[0] : -1;
}

static void test_catalog(void) {
    fill_catalog();
    CHECK(catalog_find(&cat, "firefox.desktop") >= 0);
    CHECK(catalog_find(&cat, "nothing.desktop") < 0);
    const Entry *ff = &cat.entry[catalog_find(&cat, "firefox.desktop")];
    CHECK_STR(ff->command, "firefox");
    CHECK_STR(ff->desc, "Web Browser");
    CHECK(ff->group == GROUP_INTERNET);
    const Entry *kitty = &cat.entry[catalog_find(&cat, "kitty.desktop")];
    CHECK_STR(kitty->desc, "Fast terminal");                    /* no generic name: the first sentence of the comment */
    CHECK(kitty->group == GROUP_TOOLS);                         /* a terminal is a tool, not "System" */
    CHECK(cat.entry[catalog_find(&cat, "vim.desktop")].terminal);
    CHECK(cat.entry[catalog_find(&cat, "odd.desktop")].group == GROUP_OTHER);
    CHECK_STR(cat.entry[catalog_find(&cat, "odd.desktop")].desc, "Other");
    CHECK(catalog_group_of("Game;ArcadeGame;") == GROUP_GAMES);
    CHECK(catalog_group_of("Settings;System;") == GROUP_SETTINGS);
    CHECK(catalog_group_of("Utility;Development;") == GROUP_PROGRAMMING);

    /* what people type, not what the app is called */
    CHECK(top("internet") >= 0 && cat.entry[top("internet")].group == GROUP_INTERNET);
    CHECK(top("browser") == catalog_find(&cat, "firefox.desktop") || top("browser") == catalog_find(&cat, "chromium.desktop"));
    CHECK(top("game") == catalog_find(&cat, "chess.desktop"));
    CHECK(top("downloads") == catalog_find(&cat, "folder:downloads"));
    CHECK(top("images") == catalog_find(&cat, "folder:pictures"));      /* the folder comes before the apps that show images */
    CHECK(top("camera") == catalog_find(&cat, "camera.desktop"));
    CHECK(top("CAMERA") == catalog_find(&cat, "camera.desktop"));       /* case and accents do not matter */
    CHECK(top("c\xC3\xA2mera") == catalog_find(&cat, "camera.desktop"));
    CHECK(top("sign out") == catalog_find(&cat, "action:logout"));
    CHECK(top("photo paint") == catalog_find(&cat, "gimp.desktop"));    /* every word, wherever it is */
    CHECK(top("zzzz") < 0);
    CHECK(top("") < 0);
    CHECK(top("terminal") == catalog_find(&cat, "kitty.desktop"));

    /* using an app moves it up */
    uint16_t out[MAX_LIST];
    int n = catalog_search(&cat, "web", out, MAX_LIST);
    CHECK(n >= 2);                      /* the browsers, and the other things of the internet */
    int chromium = catalog_find(&cat, "chromium.desktop");
    cat.entry[chromium].uses = 5;
    catalog_search(&cat, "web", out, MAX_LIST);
    CHECK(out[0] == chromium);
    cat.entry[chromium].uses = 0;

    /* groups */
    CHECK(catalog_group_size(&cat, GROUP_INTERNET) == 3);
    CHECK(catalog_group_size(&cat, GROUP_GAMES) == 1);
    CHECK(catalog_group_size(&cat, GROUP_LEARNING) == 0);
    n = catalog_group_list(&cat, GROUP_INTERNET, out, MAX_LIST);
    CHECK(n == 3 && strcmp(cat.entry[out[0]].name, "Chromium") == 0);   /* by name when none is used */
    cat.entry[catalog_find(&cat, "mail.desktop")].uses = 3;
    catalog_group_list(&cat, GROUP_INTERNET, out, MAX_LIST);
    CHECK(strcmp(cat.entry[out[0]].name, "Thunderbird") == 0);          /* the used one first */
    cat.entry[catalog_find(&cat, "mail.desktop")].uses = 0;
    CHECK(strcmp(group_name(GROUP_GAMES), "Games") == 0 && group_icon(GROUP_COUNT)[0] != '\0');

    /* roles: the person's choice, else the most used, else by name */
    CHECK(catalog_role(&cat, "browser") == chromium);                   /* alphabetical */
    cat.entry[catalog_find(&cat, "firefox.desktop")].uses = 1;
    CHECK(catalog_role(&cat, "browser") == catalog_find(&cat, "firefox.desktop"));
    snprintf(cat.default_app[0], sizeof cat.default_app[0], "chromium.desktop");
    CHECK(catalog_role(&cat, "browser") == chromium);
    snprintf(cat.default_app[0], sizeof cat.default_app[0], "gone.desktop");   /* a choice that is not installed */
    CHECK(catalog_role(&cat, "browser") == catalog_find(&cat, "firefox.desktop"));
    cat.default_app[0][0] = '\0';
    CHECK(catalog_role(&cat, "terminal") == catalog_find(&cat, "kitty.desktop"));
    CHECK(catalog_role(&cat, "texteditor") == catalog_find(&cat, "vim.desktop"));
    CHECK(catalog_role(&cat, "editor") < 0);                            /* no aliases */
    CHECK(catalog_role(&cat, "photomanager") == catalog_find(&cat, "camera.desktop"));   /* Categories=Photography */
    CHECK(catalog_role(&cat, "spreadsheet") < 0);
    CHECK(catalog_role(&cat, "files") < 0);
    CHECK(catalog_role(&cat, "downloads") == catalog_find(&cat, "folder:downloads"));
    CHECK(catalog_role(&cat, "logout") == catalog_find(&cat, "action:logout"));
    CHECK(catalog_role(&cat, "gimp.desktop") == catalog_find(&cat, "gimp.desktop"));
    CHECK(catalog_role(&cat, "") < 0);

    uint16_t pick[8];
    Settings es;
    settings_defaults(&es);
    CHECK(settings_set("essentials", "browser", &es) && es.essentials_count == 1);   /* the first line replaces the defaults */
    CHECK(settings_set("essentials", "nothing", &es) && settings_set("essentials", "downloads", &es));
    CHECK(settings_set("essentials", "browser", &es) && settings_set("essentials", "kitty.desktop", &es));
    n = catalog_pick(&cat, &es, pick, 8);
    CHECK(n == 3);                                                      /* what is missing and repeats are left out */
    CHECK(pick[1] == catalog_find(&cat, "folder:downloads"));
    CHECK(catalog_pick(&cat, &es, pick, 2) == 2);                       /* at most max */

    /* auto: the most used app not yet chosen; auto KIND: of a role or a kind of app; exec: a command */
    settings_defaults(&es);
    cat.entry[catalog_find(&cat, "firefox.desktop")].uses = 0;
    CHECK(settings_set("essentials", "auto", &es));
    CHECK(catalog_pick(&cat, &es, pick, 8) == 0);                       /* nothing was used yet */
    cat.entry[catalog_find(&cat, "gimp.desktop")].uses = 5;
    cat.entry[catalog_find(&cat, "chess.desktop")].uses = 9;
    CHECK(settings_set("essentials", "auto", &es) && settings_set("essentials", "auto browser", &es));
    CHECK(settings_set("essentials", "auto  games", &es) && settings_set("essentials", "auto nonsense", &es));
    CHECK(settings_set("essentials", "autofocus", &es));
    n = catalog_pick(&cat, &es, pick, 8);
    CHECK(n == 3 && pick[0] == catalog_find(&cat, "chess.desktop"));    /* the most used first, then the next one */
    CHECK(pick[1] == catalog_find(&cat, "gimp.desktop"));
    CHECK(pick[2] == catalog_find(&cat, "chromium.desktop"));           /* no use yet: by name; the games are all taken */
    CHECK(settings_set("essentials", "exec /usr/bin/mytool --flag", &es));
    CHECK(settings_set("essentials", "auto", &es) && es.essentials_count == 8 && !settings_set("essentials", "auto", &es));   /* at most MAX_ESSENTIALS */
    catalog_add_commands(&cat, &es);
    int mytool = catalog_find(&cat, "exec:/usr/bin/mytool --flag");
    CHECK(mytool >= 0 && strcmp(cat.entry[mytool].name, "mytool") == 0 && strcmp(cat.entry[mytool].command, "/usr/bin/mytool --flag") == 0);
    n = catalog_pick(&cat, &es, pick, 8);
    CHECK(n == 4 && pick[3] == mytool);
    static Usage used;                                                  /* a command is never written down or counted */
    used.count = 0;
    usage_bump(&used, cat.entry[mytool].id);
    usage_bump(&used, "firefox.desktop");
    catalog_apply_usage(&cat, &used);
    CHECK(!catalog_remembered(&cat.entry[mytool]) && cat.entry[mytool].uses == 0);
    CHECK(catalog_remembered(&cat.entry[catalog_find(&cat, "firefox.desktop")]));
    CHECK(!catalog_remembered(&cat.entry[catalog_find(&cat, "action:logout")]));
    for (int i = 0; i < cat.count; i++) cat.entry[i].uses = 0;
    cat.entry[catalog_find(&cat, "firefox.desktop")].uses = 1;
    cat.entry[catalog_find(&cat, "gimp.desktop")].uses = 0;
    cat.entry[catalog_find(&cat, "chess.desktop")].uses = 0;

    /* recent: used at least RECENT_MIN_USES times, not what is already shown */
    cat.entry[catalog_find(&cat, "gimp.desktop")].uses = RECENT_MIN_USES;
    cat.entry[catalog_find(&cat, "chess.desktop")].uses = RECENT_MIN_USES + 3;
    cat.entry[catalog_find(&cat, "tool.desktop")].uses = RECENT_MIN_USES - 1;
    n = catalog_recent(&cat, NULL, 0, pick, 8);
    CHECK(n == 2 && pick[0] == catalog_find(&cat, "chess.desktop"));
    uint16_t skip[1] = { (uint16_t)catalog_find(&cat, "chess.desktop") };
    CHECK(catalog_recent(&cat, skip, 1, pick, 8) == 1);
    cat.entry[catalog_find(&cat, "action:logout")].uses = 99;
    CHECK(catalog_recent(&cat, skip, 1, pick, 8) == 1);                 /* an action is never "recent" */
}

static void test_limits(void) {
    catalog_init(&cat);
    Entry e = { .id = "x", .name = "N", .desc = "", .icon = "", .command = "c", .kind = KIND_APP };
    int added = 0;
    for (int i = 0; i < MAX_ENTRIES + 10; i++) {
        char id[32];
        snprintf(id, sizeof id, "app%d.desktop", i);
        e.id = id;
        if (catalog_add(&cat, &e, "") >= 0) added++;
    }
    CHECK(added == MAX_ENTRIES && cat.count == MAX_ENTRIES);

    catalog_init(&cat);                                                 /* the text block fills before the entries do */
    static char big[4096];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    e.name = "N";
    e.command = big;
    int ok = 0;
    for (int i = 0; i < 2000; i++) {
        e.id = "y";
        if (catalog_add(&cat, &e, big) >= 0) ok++;
    }
    CHECK(ok > 0 && ok < 2000 && cat.used <= TEXT_POOL);
    catalog_init(&cat);
}

/* ---- paths, the apps on disk, the person's folders ---- */

static void make_dir(const char *path) { mkdir(path, 0755); }

static void write_file(const char *path, const char *text, mode_t mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    CHECK(fd >= 0);
    if (fd < 0) return;
    CHECK(write(fd, text, strlen(text)) == (ssize_t)strlen(text));
    close(fd);
    chmod(path, mode);
}

static void test_scan(const char *root) {
    char a[512], b[512], sub[600], file[700];
    snprintf(a, sizeof a, "%s/a", root);
    snprintf(b, sizeof b, "%s/b", root);
    make_dir(a);
    make_dir(b);
    snprintf(file, sizeof file, "%s/applications", a);
    make_dir(file);
    snprintf(file, sizeof file, "%s/applications", b);
    make_dir(file);
    snprintf(sub, sizeof sub, "%s/applications/kde4", b);
    make_dir(sub);
    snprintf(file, sizeof file, "%s/applications/one.desktop", a);
    write_file(file, "[Desktop Entry]\nType=Application\nName=One from a\nExec=one\n", 0644);
    snprintf(file, sizeof file, "%s/applications/one.desktop", b);
    write_file(file, "[Desktop Entry]\nType=Application\nName=One from b\nExec=one\n", 0644);
    snprintf(file, sizeof file, "%s/applications/kde4/two.desktop", b);
    write_file(file, "[Desktop Entry]\nType=Application\nName=Two\nExec=two\n", 0644);
    snprintf(file, sizeof file, "%s/applications/readme.txt", b);
    write_file(file, "[Desktop Entry]\nType=Application\nName=Not\nExec=no\n", 0644);
    snprintf(file, sizeof file, "%s/applications/gone.desktop", b);
    write_file(file, "[Desktop Entry]\nType=Application\nName=Gone\nExec=gone\nTryExec=/no/such/program\n", 0644);
    snprintf(file, sizeof file, "%s/applications/big.desktop", b);
    char *huge = malloc(DESKTOP_MAX_SIZE + 100);
    memset(huge, '#', DESKTOP_MAX_SIZE + 99);
    huge[DESKTOP_MAX_SIZE + 99] = '\0';
    write_file(file, huge, 0644);
    free(huge);
    snprintf(file, sizeof file, "%s/applications/fifo.desktop", b);
    CHECK(mkfifo(file, 0644) == 0);                                     /* would block a reader that did not check */

    char dirs[1100];
    snprintf(dirs, sizeof dirs, "%s:relative/dir:%s", a, b);
    setenv("XDG_DATA_DIRS", dirs, 1);
    setenv("XDG_DATA_HOME", "relative", 1);                             /* ignored: not absolute */
    char *own_home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
    setenv("HOME", root, 1);                                            /* so not the developer's own apps */

    PathList list;
    paths_data(&list);
    CHECK(list.count >= 2 && strcmp(list.dir[list.count - 2], a) == 0 && strcmp(list.dir[list.count - 1], b) == 0);
    for (int i = 0; i < list.count; i++) CHECK(list.dir[i][0] == '/');

    DesktopLang none;
    desktop_lang(&none, NULL);
    catalog_init(&cat);
    int n = catalog_scan_apps(&cat, &none);
    CHECK(n == 2);
    CHECK(strcmp(cat.entry[catalog_find(&cat, "one.desktop")].name, "One from a") == 0);   /* the earlier folder wins */
    CHECK(catalog_find(&cat, "kde4-two.desktop") >= 0);                 /* the id of a file in a subfolder */
    CHECK(catalog_find(&cat, "gone.desktop") < 0);                      /* its TryExec is not there */
    CHECK(catalog_find(&cat, "big.desktop") < 0 && catalog_find(&cat, "fifo.desktop") < 0);
    unsetenv("XDG_DATA_HOME");
    if (own_home) setenv("HOME", own_home, 1); else unsetenv("HOME");
    free(own_home);
}

static void test_folders(const char *root) {
    char home[512], docs[600], conf[600], file[700];
    snprintf(home, sizeof home, "%s/home", root);
    make_dir(home);
    snprintf(docs, sizeof docs, "%s/Papers", home);
    make_dir(docs);
    snprintf(conf, sizeof conf, "%s/config", root);
    make_dir(conf);
    snprintf(file, sizeof file, "%s/user-dirs.dirs", conf);
    write_file(file, "# comment\nXDG_DOCUMENTS_DIR=\"$HOME/Papers\"\nXDG_DOWNLOAD_DIR=\"$HOME/Nowhere\"\nXDG_MUSIC_DIR=\"$HOME/\"\n"
                     "XDG_VIDEOS_DIR=\"relative\"\n", 0644);
    setenv("HOME", home, 1);
    setenv("XDG_CONFIG_HOME", conf, 1);
    char out[512];
    CHECK(paths_user_dir("DOCUMENTS", out, sizeof out) && strcmp(out, docs) == 0);
    CHECK(!paths_user_dir("DOWNLOAD", out, sizeof out));                /* it does not exist */
    CHECK(!paths_user_dir("MUSIC", out, sizeof out));                   /* "$HOME/" means none */
    CHECK(!paths_user_dir("VIDEOS", out, sizeof out));                  /* a relative path is not trusted */
    CHECK(!paths_user_dir("PICTURES", out, sizeof out));
    CHECK(!paths_user_dir("DOCUMENTS", out, 4));                        /* does not fit */

    catalog_init(&cat);
    catalog_add_folders(&cat);
    CHECK(catalog_find(&cat, "folder:home") >= 0);
    int d = catalog_find(&cat, "folder:documents");
    CHECK(d >= 0 && strcmp(cat.entry[d].name, "Papers") == 0);          /* as the person's language names it */
    CHECK(strstr(cat.entry[d].command, "xdg-open '") == cat.entry[d].command);
    CHECK(catalog_find(&cat, "folder:downloads") < 0);

    /* the person's choice of apps */
    snprintf(file, sizeof file, "%s/mimeapps.list", conf);
    write_file(file, "[Added Associations]\nx-scheme-handler/http=other.desktop;\n[Default Applications]\n"
                     "x-scheme-handler/http=chromium.desktop;firefox.desktop;\ntext/plain=micro.desktop\n"
                     "x-scheme-handler/mailto=\n", 0644);
    catalog_read_defaults(&cat);
    CHECK_STR(cat.default_app[0], "chromium.desktop");
    CHECK_STR(cat.default_app[3], "micro.desktop");
    CHECK_STR(cat.default_app[1], "");
}

/* ---- what is remembered ---- */

static void test_usage(const char *root) {
    char path[600], dir[600];
    snprintf(path, sizeof path, "%s/state/pac/pacmenu/usage", root);
    snprintf(dir, sizeof dir, "%s/state", root);
    setenv("XDG_STATE_HOME", dir, 1);
    char got[600];
    CHECK(usage_path(got, sizeof got) && strcmp(got, path) == 0);
    setenv("XDG_STATE_HOME", "relative", 1);
    setenv("HOME", root, 1);
    CHECK(usage_path(got, sizeof got));
    CHECK(strstr(got, "/.local/state/pac/pacmenu/usage") != NULL);      /* a relative one is ignored */
    setenv("XDG_STATE_HOME", dir, 1);

    static Usage u, v;
    u.count = 0;
    CHECK(usage_load(&u, path) && u.count == 0);                        /* no file: no usage, no complaint */
    usage_bump(&u, "firefox.desktop");
    usage_bump(&u, "firefox.desktop");
    usage_bump(&u, "folder:home");
    usage_bump(&u, "");                                                 /* not an id */
    usage_bump(&u, "bad\nid");
    CHECK(u.count == 2 && usage_get(&u, "firefox.desktop") == 2 && usage_get(&u, "nothing") == 0);

    umask(0);                                                           /* a permissive umask must not matter */
    CHECK(usage_save(&u, path));
    struct stat st;
    CHECK(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600);
    snprintf(got, sizeof got, "%s/state/pac/pacmenu", root);
    CHECK(stat(got, &st) == 0 && (st.st_mode & 0777) == 0700);
    snprintf(got, sizeof got, "%s/state/pac", root);
    CHECK(stat(got, &st) == 0 && (st.st_mode & 0777) == 0700);
    CHECK(usage_load(&v, path) && v.count == 2 && usage_get(&v, "firefox.desktop") == 2);

    chmod(path, 0666);                                                  /* writable by others: not trusted */
    CHECK(!usage_load(&v, path) && v.count == 0);
    chmod(path, 0600);

    write_file(path, "3 a\nx b\n0 c\n 5 d\n7 e e\n99999999999 f\n4 \n4 g\n", 0600);   /* bad lines are skipped */
    CHECK(usage_load(&v, path));
    CHECK(v.count == 3 && usage_get(&v, "a") == 3 && usage_get(&v, "g") == 4 && usage_get(&v, "e e") == 7);

    char *big = malloc(USAGE_FILE_MAX + 100);
    memset(big, '1', USAGE_FILE_MAX + 99);
    big[USAGE_FILE_MAX + 99] = '\0';
    write_file(path, big, 0600);
    free(big);
    CHECK(!usage_load(&v, path) && v.count == 0);                       /* too large */

    unlink(path);
    CHECK(mkfifo(path, 0600) == 0);
    CHECK(!usage_load(&v, path));                                       /* a pipe would block; it is refused */
    unlink(path);

    for (int i = 0; i < USAGE_MAX + 20; i++) {                          /* full: what is used least makes room */
        char id[32];
        snprintf(id, sizeof id, "app%d", i);
        usage_bump(&u, id);
        if (i < 3) usage_bump(&u, id);
    }
    CHECK(u.count == USAGE_MAX && usage_get(&u, "firefox.desktop") == 2);
    CHECK(usage_get(&u, "app0") == 2);
}

/* ---- settings ---- */

static void test_settings(void) {
    Settings s;
    settings_defaults(&s);
    CHECK(settings_set("contrast", "high", &s) && s.high_contrast);
    CHECK(settings_set("contrast", "normal", &s) && !s.high_contrast);
    CHECK(!settings_set("contrast", "loud", &s));
    CHECK(settings_set("text_scale", "1.5", &s) && s.text_scale == 1.5);
    CHECK(!settings_set("text_scale", "big", &s) && !settings_set("text_scale", "9", &s) && !settings_set("text_scale", "0.1", &s));
    CHECK(!settings_set("text_scale", "1.5x", &s) && s.text_scale == 1.5);
    CHECK(!settings_set("text_scale", "nan", &s) && !settings_set("text_scale", "inf", &s) && s.text_scale == 1.5);
    CHECK(!settings_set("text_scale", "", &s) && !settings_set("text_scale", "-1", &s) && s.text_scale == 1.5);
    CHECK(settings_set("icons", "0", &s) && !s.theme_icons);
    CHECK(settings_set("icons", "theme", &s) && s.theme_icons);
    CHECK(!settings_set("icons", "words", &s));
    CHECK(settings_set("remember", "no", &s) && !s.remember);
    CHECK(!settings_set("remember", "maybe", &s));
    CHECK(settings_set("confirm", "no", &s) && !s.confirm);
    CHECK(settings_show_account(&s));
    CHECK(settings_set("privacy", "medium", &s) && !settings_show_account(&s));
    CHECK(settings_set("privacy", "normal", &s) && settings_set("resources", "low", &s) && !settings_show_account(&s));
    CHECK(!settings_set("privacy", "loud", &s) && !settings_set("resources", "", &s));
    CHECK(settings_set("resources", "normal", &s) && settings_show_account(&s));
    CHECK(settings_set("terminal", "kitty", &s) && strcmp(s.terminal, "kitty") == 0);
    CHECK(settings_set("essentials", "browser", &s) && s.essentials_count == 1);
    CHECK(!settings_set("essentials", "", &s));
    settings_defaults(&s);                                             /* refused lines leave the tiles alone */
    CHECK(!settings_set("essentials", "browser, email", &s) && !settings_set("essentials", "editor", &s));
    CHECK(s.essentials_count == 8);
    CHECK(settings_set("essentials", "exec a --list=1,2", &s) && s.essentials_count == 1);
    CHECK(!settings_set("lock_command", "", &s) && settings_set("logout_command", "", &s));
    CHECK(!settings_set("font", "", &s));
    char big[1024];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    CHECK(!settings_set("lock_command", big, &s) && !settings_set("language", big, &s));
    CHECK(settings_set("speech", "no", &s) && !s.speech && settings_set("speech", "yes", &s) && s.speech);
    CHECK(!settings_set("speech", "maybe", &s) && !settings_set("unknown", "1", &s));
}

/* Every key the code accepts is in the example pacmenu.conf, and the file has no other (principle 24). */
static void test_example_conf(void) {
    FILE *f = fopen("pacmenu.conf", "r");
    CHECK(f != NULL);
    if (!f) return;
    size_t count;
    const char *const *keys = settings_keys(&count);
    int seen[64] = { 0 };
    char line[512];
    while (fgets(line, sizeof line, f)) {
        const char *p = line;
        if (*p == '#') p++;
        size_t n = strspn(p, "abcdefghijklmnopqrstuvwxyz_");
        if (n == 0 || strncmp(p + n, " =", 2) != 0) continue;
        bool known = false;
        for (size_t i = 0; i < count; i++)
            if (strlen(keys[i]) == n && strncmp(keys[i], p, n) == 0) {
                known = true;
                seen[i]++;
            }
        if (!known) printf("pacmenu.conf has an option the code does not know: %.*s\n", (int)n, p);
        CHECK(known);
    }
    fclose(f);
    for (size_t i = 0; i < count; i++) {
        if (!seen[i]) printf("pacmenu.conf lacks the option %s\n", keys[i]);
        CHECK(seen[i] > 0);
        Settings s;                                                    /* and the example's values are accepted */
        settings_defaults(&s);
    }
}

/* The first "essentials" line of each file starts the list again. */
static void test_settings_files(const char *root) {
    char sys[600], own[600];
    snprintf(sys, sizeof sys, "%s/system.conf", root);
    snprintf(own, sizeof own, "%s/own.conf", root);
    write_file(sys, "essentials = home\nessentials = downloads\n", 0644);
    write_file(own, "essentials = firefox.desktop\n", 0644);
    Settings s;
    settings_defaults(&s);
    settings_load_file(&s, sys);
    CHECK(s.essentials_count == 2);
    settings_load_file(&s, own);
    CHECK(s.essentials_count == 1);
    CHECK_STR(s.essentials[0], "firefox.desktop");
    write_file(own, "confirm = yes\n", 0644);                          /* a file without them leaves them */
    settings_load_file(&s, own);
    CHECK(s.essentials_count == 1 && s.confirm);
}

/* What Leave runs when the settings name nothing. */
static const char *leave_command(void) {
    Settings s;
    settings_defaults(&s);
    catalog_init(&cat);
    catalog_add_actions(&cat, &s);
    return cat.entry[catalog_find(&cat, "action:logout")].command;
}

static void test_logout(const char *root) {
    char bin[600], file[700];
    snprintf(bin, sizeof bin, "%s/bin", root);
    make_dir(bin);
    char *old_path = getenv("PATH") ? strdup(getenv("PATH")) : NULL;
    char *old_hypr = getenv("HYPRLAND_INSTANCE_SIGNATURE") ? strdup(getenv("HYPRLAND_INSTANCE_SIGNATURE")) : NULL;
    setenv("PATH", bin, 1);
    unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    CHECK(strstr(leave_command(), "swaymsg exit") && strstr(leave_command(), "terminate-session"));
    CHECK(!strstr(leave_command(), "terminate-user"));
    snprintf(file, sizeof file, "%s/hyprshutdown", bin);
    write_file(file, "#!/bin/sh\n", 0755);
    CHECK(strcmp(leave_command(), "hyprshutdown") != 0);               /* not on Hyprland */
    setenv("HYPRLAND_INSTANCE_SIGNATURE", "x", 1);
    CHECK_STR(leave_command(), "hyprshutdown");
    snprintf(file, sizeof file, "%s/pacout", bin);
    write_file(file, "#!/bin/sh\n", 0755);
    CHECK_STR(leave_command(), "pacout");
    if (old_path) setenv("PATH", old_path, 1); else unsetenv("PATH");
    if (old_hypr) setenv("HYPRLAND_INSTANCE_SIGNATURE", old_hypr, 1); else unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    free(old_path);
    free(old_hypr);
}

/* The image viewer chosen for JPEG files is not a photo manager. */
static void test_photomanager(const char *root) {
    char file[700];
    snprintf(file, sizeof file, "%s/mimeapps.list", root);
    write_file(file, "[Default Applications]\nimage/jpeg=imv.desktop\n", 0644);
    char *old = getenv("XDG_CONFIG_HOME") ? strdup(getenv("XDG_CONFIG_HOME")) : NULL;
    setenv("XDG_CONFIG_HOME", root, 1);
    catalog_init(&cat);
    Entry viewer = { .id = "imv.desktop", .name = "imv", .desc = "", .icon = "", .command = "imv", .kind = KIND_APP };
    Entry manager = viewer;
    manager.id = "photos.desktop";
    manager.roles = 1u << 8;                                            /* the row of "photomanager" */
    catalog_add(&cat, &viewer, "");
    catalog_add(&cat, &manager, "");
    catalog_read_defaults(&cat);
    CHECK(catalog_role(&cat, "photomanager") == catalog_find(&cat, "photos.desktop"));
    if (old) setenv("XDG_CONFIG_HOME", old, 1); else unsetenv("XDG_CONFIG_HOME");
    free(old);
}

/* ---- starting programs ---- */

static void test_launch(void) {
    char out[64];
    CHECK(launch_quote("a b", out, sizeof out) && strcmp(out, "'a b'") == 0);
    CHECK(launch_quote("it's", out, sizeof out) && strcmp(out, "'it'\\''s'") == 0);
    CHECK(launch_quote("", out, sizeof out) && strcmp(out, "''") == 0);
    CHECK(!launch_quote("abcdefgh", out, 8));
    CHECK(!launch_quote("'''''", out, 12));                             /* the quotes count too */
    CHECK(!launch_quote("a", out, 2));
    char cmd[256];
    CHECK(launch_in_terminal("kitty", "htop", cmd, sizeof cmd) && strcmp(cmd, "kitty -e sh -c 'htop'") == 0);
    CHECK(launch_in_terminal("gnome-terminal", "htop", cmd, sizeof cmd) && strcmp(cmd, "gnome-terminal -- sh -c 'htop'") == 0);
    CHECK(launch_in_terminal("xdg-terminal-exec", "x; y", cmd, sizeof cmd) && strcmp(cmd, "xdg-terminal-exec sh -c 'x; y'") == 0);
    CHECK(launch_in_terminal("kitty --single-instance", "x", cmd, sizeof cmd) && strncmp(cmd, "kitty --single-instance -e ", 27) == 0);
    CHECK(!launch_in_terminal("kitty", "a long command", cmd, 10));
    CHECK(launch_has("sh") && !launch_has("no-such-program-here") && launch_has("/bin/sh") && !launch_has("") && !launch_has("/nonexistent"));
}

/* ---- the menu ---- */

static UiResult press(Ui *ui, uint32_t keysym) { return ui_key(ui, keysym, "", false, false); }

static UiResult type_text(Ui *ui, const char *text) {
    UiResult r = UI_IDLE;
    for (const char *p = text; *p; p++) {
        char one[2] = { *p, '\0' };
        r = ui_key(ui, (uint32_t)*p, one, false, false);
    }
    return r;
}

static const Cell *selected(const Ui *ui) { return &ui->cell[ui->sel]; }

static void test_ui(void) {
    fill_catalog();
    settings_defaults(&set);
    static Ui ui;
    ui_init(&ui, &cat, &set);
    ui_resize(&ui, 1920, 1080);

    CHECK(ui.mode == MODE_HOME && ui.essentials_count >= 3);
    CHECK(selected(&ui)->type == CELL_ENTRY &&
          (strcmp(cat.entry[selected(&ui)->id].id, "firefox.desktop") == 0 || strcmp(cat.entry[selected(&ui)->id].id, "chromium.desktop") == 0));
    int groups = 0, footer = 0;
    for (int i = 0; i < ui.cell_count; i++) {
        groups += ui.cell[i].type == CELL_GROUP;
        footer += ui.cell[i].fixed;
    }
    CHECK(groups == 6 && footer == 2);                                  /* only the kinds that have apps; the five session buttons */
    for (int i = 0; i < ui.cell_count; i++) {                           /* everything is inside the window */
        const Cell *c = &ui.cell[i];
        CHECK(c->w > 0 && c->h > 0 && c->x >= 0 && (c->fixed ? c->x + c->w <= 1920 : c->x + c->w <= ui.body_w + 0.5));
    }

    /* the keys: arrows move over the grid, then down to the kinds, then to the footer */
    int start = ui.sel;
    CHECK(press(&ui, XKB_KEY_Right) == UI_REDRAW && ui.sel == start + 1);
    CHECK(press(&ui, XKB_KEY_Left) == UI_REDRAW && ui.sel == start);
    CHECK(press(&ui, XKB_KEY_Up) == UI_IDLE && ui.sel == start);        /* nothing above */
    int rows = 0;
    while (press(&ui, XKB_KEY_Down) == UI_REDRAW && rows < 20) rows++;
    CHECK(rows >= 2 && selected(&ui)->fixed);                           /* the last row down is the footer */
    CHECK(press(&ui, XKB_KEY_Up) == UI_REDRAW && !selected(&ui)->fixed);
    press(&ui, XKB_KEY_Home);
    CHECK(ui.sel == 0);
    CHECK(press(&ui, XKB_KEY_Tab) == UI_REDRAW && ui.sel == 1);
    CHECK(ui_key(&ui, XKB_KEY_Tab, "", false, true) == UI_REDRAW && ui.sel == 0);
    CHECK(ui_key(&ui, XKB_KEY_Tab, "", false, true) == UI_REDRAW && ui.sel == ui.cell_count - 1);   /* around */
    press(&ui, XKB_KEY_Home);

    /* Enter opens the selected; Escape on the first screen closes */
    CHECK(press(&ui, XKB_KEY_Return) == UI_RUN && ui.run == selected(&ui)->id);
    CHECK(press(&ui, XKB_KEY_Escape) == UI_CLOSE);

    /* a kind of app: Enter opens the first app, not "back"; Escape goes back, then closes */
    int g = 0;
    while (ui.cell[g].type != CELL_GROUP) g++;
    ui.sel = g;
    CHECK(press(&ui, XKB_KEY_Return) == UI_REDRAW && ui.mode == MODE_GROUP);
    CHECK(selected(&ui)->type == CELL_ENTRY && ui.list_count > 0);
    CHECK(ui.cell[0].type == CELL_BACK);
    CHECK(press(&ui, XKB_KEY_BackSpace) == UI_REDRAW && ui.mode == MODE_HOME);
    ui.sel = g;
    press(&ui, XKB_KEY_Return);
    CHECK(press(&ui, XKB_KEY_Escape) == UI_REDRAW && ui.mode == MODE_HOME);
    CHECK(press(&ui, XKB_KEY_Escape) == UI_CLOSE);

    /* typing searches from anywhere, the first result is selected, Enter opens it */
    CHECK(type_text(&ui, "game") == UI_REDRAW);
    CHECK_STR(ui_query(&ui), "game");
    CHECK(ui.list_count >= 1 && ui.cell[0].type == CELL_ENTRY && ui.sel == 0);
    CHECK(strcmp(cat.entry[ui.list[0]].id, "chess.desktop") == 0);
    CHECK(press(&ui, XKB_KEY_Return) == UI_RUN && strcmp(cat.entry[ui.run].id, "chess.desktop") == 0);
    CHECK(press(&ui, XKB_KEY_BackSpace) == UI_REDRAW && strcmp(ui_query(&ui), "gam") == 0);
    CHECK(ui_key(&ui, XKB_KEY_BackSpace, "", true, false) == UI_REDRAW && ui_query(&ui)[0] == '\0' && ui.mode == MODE_HOME);
    type_text(&ui, "zzzz");
    CHECK(ui.list_count == 0 && ui.label_count >= 1);                   /* it says nothing was found */
    CHECK(ui.sel == -1 && press(&ui, XKB_KEY_Return) == UI_IDLE);       /* Enter opens nothing: not Lock, in the footer */
    CHECK(press(&ui, XKB_KEY_Escape) == UI_REDRAW && ui_query(&ui)[0] == '\0');
    CHECK(ui_key(&ui, 'a', "a", true, false) == UI_IDLE);               /* Ctrl+A is not text */
    /* The editing keys are pacommon's (field_edit_key), the same as in every pac tool's fields. */
    type_text(&ui, "ab");
    CHECK(ui_key(&ui, 'u', "\x15", true, false) == UI_REDRAW && ui_query(&ui)[0] == '\0');   /* Ctrl+U clears it */
    CHECK(ui_key(&ui, 'u', "\x15", true, false) == UI_IDLE);                                  /* nothing to clear */
    CHECK(ui_key(&ui, XKB_KEY_BackSpace, "\b", true, false) == UI_IDLE);                      /* nor Ctrl+Backspace */
    CHECK(ui_key(&ui, 0xFFFF, "\x01", false, false) == UI_IDLE);        /* nor is a control character */
    char many[QUERY_MAX + 50];
    memset(many, 'a', sizeof many - 1);
    many[sizeof many - 1] = '\0';
    ui_type(&ui, many);
    CHECK(strlen(ui_query(&ui)) == 0);                                  /* too long: refused whole */
    for (int i = 0; i < QUERY_MAX + 20; i++) ui_type(&ui, "a");
    CHECK(strlen(ui_query(&ui)) < QUERY_MAX);
    press(&ui, XKB_KEY_Escape);

    /* what is hard to undo asks twice */
    press(&ui, XKB_KEY_Home);
    int off = -1;
    for (int i = 0; i < ui.cell_count; i++)
        if (ui.cell[i].type == CELL_ENTRY && cat.entry[ui.cell[i].id].action == ACTION_LOGOUT) off = i;
    CHECK(off >= 0);
    cat.entry[ui.cell[off].id].confirm = true;                          /* confirm = yes */
    ui.sel = off;
    CHECK(press(&ui, XKB_KEY_Return) == UI_REDRAW && ui.mode == MODE_ASK && ui.ask == ui.cell[off].id);
    CHECK(ui.cell_count == 2 && selected(&ui)->type == CELL_YES);
    CHECK(press(&ui, XKB_KEY_Right) == UI_REDRAW && selected(&ui)->type == CELL_NO);
    CHECK(press(&ui, XKB_KEY_Return) == UI_REDRAW && ui.mode == MODE_HOME);      /* Cancel */
    ui.sel = off;
    press(&ui, XKB_KEY_Return);
    CHECK(press(&ui, XKB_KEY_Escape) == UI_REDRAW && ui.mode == MODE_HOME);      /* Escape is Cancel too */
    ui.sel = off;
    press(&ui, XKB_KEY_Return);
    CHECK(type_text(&ui, "x") == UI_IDLE && ui_query(&ui)[0] == '\0');           /* no typing under a question */
    CHECK(press(&ui, XKB_KEY_Return) == UI_RUN && ui.run == cat.entry[ui.ask].action * 0 + ui.ask);
    press(&ui, XKB_KEY_Escape);
    int lock = -1;
    for (int i = 0; i < ui.cell_count; i++)
        if (ui.cell[i].type == CELL_ENTRY && cat.entry[ui.cell[i].id].action == ACTION_LOCK) lock = i;
    ui.sel = lock;
    CHECK(press(&ui, XKB_KEY_Return) == UI_RUN);                        /* lock is easy to undo: no question */

    /* Page Down and Page Up go from section to section: Essentials, Used lately, the kinds, the footer */
    press(&ui, XKB_KEY_Home);
    int at[8], seen = 0;
    at[seen++] = ui.sel;
    for (int i = 0; i < 6 && press(&ui, XKB_KEY_Page_Down) == UI_REDRAW; i++) at[seen++] = ui.sel;
    CHECK(seen >= 3 && ui.cell[ui.sel].fixed && ui.cell[at[seen - 2]].type == CELL_GROUP);
    CHECK(press(&ui, XKB_KEY_Page_Down) == UI_IDLE);                    /* the last one stays */
    for (int i = seen - 2; i >= 0; i--) CHECK(press(&ui, XKB_KEY_Page_Up) == UI_REDRAW && ui.sel == at[i]);
    CHECK(press(&ui, XKB_KEY_Page_Up) == UI_IDLE);

    /* the pointer: hover selects, a click opens, a click outside closes, the wheel scrolls */
    const Cell *c = &ui.cell[2];
    double cx = ui.body_x + c->x + c->w / 2, cy = ui.body_y + c->y + c->h / 2 - ui.scroll;
    CHECK(ui_clickable(&ui, cx, cy) && !ui_clickable(&ui, 2, 2));
    CHECK(ui_motion(&ui, cx, cy) == UI_REDRAW && ui.sel == 2);
    CHECK(ui_motion(&ui, cx, cy) == UI_IDLE);
    CHECK(ui_click(&ui, cx, cy) == UI_RUN && ui.run == c->id);
    CHECK(ui_click(&ui, 3, 3) == UI_CLOSE);
    CHECK(ui_click(&ui, ui.panel_x + 5, ui.panel_y + 5) == UI_IDLE);    /* the panel's edge is not "outside" */
    ui_resize(&ui, 1366, 768);
    ui_scroll(&ui, -1000);
    CHECK(ui.scroll == 0);
    CHECK(ui_scroll(&ui, 100000) == (ui.content_h > ui.body_h ? UI_REDRAW : UI_IDLE));
    CHECK(ui.scroll <= (ui.content_h > ui.body_h ? ui.content_h - ui.body_h : 0) + 0.001);

    /* what is spoken: what has the focus, the results, the question; never what was typed */
    char lead[128], name[128], desc[256];
    ui_announce(&ui, lead, sizeof lead, name, sizeof name, desc, sizeof desc);
    CHECK(name[0] != '\0');
    ui_type(&ui, "zzzqqq");
    ui_announce(&ui, lead, sizeof lead, name, sizeof name, desc, sizeof desc);
    CHECK(strcmp(lead, "Nothing found.") == 0 && strstr(lead, "zzz") == NULL && name[0] == '\0');
    press(&ui, XKB_KEY_Escape);

    /* who is logged in: shown only with resources and privacy normal */
    ui_set_account(&ui, "ana", NULL);
    CHECK(strcmp(ui.user, "ana") == 0);
    set.privacy = PRIVACY_HIGH;
    ui_set_account(&ui, "ana", NULL);
    CHECK(ui.user[0] == '\0' && ui.avatar == NULL);
    set.privacy = PRIVACY_NORMAL;
    cairo_surface_t *probe = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720);
    cairo_t *pcr = cairo_create(probe);
    ui_set_account(&ui, "ana", NULL);
    ui_draw(&ui, pcr, 1);                                               /* the letter, if there is no picture */
    cairo_destroy(pcr);
    cairo_surface_destroy(probe);
    ui_set_account(&ui, NULL, NULL);
    CHECK(ui.user[0] == '\0');

    /* a small window and a large text still make a layout */
    set.text_scale = 2.5;
    ui_init(&ui, &cat, &set);
    ui_resize(&ui, 640, 480);
    CHECK(ui.cell_count > 0 && ui.panel_w <= 640 && ui.panel_h <= 480);
    type_text(&ui, "e");
    for (int i = 0; i < 30; i++) press(&ui, XKB_KEY_Down);
    CHECK(ui.sel >= 0 && ui.sel < ui.cell_count);
    ui_resize(&ui, 200, 200);                                           /* absurd: must not crash or divide by zero */
    CHECK(ui.panel_w > 0);
    set.text_scale = 1.0;
}

/* Drawing needs no display: it must not crash, whatever the state (run under the sanitizers). */
static void test_draw(void) {
    fill_catalog();
    settings_defaults(&set);
    icons_init(false, "test");
    static Ui ui;
    for (int contrast = 0; contrast < 2; contrast++) {
        set.high_contrast = contrast;
        ui_init(&ui, &cat, &set);
        ui_resize(&ui, 1280, 720);
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720);
        cairo_t *cr = cairo_create(s);
        ui_draw(&ui, cr, 1);
        type_text(&ui, "web");
        ui_draw(&ui, cr, 1.5);
        type_text(&ui, "zzzz");
        ui_draw(&ui, cr, 1);
        ui_key(&ui, XKB_KEY_Escape, "", false, false);
        ui.sel = ui.cell_count - 1;
        ui_key(&ui, XKB_KEY_Return, "", false, false);                  /* a question, for the last button */
        ui_draw(&ui, cr, 1);
        CHECK(cairo_status(cr) == CAIRO_STATUS_SUCCESS);
        cairo_destroy(cr);
        cairo_surface_destroy(s);
    }
    set.high_contrast = false;
    icons_free();
}

/* ---- icons: the right-to-left variants of a theme ---- */

static void write_icon(const char *path, double r, double g, double b) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 24, 24);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_paint(cr);
    CHECK(cairo_surface_write_to_png(s, path) == CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
    cairo_surface_destroy(s);
}

/* The color of the middle of an icon: 'r', 'g', 'b', or '?' when there is none. */
static char icon_color(const char *spec) {
    cairo_surface_t *s;
    bool symbolic;
    if (icon_get(spec, 24, &s, &symbolic) != ICON_READY || cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) return '?';
    cairo_surface_flush(s);
    const unsigned char *p = cairo_image_surface_get_data(s) + 12 * cairo_image_surface_get_stride(s) + 12 * 4;
    return p[2] > 200 ? 'r' : p[1] > 200 ? 'g' : p[0] > 200 ? 'b' : '?';
}

static void test_icon_variants(const char *root) {
    char dir[600], file[700];
    snprintf(dir, sizeof dir, "%s/theme/icons/hicolor/24x24/actions", root);
    snprintf(file, sizeof file, "mkdir -p '%s'", dir);
    CHECK(system(file) == 0);
    snprintf(file, sizeof file, "%s/go-next.png", dir);
    write_icon(file, 1, 0, 0);                                          /* red */
    char absolute[700];
    snprintf(absolute, sizeof absolute, "%s", file);
    snprintf(file, sizeof file, "%s/go-next-rtl.png", dir);
    write_icon(file, 0, 1, 0);                                          /* green: the right-to-left one */
    snprintf(file, sizeof file, "%s/go-previous.png", dir);
    write_icon(file, 1, 0, 0);                                          /* red, and none for right-to-left */
    snprintf(file, sizeof file, "%s/blue.png", dir);
    write_icon(file, 0, 0, 1);

    char *old_dirs = getenv("XDG_DATA_DIRS") ? strdup(getenv("XDG_DATA_DIRS")) : NULL;
    char *old_home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
    snprintf(file, sizeof file, "%s/theme", root);
    setenv("XDG_DATA_DIRS", file, 1);
    setenv("HOME", root, 1);                                            /* no GTK settings to name another theme */
    unsetenv("XDG_DATA_HOME");
    icons_init(true, "test");
    icons_set_direction(false);

    CHECK(icon_color("go-next") == 'r' && icon_color("go-previous") == 'r' && icon_color("blue") == 'b');
    CHECK(icon_color("go-next-rtl") == 'g');                            /* it is an icon like any other */
    icons_set_direction(true);
    CHECK(icon_color("go-next") == 'g');                                /* the variant, where there is one */
    CHECK(icon_color("go-previous") == 'r');                            /* the plain icon, where there is not */
    CHECK(icon_color("blue") == 'b' && icon_color("nothing-at-all") == '?');
    CHECK(icon_color("go-next-rtl") == 'g');                            /* a name that is already a variant is not made one again */
    CHECK(icon_color("nothing-at-all|go-next") == 'g');                 /* of alternatives, the first that exists, with its variant */
    CHECK(icon_color(absolute) == 'r');                                 /* a path is a path: no variant */
    icons_set_direction(false);
    CHECK(icon_color("go-next") == 'r');                                /* and back */

    icons_free();
    icons_init(false, "test");
    if (old_dirs) setenv("XDG_DATA_DIRS", old_dirs, 1); else unsetenv("XDG_DATA_DIRS");
    if (old_home) setenv("HOME", old_home, 1); else unsetenv("HOME");
    free(old_dirs);
    free(old_home);
}

/* ---- an input method composes text in the search ---- */

static cairo_surface_t *menu_image(Ui *ui) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ui->width, ui->height);
    cairo_t *cr = cairo_create(s);
    ui_draw(ui, cr, 1);
    cairo_destroy(cr);
    return s;
}

/* How many pixels of the search box differ between two drawings. */
static long box_differences(Ui *ui, cairo_surface_t *a, cairo_surface_t *b) {
    cairo_surface_flush(a);
    cairo_surface_flush(b);
    const unsigned char *da = cairo_image_surface_get_data(a), *db = cairo_image_surface_get_data(b);
    int stride = cairo_image_surface_get_stride(a), x0 = (int)ui->body_x, x1 = x0 + (int)ui->body_w;
    int y0 = (int)ui->search_y, y1 = y0 + (int)ui->search_h;
    long n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            if (memcmp(da + y * stride + x * 4, db + y * stride + x * 4, 4) != 0) n++;
    return n;
}

static void test_ime(void) {
    fill_catalog();
    settings_defaults(&set);
    icons_init(false, "test");
    static Ui ui;
    ui_init(&ui, &cat, &set);
    ui_resize(&ui, 1366, 768);
    PacTextInputField field;

    /* The field is for the input method, and says where its cursor is once it has been drawn. */
    cairo_surface_t *plain = menu_image(&ui);
    ui_text_field(&ui, &field);
    CHECK(field.enabled && field.purpose == PAC_TEXTINPUT_NORMAL && field.w > 0 && field.h > 0);
    CHECK(field.x >= ui.body_x && field.x < ui.body_x + ui.body_w && field.y >= ui.search_y && field.y < ui.search_y + ui.search_h);

    /* What is being composed is shown, and is not part of the search. */
    ui_type(&ui, "we");
    int results = ui.list_count;
    cairo_surface_destroy(plain);
    plain = menu_image(&ui);
    int before_x = (int)ui.caret_x;
    ui_set_preedit(&ui, "b", 1, 1);
    CHECK_STR(ui_query(&ui), "we");
    CHECK(ui.list_count == results);
    cairo_surface_t *composing = menu_image(&ui);
    CHECK(box_differences(&ui, plain, composing) > 20);                         /* the letter, and its underline */
    CHECK((int)ui.caret_x > before_x);                                         /* the cursor is after it, in what is composed */
    ui_text_field(&ui, &field);
    CHECK(field.enabled && (int)field.x == (int)ui.caret_x);
    cairo_surface_destroy(composing);

    /* A cursor that spans some of it is drawn too, and none asked for draws no cursor. */
    ui_set_preedit(&ui, "\xE3\x81\x82\xE3\x81\x84", 0, 3);
    composing = menu_image(&ui);
    CHECK(box_differences(&ui, plain, composing) > 20);
    cairo_surface_destroy(composing);
    ui_set_preedit(&ui, "ab", -1, -1);
    composing = menu_image(&ui);
    CHECK(box_differences(&ui, plain, composing) > 20);
    cairo_surface_destroy(composing);

    /* Committed, it is typed: the preedit is gone and the search follows. */
    ui_set_preedit(&ui, "b", 1, 1);
    ui_commit(&ui, "b");
    CHECK_STR(ui_query(&ui), "web");
    CHECK_STR(field_preedit(&ui.query), "");
    ui_commit(&ui, "\xE3\x81\x82");                                              /* a kana: the search takes any text */
    CHECK_STR(ui_query(&ui), "web\xE3\x81\x82");

    /* Deleted from the end, whole characters. */
    ui_delete_before(&ui, 1);                                                   /* a byte of a three-byte kana: not cut */
    CHECK_STR(ui_query(&ui), "web\xE3\x81\x82");
    ui_delete_before(&ui, 3);
    CHECK_STR(ui_query(&ui), "web");
    ui_delete_before(&ui, 100);
    CHECK_STR(ui_query(&ui), "");

    /* What comes from outside is refused, and the search stays as it was. */
    ui_type(&ui, "ab");
    ui_set_preedit(&ui, "\xFF\xFE", 0, 0);
    CHECK_STR(field_preedit(&ui.query), "");
    ui_commit(&ui, "line\nbreak");
    CHECK_STR(ui_query(&ui), "ab");
    ui_commit(&ui, "\xFF");
    CHECK_STR(ui_query(&ui), "ab");
    ui_set_preedit(&ui, NULL, 0, 0);
    ui_commit(&ui, NULL);
    ui_key(&ui, XKB_KEY_Escape, "", false, false);

    /* A question has no search to compose in: nothing is taken, and the input method is told it has no field. */
    ui_set_direction(&ui, false);
    int off = -1;
    for (int i = 0; i < ui.cell_count; i++)
        if (ui.cell[i].type == CELL_ENTRY && cat.entry[ui.cell[i].id].action == ACTION_LOGOUT) off = i;
    CHECK(off >= 0);
    cat.entry[ui.cell[off].id].confirm = true;
    ui.sel = off;
    CHECK(press(&ui, XKB_KEY_Return) == UI_REDRAW && ui.mode == MODE_ASK);
    ui_set_preedit(&ui, "x", 0, 0);
    ui_commit(&ui, "x");
    ui_delete_before(&ui, 1);
    CHECK_STR(field_preedit(&ui.query), "");
    CHECK_STR(ui_query(&ui), "");
    ui_text_field(&ui, &field);
    CHECK(!field.enabled);
    press(&ui, XKB_KEY_Escape);

    /* Right to left: the cursor is at the right, near the icon at the start. */
    ui_set_direction(&ui, true);
    cairo_surface_destroy(plain);
    plain = menu_image(&ui);
    int rtl_before = (int)ui.caret_x;
    ui_set_preedit(&ui, "b", 1, 1);
    composing = menu_image(&ui);
    CHECK(box_differences(&ui, plain, composing) > 20 && rtl_before > ui.body_x + ui.body_w / 2);
    cairo_surface_destroy(composing);
    ui_set_preedit(&ui, "", -1, -1);
    ui_set_direction(&ui, false);
    cairo_surface_destroy(plain);
    icons_free();
}

/* ---- a right-to-left language: the menu is turned over ---- */

/* How many pixels of a rectangle of the image are light (text and icons on the dark menu). */
static long light_in(cairo_surface_t *s, int x0, int y0, int x1, int y1) {
    cairo_surface_flush(s);
    const unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    long n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const unsigned char *p = data + y * stride + x * 4;
            if (p[0] > 130 || p[1] > 130 || p[2] > 130) n++;
        }
    return n;
}

/* Draws the menu with its search icon and text, and says whether they are at the left or the right of the box. */
static void search_ink(Ui *ui, long *left, long *right) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ui->width, ui->height);
    cairo_t *cr = cairo_create(s);
    ui_draw(ui, cr, 1);
    int x = (int)ui->body_x, y = (int)ui->search_y, w = (int)ui->body_w, h = (int)ui->search_h;
    int third = w / 3;
    *left = light_in(s, x + 2, y + 4, x + third, y + h - 4);
    *right = light_in(s, x + w - third, y + 4, x + w - 2, y + h - 4);
    cairo_destroy(cr);
    cairo_surface_destroy(s);
}

#ifndef NO_I18N                                                         /* the plain flavour has no right-to-left */
/* Where the caret and the typed text are in the search box: the left-most column of the caret (the accent color),
 * and the first and last columns of the light text, apart from the icon at the start side. -1 if there is none. */
static void caret_and_ink(Ui *ui, int *caret, int *ink_lo, int *ink_hi) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ui->width, ui->height);
    cairo_t *cr = cairo_create(s);
    ui_draw(ui, cr, 1);
    cairo_surface_flush(s);
    const unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    int x0 = (int)ui->body_x, w = (int)ui->body_w, y0 = (int)ui->search_y + 4, y1 = (int)(ui->search_y + ui->search_h) - 4;
    int icon = (int)(60 * ui->k);                                        /* the icon is at the start side, and the text apart from it */
    int from = ui->rtl ? x0 + 4 : x0 + icon, to = ui->rtl ? x0 + w - icon : x0 + w - 4;
    *caret = *ink_lo = *ink_hi = -1;
    for (int x = x0 + 2; x < x0 + w - 2; x++)
        for (int y = y0; y < y1; y++) {
            const unsigned char *p = data + y * stride + x * 4;
            bool blue = p[0] > 150 && p[0] > p[2] + 60;                 /* B, G, R, A: the accent is a blue */
            bool light = p[0] > 130 && p[1] > 130 && p[2] > 130 && !blue;
            if (blue && *caret < 0) *caret = x;
            if (light && x >= from && x < to) {
                if (*ink_lo < 0) *ink_lo = x;
                *ink_hi = x;
            }
        }
    cairo_destroy(cr);
    cairo_surface_destroy(s);
}

static void test_caret_position(void) {
    fill_catalog();
    settings_defaults(&set);
    icons_init(false, "test");
    static Ui ui;
    int caret, lo, hi;
    const char *web = "web", *arabic = "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7", *both = "web \xD9\x85\xD8\xB1\xD8\xAD";
    for (int rtl = 0; rtl < 2; rtl++) {
        ui_init(&ui, &cat, &set);
        ui_resize(&ui, 1366, 768);
        ui_set_direction(&ui, rtl);
        pac_font_set_language(rtl ? "ar" : "en");                       /* as main does: the direction of the paragraphs */

        /* Latin letters: the caret is after the last one, at its right, in a menu of either direction. */
        ui_type(&ui, web);
        caret_and_ink(&ui, &caret, &lo, &hi);
        CHECK(caret > hi && hi > lo && lo >= 0);
        ui_key(&ui, XKB_KEY_Escape, "", false, false);

        /* Arabic: the text goes to the left, so the end of it is its left end: the caret is before the ink. */
        ui_type(&ui, arabic);
        caret_and_ink(&ui, &caret, &lo, &hi);
        CHECK(caret >= 0 && lo >= 0 && caret < lo);
        ui_key(&ui, XKB_KEY_Escape, "", false, false);

        /* Both, in the order they were typed. In a left-to-right line it is "web" and then the Arabic at its right,
         * which ends at its own left side: inside what is drawn. In a right-to-left line the Arabic is first drawn
         * at the left of "web", and its end is the left end of the whole. */
        ui_type(&ui, both);
        caret_and_ink(&ui, &caret, &lo, &hi);
        if (rtl) CHECK(caret >= 0 && lo >= 0 && caret < lo);
        else CHECK(caret > lo && caret < hi);
        ui_key(&ui, XKB_KEY_Escape, "", false, false);
    }
    pac_font_set_language("");
    icons_free();
}
#endif

static void test_rtl(void) {
    fill_catalog();
    settings_defaults(&set);
    icons_init(false, "test");
    static Ui ui;
    ui_init(&ui, &cat, &set);
    ui_resize(&ui, 1366, 768);
    CHECK(!ui.rtl);

    /* The same screen, laid out from the left. */
    static Cell before[UI_MAX_CELLS];
    int n = ui.cell_count;
    memcpy(before, ui.cell, sizeof(Cell) * (size_t)n);
    long ltr_left, ltr_right;
    search_ink(&ui, &ltr_left, &ltr_right);
    CHECK(ltr_left > ltr_right);                                        /* the icon and the words start at the left */

    /* Turned over: every cell is where the mirror puts it, and nothing else moved or changed size. */
    ui_set_direction(&ui, true);
    CHECK(ui.rtl && ui.cell_count == n);
    bool same = true, mirrored = true, inside = true;
    for (int i = 0; i < n; i++) {
        const Cell *a = &before[i], *b = &ui.cell[i];
        double want = a->fixed ? 2 * ui.body_x + ui.body_w - a->x - a->w : ui.body_w - a->x - a->w;
        same = same && a->y == b->y && a->w == b->w && a->h == b->h && a->id == b->id && a->type == b->type;
        mirrored = mirrored && fabs(b->x - want) < 0.001;
        if (!b->fixed) inside = inside && b->x >= -0.001 && b->x + b->w <= ui.body_w + 0.001;
    }
    CHECK(same && mirrored && inside);
    CHECK(ui.cell[0].x > ui.cell[1].x && ui.cell[0].y == ui.cell[1].y);    /* the first tile is the right-most of its row */

    /* The footer buttons change sides; the user is at the other side, too. */
    int first_footer = -1;
    for (int i = 0; i < n && first_footer < 0; i++)
        if (ui.cell[i].fixed) first_footer = i;
    CHECK(first_footer >= 0 && before[first_footer].x > ui.body_x + ui.body_w / 2 && ui.cell[first_footer].x < ui.body_x + ui.body_w / 2);

    /* The arrows follow what is seen: Left goes to the tile at the left of this one, which comes next in
     * reading order; Right goes back. Where a row ends, they go on to the next row or the one before. */
    ui.sel = 0;
    CHECK(press(&ui, XKB_KEY_Left) == UI_REDRAW && ui.sel == 1);
    CHECK(press(&ui, XKB_KEY_Right) == UI_REDRAW && ui.sel == 0);
    CHECK(press(&ui, XKB_KEY_Right) == UI_IDLE && ui.sel == 0);         /* nothing before the first */
    int row_end = 0;
    while (row_end + 1 < n && !ui.cell[row_end + 1].fixed && ui.cell[row_end + 1].y == ui.cell[0].y &&
           ui.cell[row_end + 1].x < ui.cell[row_end].x)
        row_end++;
    CHECK(row_end >= 1 && row_end + 1 < n && !ui.cell[row_end + 1].fixed);
    ui.sel = row_end;
    CHECK(press(&ui, XKB_KEY_Left) == UI_REDRAW && ui.sel == row_end + 1);   /* the end of the row: the next one's start */
    CHECK(press(&ui, XKB_KEY_Right) == UI_REDRAW && ui.sel == row_end);

    /* The pointer finds the cell where it is drawn now. */
    const Cell *c = &ui.cell[2];
    double cx = ui.body_x + c->x + c->w / 2, cy = ui.body_y + c->y + c->h / 2 - ui.scroll;
    ui.sel = 0;
    CHECK(ui_motion(&ui, cx, cy) == UI_REDRAW && ui.sel == 2);
    CHECK(ui_click(&ui, cx, cy) == UI_RUN && ui.run == c->id);

    /* Drawn turned over: the search icon and the words start at the right. */
    long rtl_left, rtl_right;
    search_ink(&ui, &rtl_left, &rtl_right);
    CHECK(rtl_right > rtl_left);

    /* And back: the same as before, to the pixel. */
    ui_set_direction(&ui, false);
    CHECK(!ui.rtl && ui.cell_count == n && memcmp(before, ui.cell, sizeof(Cell) * (size_t)n) == 0);
    long back_left, back_right;
    search_ink(&ui, &back_left, &back_right);
    CHECK(back_left == ltr_left && back_right == ltr_right);

    /* The question of a button: Yes and Cancel change sides, and the focus still moves to what is seen. */
    ui_set_direction(&ui, true);
    ui.mode = MODE_HOME;
    int off = -1;
    for (int i = 0; i < ui.cell_count; i++)
        if (ui.cell[i].type == CELL_ENTRY && cat.entry[ui.cell[i].id].action == ACTION_LOGOUT) off = i;
    CHECK(off >= 0);
    cat.entry[ui.cell[off].id].confirm = true;
    ui.sel = off;
    CHECK(press(&ui, XKB_KEY_Return) == UI_REDRAW && ui.mode == MODE_ASK && ui.cell_count == 2);
    CHECK(ui.cell[0].type == CELL_YES && ui.cell[1].type == CELL_NO && ui.cell[0].x > ui.cell[1].x);   /* Yes at the right */
    ui.sel = 0;
    CHECK(press(&ui, XKB_KEY_Left) == UI_REDRAW && ui.sel == 1);
    CHECK(press(&ui, XKB_KEY_Right) == UI_REDRAW && ui.sel == 0);
    press(&ui, XKB_KEY_Escape);

    /* What was typed has its own direction: the caret is at the end of the letters, which is on the right of
     * Latin ones and on the left of Arabic ones, whatever the language of the menu. */
    ui_type(&ui, "web");
    long web_left, web_right;
    search_ink(&ui, &web_left, &web_right);
    CHECK(web_right > web_left);
    press(&ui, XKB_KEY_Escape);

    ui_set_direction(&ui, false);
    icons_free();
}

#ifndef NO_I18N
static bool finds(const char *typed, int entry) {
    uint16_t out[MAX_LIST];
    int n = catalog_search(&cat, typed, out, MAX_LIST);
    for (int i = 0; i < n; i++)
        if (out[i] == entry) return true;
    return false;
}

/* Needs the compiled catalogs: `make test` builds them first. */
static void test_i18n(void) {
    CHECK_STR(group_name(GROUP_GAMES), "Games");                        /* no language asked for yet */
    CHECK_STR(_("Back"), "Back");

    i18n_init();                                                        /* the domain; then the catalogs of this build */
    bindtextdomain("pacmenu", "build/locale");
    CHECK(!i18n_set_language("pt;rm"));                                 /* not a language name: nothing changes */
    CHECK_STR(group_name(GROUP_GAMES), "Games");
    CHECK(i18n_set_language("pt"));
    CHECK_STR(group_name(GROUP_GAMES), "Jogos");
    CHECK_STR(group_name(GROUP_OTHER), "Outros");
    CHECK_STR(group_name(GROUP_COUNT), "");                             /* not a group: still nothing, not the catalog's header */
    CHECK_STR(_("not in the catalog"), "not in the catalog");

    /* One form for one, another for the rest, as the language says. */
    char buf[64];
    snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", 1), 1);
    CHECK_STR(buf, "1 aplicação");
    snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", 3), 3);
    CHECK_STR(buf, "3 aplicações");

    /* The entries are in the language, and a person finds them by its words or by the English ones. */
    fill_catalog();
    int lock = catalog_find(&cat, "action:lock"), leave = catalog_find(&cat, "action:logout");
    CHECK(lock >= 0 && leave >= 0);
    CHECK_STR(cat.entry[lock].name, "Bloquear");
    CHECK_STR(cat.entry[leave].desc, "Terminar a sessão");
    CHECK(top("bloquear") == lock && top("lock") == lock);
    int firefox = catalog_find(&cat, "firefox.desktop");
    CHECK(firefox >= 0 && cat.entry[firefox].group == GROUP_INTERNET);
    CHECK(finds("navegador", firefox) && finds("browser", firefox));    /* kinds of app: Portuguese and English words */
    CHECK(!finds("navegador", lock) && !finds("zzzqqq", firefox));       /* and not everything */

    /* What is said and shown by the menu itself. */
    static Ui ui;
    ui_init(&ui, &cat, &set);
    ui_resize(&ui, 1920, 1080);
    ui_type(&ui, "zzzqqq");
    char lead[128], name[128], desc[256];
    ui_announce(&ui, lead, sizeof lead, name, sizeof name, desc, sizeof desc);
    CHECK_STR(lead, "Nada encontrado.");
    press(&ui, XKB_KEY_Escape);

    /* Every catalog is there, says the same thing in its language, and counts in its own way. */
    static const struct { const char *lang, *games, *question; } each[] = {
        { "pt", "Jogos", "X?" }, { "es", "Juegos", "\xC2\xBF" "X?" }, { "fr", "Jeux", "X\xC2\xA0?" },
        { "de", "Spiele", "X?" }, { "it", "Giochi", "X?" }, { "ru", "\xD0\x98\xD0\xB3\xD1\x80\xD1\x8B", "X?" },
        { "ar", "الألعاب", "X؟" }, { "bn", "গেম", "X?" }, { "fa", "بازی‌ها", "X؟" }, { "he", "משחקים", "X?" },
        { "hi", "खेल", "X?" }, { "ja", "ゲーム", "X？" }, { "ko", "게임", "X?" }, { "th", "เกม", "X?" },
        { "zh_CN", "游戏", "X？" }, { "zh_TW", "遊戲", "X？" },
    };
    for (size_t i = 0; i < sizeof each / sizeof *each; i++) {
        setlocale(LC_MESSAGES, "C");          /* glibc notices a new language only when the locale changes: a program sets it once */
        CHECK(i18n_set_language(each[i].lang));
        CHECK_STR(group_name(GROUP_GAMES), each[i].games);
        snprintf(buf, sizeof buf, _("%s?"), "X");
        CHECK_STR(buf, each[i].question);                               /* the question marks of the language */
        CHECK(strcmp(_("Cancel"), "Cancel") != 0);
    }
    /* French counts 0 and 1 as one; Russian has three forms. */
    setlocale(LC_MESSAGES, "C");
    CHECK(i18n_set_language("fr"));
    snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", 0), 0);
    CHECK_STR(buf, "0 application");
    snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", 2), 2);
    CHECK_STR(buf, "2 applications");
    setlocale(LC_MESSAGES, "C");
    CHECK(i18n_set_language("ru"));
    static const struct { int n; const char *text; } ru[] = {
        { 1, "1 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBE\xD0\xB6\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5" },            /* 1 prilozhenie */
        { 2, "2 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBE\xD0\xB6\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F" },            /* 2 prilozheniya */
        { 5, "5 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBE\xD0\xB6\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB9" },            /* 5 prilozheniy */
        { 11, "11 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBE\xD0\xB6\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB9" },
        { 21, "21 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBE\xD0\xB6\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5" },
        { 22, "22 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBE\xD0\xB6\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F" },
    };
    for (size_t i = 0; i < sizeof ru / sizeof *ru; i++) {
        snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", ru[i].n), ru[i].n);
        CHECK_STR(buf, ru[i].text);
    }
    /* Arabic has six forms (none, one, two, a few, many, the rest); Japanese, Korean, Thai and Chinese have one. */
    static const struct { int n; const char *text; } ar[] = {
        { 0, "0 تطبيق" }, { 1, "1 تطبيق" }, { 2, "2 تطبيقان" }, { 3, "3 تطبيقات" }, { 10, "10 تطبيقات" },
        { 11, "11 تطبيقًا" }, { 99, "99 تطبيقًا" }, { 100, "100 تطبيق" }, { 103, "103 تطبيقات" },
    };
    setlocale(LC_MESSAGES, "C");
    CHECK(i18n_set_language("ar"));
    for (size_t i = 0; i < sizeof ar / sizeof *ar; i++) {
        snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", ar[i].n), ar[i].n);
        CHECK_STR(buf, ar[i].text);
    }
    static const struct { const char *lang, *one, *many; } single[] = {
        { "ja", "1 個のアプリ", "5 個のアプリ" }, { "ko", "1개의 앱", "5개의 앱" }, { "th", "1 แอป", "5 แอป" },
        { "zh_CN", "1 个应用", "5 个应用" }, { "zh_TW", "1 個應用程式", "5 個應用程式" },
    };
    for (size_t i = 0; i < sizeof single / sizeof *single; i++) {
        setlocale(LC_MESSAGES, "C");
        CHECK(i18n_set_language(single[i].lang));
        snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", 1), 1);
        CHECK_STR(buf, single[i].one);
        snprintf(buf, sizeof buf, ngettext("%d app", "%d apps", 5), 5);
        CHECK_STR(buf, single[i].many);
    }
    unsetenv("LANGUAGE");
}
#endif

int main(void) {
    char root[] = "/tmp/pacmenu-test-XXXXXX";
    if (!mkdtemp(root)) {
        perror("mkdtemp");
        return 1;
    }
    test_fold();
    test_score();
    test_desktop();
    test_catalog();
    test_limits();
    test_scan(root);
    test_folders(root);
    test_usage(root);
    test_settings();
    test_example_conf();
    test_settings_files(root);
    test_logout(root);
    test_photomanager(root);
    test_launch();
    test_ui();
    test_draw();
    test_icon_variants(root);
    test_ime();
    test_rtl();
#ifndef NO_I18N
    test_caret_position();
#endif
#ifndef NO_I18N
    test_i18n();
#endif
    ui_fonts_finish();                      /* the faces the drawing loaded: Cairo's font cache is not reset, it still refers to them */

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd) != 0) printf("could not remove %s\n", root);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
