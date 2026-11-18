#include "catalog.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "i18n.h"
#include "launch.h"
#include "paths.h"
#include "search.h"

/* ---- groups ---- */

static const struct { const char *name, *icon, *words; } groups[GROUP_COUNT] = {
    /* TRANSLATORS: the second string of each kind (internet, office...) is the words a person types to find
     * it, separated by spaces: write the ones people of your language use. The English ones keep working. */
    [GROUP_INTERNET] = { N_("Internet"), "applications-internet", N_("internet web online network") },
    [GROUP_OFFICE] = { N_("Office"), "applications-office", N_("office documents work") },
    [GROUP_MEDIA] = { N_("Music and Video"), "applications-multimedia", N_("media music video audio sound movies") },
    [GROUP_PICTURES] = { N_("Pictures"), "applications-graphics", N_("images pictures photos graphics drawing") },
    [GROUP_GAMES] = { N_("Games"), "applications-games", N_("games game play fun") },
    [GROUP_PROGRAMMING] = { N_("Programming"), "applications-development", N_("programming code developer development") },
    [GROUP_LEARNING] = { N_("Learning"), "applications-education", N_("learning education school science study") },
    [GROUP_SETTINGS] = { N_("Settings"), "preferences-system", N_("settings preferences options configuration") },
    [GROUP_SYSTEM] = { N_("System"), "applications-system", N_("system administration") },
    [GROUP_TOOLS] = { N_("Tools"), "applications-utilities", N_("tools utilities accessories") },
    [GROUP_OTHER] = { N_("Other"), "applications-other|applications-utilities", N_("other") },
};

const char *group_name(Group g) { return g < GROUP_COUNT ? _(groups[g].name) : ""; }
const char *group_icon(Group g) { return g < GROUP_COUNT ? groups[g].icon : "folder"; }

/* What people call an app that says it is of a kind (Categories= of the specification): searching
 * for "internet" finds the browsers, "images" the viewers, "sleep" nothing here. */
static const struct { const char *category, *words; } category_words[] = {
    /* TRANSLATORS: the words a person types to find apps of this kind, separated by spaces, in your
     * language. The English ones keep working. */
    { "WebBrowser", N_("internet web browser www online surf") },
    { "Network", N_("internet network online") },
    { "Email", N_("email mail messages") },
    { "InstantMessaging", N_("chat messages talk") },
    { "Chat", N_("chat messages talk") },
    { "VideoConference", N_("video call meeting") },
    { "FileManager", N_("files folders explorer manager") },
    { "FileTransfer", N_("download upload files") },
    { "TerminalEmulator", N_("terminal console command line shell") },
    { "TextEditor", N_("text editor notepad write") },
    { "WordProcessor", N_("documents word write letters") },
    { "Spreadsheet", N_("spreadsheet tables numbers calculation") },
    { "Presentation", N_("slides presentation") },
    { "Calculator", N_("calculator math numbers") },
    { "Calendar", N_("calendar dates agenda") },
    { "Audio", N_("music audio sound") },
    { "Music", N_("music songs") },
    { "Video", N_("video movies films") },
    { "Player", N_("play player") },
    { "Recorder", N_("record") },
    { "ImageViewer", N_("images pictures photos viewer") },
    { "Photography", N_("photos pictures camera") },
    { "RasterGraphics", N_("images pictures paint draw") },
    { "VectorGraphics", N_("images pictures draw") },
    { "Game", N_("game games play fun") },
    { "IDE", N_("programming code editor") },
    { "Monitor", N_("system monitor processes") },
    { "Archiving", N_("zip archive compress files") },
    { "Printing", N_("print printer") },
    { "PackageManager", N_("software install update packages") },
    { "Security", N_("security password privacy") },
    { "Dictionary", N_("dictionary words") },
    { "Maps", N_("maps places") },
};

Group catalog_group_of(const char *cat) {
    bool tool = desktop_has_item(cat, "TerminalEmulator") || desktop_has_item(cat, "FileManager") ||
                desktop_has_item(cat, "TextEditor");
    if (desktop_has_item(cat, "Game")) return GROUP_GAMES;
    if (desktop_has_item(cat, "Settings") || desktop_has_item(cat, "DesktopSettings")) return GROUP_SETTINGS;
    if (desktop_has_item(cat, "Development")) return GROUP_PROGRAMMING;
    if (tool) return GROUP_TOOLS;
    if (desktop_has_item(cat, "Education") || desktop_has_item(cat, "Science")) return GROUP_LEARNING;
    if (desktop_has_item(cat, "Graphics")) return GROUP_PICTURES;
    if (desktop_has_item(cat, "Network") || desktop_has_item(cat, "WebBrowser") || desktop_has_item(cat, "Email"))
        return GROUP_INTERNET;
    if (desktop_has_item(cat, "Office")) return GROUP_OFFICE;
    if (desktop_has_item(cat, "AudioVideo") || desktop_has_item(cat, "Audio") || desktop_has_item(cat, "Video"))
        return GROUP_MEDIA;
    if (desktop_has_item(cat, "System")) return GROUP_SYSTEM;
    if (desktop_has_item(cat, "Utility")) return GROUP_TOOLS;
    return GROUP_OTHER;
}

/* ---- roles: what the person calls "the browser" ---- */

static const struct { const char *role, *mime, *category; } app_roles[] = {
    { "browser", "x-scheme-handler/http", "WebBrowser" },
    { "email", "x-scheme-handler/mailto", "Email" },
    { "files", "inode/directory", "FileManager" },
    { "editor", "text/plain", "TextEditor" },
    { "terminal", NULL, "TerminalEmulator" },
};
_Static_assert(sizeof app_roles / sizeof *app_roles == APP_ROLES, "APP_ROLES in catalog.h is the number of rows above");

/* ---- the entries ---- */

void catalog_init(Catalog *c) {
    c->count = 0;
    c->used = 0;
    memset(c->default_app, 0, sizeof c->default_app);
    memset(c->apps_in_group, 0, sizeof c->apps_in_group);
}

static const char *keep(Catalog *c, const char *s) {
    size_t n = strlen(s) + 1;
    if (n > TEXT_POOL - c->used) return NULL;
    char *at = c->pool + c->used;
    memcpy(at, s, n);
    c->used += n;
    return at;
}

int catalog_add(Catalog *c, const Entry *proto, const char *other) {
    if (c->count >= MAX_ENTRIES) return -1;
    char folded[2048];
    Entry e = *proto;
    size_t mark = c->used;
    search_fold(proto->name, folded, sizeof folded);
    e.name_f = keep(c, folded);
    search_fold(other, folded, sizeof folded);
    e.other_f = keep(c, folded);
    e.id = keep(c, proto->id);
    e.name = keep(c, proto->name);
    e.desc = keep(c, proto->desc);
    e.icon = keep(c, proto->icon);
    e.command = keep(c, proto->command);
    if (!e.name_f || !e.other_f || !e.id || !e.name || !e.desc || !e.icon || !e.command) {
        c->used = mark;         /* no room: nothing of this one stays */
        return -1;
    }
    c->entry[c->count] = e;
    if (e.kind == KIND_APP && e.group < GROUP_COUNT) c->apps_in_group[e.group]++;
    return c->count++;
}

int catalog_find(const Catalog *c, const char *id) {
    for (int i = 0; i < c->count; i++)
        if (strcmp(c->entry[i].id, id) == 0) return i;
    return -1;
}

/* Appends to out (of size) at *n, cut if it does not fit. */
static void append(char *out, size_t size, size_t *n, const char *s) {
    for (; *s && *n + 1 < size; s++) out[(*n)++] = *s;
    if (*n + 1 < size) out[(*n)++] = ' ';
    out[*n] = '\0';
}

/* Appends the words that find something: in English, which anyone may type, and then in the person's
 * language where the catalog has them (a string of words to translate is the words a person of that
 * language would type, separated by spaces). */
static void append_words(char *out, size_t size, size_t *n, const char *english) {
    append(out, size, n, english);
    const char *own = _(english);
    if (strcmp(own, english) != 0) append(out, size, n, own);
}

/* The few words that say what an app is, for the list under its name. */
static void describe(const DesktopEntry *d, Group g, char *out, size_t size) {
    if (d->generic[0] && strcasecmp(d->generic, d->name) != 0) {
        snprintf(out, size, "%s", d->generic);
    } else if (d->comment[0]) {
        char sentence[sizeof d->comment];
        size_t n = strcspn(d->comment, ".\n");        /* the first sentence */
        memcpy(sentence, d->comment, n);
        sentence[n] = '\0';
        desktop_copy(out, size, sentence);
    } else {
        snprintf(out, size, "%s", group_name(g));
    }
}

bool catalog_add_desktop(Catalog *c, const char *id, char *text, const DesktopLang *lang) {
    DesktopEntry d;
    char command[512];
    if (!desktop_parse(text, lang, &d) || !d.shown) return false;
    if (d.tryexec[0] && !launch_has(d.tryexec)) return false;
    if (!desktop_command(d.exec, command, sizeof command)) return false;

    Group g = catalog_group_of(d.categories);
    uint8_t roles = 0;
    for (int r = 0; r < APP_ROLES; r++)
        if (desktop_has_item(d.categories, app_roles[r].category)) roles |= (uint8_t)(1u << r);
    char desc[96], other[2048] = "";
    size_t n = 0;
    describe(&d, g, desc, sizeof desc);
    append(other, sizeof other, &n, d.generic);
    for (char *p = d.keywords; *p; p++) if (*p == ';') *p = ' ';
    append(other, sizeof other, &n, d.keywords);
    append(other, sizeof other, &n, d.comment);
    char base[sizeof command];
    snprintf(base, sizeof base, "%s", command);
    base[strcspn(base, " \t")] = '\0';
    const char *slash = strrchr(base, '/');
    append(other, sizeof other, &n, slash ? slash + 1 : base);
    append_words(other, sizeof other, &n, groups[g].words);
    for (const char *p = d.categories; *p;) {
        size_t len = strcspn(p, ";");
        for (size_t i = 0; i < sizeof category_words / sizeof *category_words; i++)
            if (strlen(category_words[i].category) == len && strncmp(p, category_words[i].category, len) == 0)
                append_words(other, sizeof other, &n, category_words[i].words);
        p += len + (p[len] ? 1 : 0);
    }

    Entry e = { .id = id, .name = d.name, .desc = desc, .icon = d.icon, .command = command,
                .kind = KIND_APP, .group = (uint8_t)g, .terminal = d.terminal, .roles = roles };
    return catalog_add(c, &e, other) >= 0;
}

/* ---- the .desktop files ---- */

static bool read_file(const char *path, char *buf, size_t size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat st;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0 && (size_t)st.st_size < size;
    ssize_t n = ok ? read(fd, buf, size - 1) : -1;
    close(fd);
    if (n < 0) return false;
    buf[n] = '\0';
    return true;
}

static int scan_dir(Catalog *c, const char *root, const char *rel, int depth, const DesktopLang *lang) {
    char dir[PATHS_LEN * 2];
    static char text[DESKTOP_MAX_SIZE + 1];
    int added = 0;
    snprintf(dir, sizeof dir, "%s/%s", root, rel);
    DIR *d = opendir(dir);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        char path[PATHS_LEN * 3], id[160];
        if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) continue;
        bool is_dir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) {       /* a link, or a file system that does not say: ask */
            struct stat st;
            if (stat(path, &st) < 0) continue;
            is_dir = S_ISDIR(st.st_mode);
        }
        size_t len = strlen(e->d_name);
        if (is_dir) {
            char sub[PATHS_LEN];
            if (depth < APPS_MAX_DEPTH && snprintf(sub, sizeof sub, "%s%s/", rel, e->d_name) < (int)sizeof sub)
                added += scan_dir(c, root, sub, depth + 1, lang);
            continue;
        }
        if (len < 9 || strcmp(e->d_name + len - 8, ".desktop") != 0) continue;
        /* the id: the path under applications/ with '/' written '-' */
        if (snprintf(id, sizeof id, "%s%s", rel, e->d_name) >= (int)sizeof id) continue;
        for (char *p = id; *p; p++) if (*p == '/') *p = '-';
        if (catalog_find(c, id) >= 0) continue;     /* the person's own, or an earlier folder's, wins */
        if (!read_file(path, text, sizeof text)) continue;
        if (catalog_add_desktop(c, id, text, lang)) added++;
    }
    closedir(d);
    return added;
}

int catalog_scan_apps(Catalog *c, const DesktopLang *lang) {
    PathList list;
    int added = 0;
    paths_data(&list);
    for (int i = 0; i < list.count; i++) {
        char root[PATHS_LEN + 16];
        snprintf(root, sizeof root, "%s/applications", list.dir[i]);
        added += scan_dir(c, root, "", 0, lang);
    }
    return added;
}

/* ---- folders and actions ---- */

static void add_folder(Catalog *c, const char *key, const char *path, const char *name, const char *desc,
                       const char *icon, const char *words) {
    char id[48], command[PATHS_LEN * 4], quoted[PATHS_LEN * 3];
    snprintf(id, sizeof id, "folder:%s", key);
    if (!launch_quote(path, quoted, sizeof quoted)) return;
    snprintf(command, sizeof command, "xdg-open %s", quoted);
    char other[512];
    size_t n = 0;
    other[0] = '\0';
    append_words(other, sizeof other, &n, words);
    append(other, sizeof other, &n, key);
    append_words(other, sizeof other, &n, N_("folder folders"));
    Entry e = { .id = id, .name = name, .desc = desc, .icon = icon, .command = command,
                .kind = KIND_FOLDER, .group = GROUP_NONE };
    catalog_add(c, &e, other);
}

void catalog_add_folders(Catalog *c) {
    static const struct { const char *key, *dir, *desc, *icon, *words; } user[] = {
        { "documents", "DOCUMENTS", N_("Your documents"), "folder-documents|folder", N_("documents files papers text letters") },
        { "downloads", "DOWNLOAD", N_("Files from the internet"), "folder-download|folder", N_("downloads download files") },
        { "pictures", "PICTURES", N_("Photos and images"), "folder-pictures|folder", N_("pictures images photos pics") },
        { "music", "MUSIC", N_("Songs and audio"), "folder-music|folder", N_("music songs audio sound") },
        { "videos", "VIDEOS", N_("Movies and clips"), "folder-videos|folder", N_("videos movies films clips") },
        { "desktop", "DESKTOP", N_("Files on your desktop"), "user-desktop|folder", N_("desktop") },
    };
    char home[PATHS_LEN];
    if (paths_home(home, sizeof home))
        add_folder(c, "home", home, _("Home"), _("Your personal folder"), "user-home|folder", N_("home files personal documents"));
    for (size_t i = 0; i < sizeof user / sizeof *user; i++) {
        char path[PATHS_LEN];
        if (!paths_user_dir(user[i].dir, path, sizeof path)) continue;
        const char *name = strrchr(path, '/') + 1;      /* as the person's language names it */
        add_folder(c, user[i].key, path, name[0] ? name : user[i].key, _(user[i].desc), user[i].icon, user[i].words);
    }
}

void catalog_add_actions(Catalog *c, const Settings *s) {
    static const struct {
        const char *key, *name, *desc, *icon, *words; Action action; bool confirm;
    } acts[] = {
        { "lock", N_("Lock"), N_("Lock the screen"), "system-lock-screen", N_("lock screen secure away"), ACTION_LOCK, false },
        { "logout", N_("Leave"), N_("Close your session"), "system-log-out", N_("leave logout log out sign out exit session"), ACTION_LOGOUT, true },
    };
    const char *commands[] = { s->lock_command, s->logout_command };
    for (size_t i = 0; i < sizeof acts / sizeof *acts; i++) {
        char id[32];
        snprintf(id, sizeof id, "action:%s", acts[i].key);
        char words[512];
        size_t n = 0;
        words[0] = '\0';
        append_words(words, sizeof words, &n, acts[i].words);
        Entry e = { .id = id, .name = _(acts[i].name), .desc = _(acts[i].desc), .icon = acts[i].icon, .command = commands[i],
                    .kind = KIND_ACTION, .group = GROUP_NONE, .action = acts[i].action,
                    .confirm = acts[i].confirm && s->confirm };
        catalog_add(c, &e, words);
    }
}

/* ---- what the person chose and did ---- */

void catalog_read_defaults(Catalog *c) {
    char config[PATHS_LEN], path[PATHS_LEN * 2];
    if (!paths_config(config, sizeof config) || snprintf(path, sizeof path, "%s/mimeapps.list", config) >= (int)sizeof path) return;
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1024];
    bool in_defaults = false;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '[') {
            in_defaults = strcmp(line, "[Default Applications]") == 0;
            continue;
        }
        char *eq = strchr(line, '=');
        if (!in_defaults || !eq) continue;
        *eq = '\0';
        for (int r = 0; r < APP_ROLES; r++) {
            if (!app_roles[r].mime || strcmp(line, app_roles[r].mime) != 0) continue;
            size_t n = strcspn(eq + 1, ";");
            if (n > 0 && n < sizeof c->default_app[r]) {
                memcpy(c->default_app[r], eq + 1, n);
                c->default_app[r][n] = '\0';
            }
        }
    }
    fclose(f);
}

void catalog_apply_usage(Catalog *c, const Usage *u) {
    for (int i = 0; i < c->count; i++) c->entry[i].uses = usage_get(u, c->entry[i].id);
}

/* ---- finding ---- */

int catalog_role(const Catalog *c, const char *role) {
    for (int r = 0; r < APP_ROLES; r++) {
        if (strcmp(role, app_roles[r].role) != 0) continue;
        int found = catalog_find(c, c->default_app[r]);
        if (c->default_app[r][0] && found >= 0) return found;
        /* No choice made: the most used, else the first by name, of the apps of that kind. */
        for (int i = 0; i < c->count; i++) {
            const Entry *e = &c->entry[i];
            if (e->kind != KIND_APP) continue;
            if (!(e->roles & (1u << r))) continue;
            if (found < 0 || e->uses > c->entry[found].uses ||
                (e->uses == c->entry[found].uses && strcmp(e->name_f, c->entry[found].name_f) < 0))
                found = i;
        }
        return found;
    }
    char id[128];
    snprintf(id, sizeof id, "folder:%s", role);
    int i = catalog_find(c, id);
    if (i >= 0) return i;
    snprintf(id, sizeof id, "action:%s", role);
    i = catalog_find(c, id);
    return i >= 0 ? i : catalog_find(c, role);
}

static bool contains(const uint16_t *list, int count, int value) {
    for (int i = 0; i < count; i++)
        if (list[i] == value) return true;
    return false;
}

int catalog_pick(const Catalog *c, const char *list, uint16_t *out, int max) {
    int n = 0;
    for (const char *p = list; *p && n < max;) {
        size_t len = strcspn(p, ",");
        char role[128];
        const char *s = p;
        size_t l = len;
        while (l > 0 && *s == ' ') s++, l--;
        while (l > 0 && s[l - 1] == ' ') l--;
        p += len + (p[len] ? 1 : 0);
        if (l == 0 || l >= sizeof role) continue;
        memcpy(role, s, l);
        role[l] = '\0';
        int i = catalog_role(c, role);
        if (i >= 0 && !contains(out, n, i)) out[n++] = (uint16_t)i;
    }
    return n;
}

typedef struct { int score; uint16_t index; const char *name; } Hit;

static int hit_cmp(const void *a, const void *b) {
    const Hit *x = a, *y = b;
    if (x->score != y->score) return y->score - x->score;
    return strcmp(x->name, y->name);
}

static int hits_out(Hit *hits, int count, uint16_t *out, int max) {
    qsort(hits, (size_t)count, sizeof *hits, hit_cmp);
    int n = count < max ? count : max;
    for (int i = 0; i < n; i++) out[i] = hits[i].index;
    return n;
}

int catalog_recent(const Catalog *c, const uint16_t *skip, int skip_count, uint16_t *out, int max) {
    static Hit hits[MAX_ENTRIES];
    int count = 0;
    for (int i = 0; i < c->count; i++) {
        const Entry *e = &c->entry[i];
        if (e->kind == KIND_ACTION || e->uses < RECENT_MIN_USES || contains(skip, skip_count, i)) continue;
        hits[count++] = (Hit){ (int)e->uses, (uint16_t)i, e->name_f };
    }
    return hits_out(hits, count, out, max);
}

int catalog_search(const Catalog *c, const char *typed, uint16_t *out, int max) {
    static Hit hits[MAX_ENTRIES];
    Query q;
    int count = 0;
    query_parse(&q, typed);
    for (int i = 0; i < c->count; i++) {
        const Entry *e = &c->entry[i];
        int score = search_score(&q, e->name_f, e->other_f);
        if (score == 0) continue;
        score += (int)(e->uses < USAGE_RANK_CAP ? e->uses : USAGE_RANK_CAP) * 2;
        if (e->kind == KIND_FOLDER) score += 25;    /* "pictures" means the folder first */
        for (int r = 0; r < APP_ROLES; r++)
            if (c->default_app[r][0] && strcmp(c->default_app[r], e->id) == 0) score += 20;
        hits[count++] = (Hit){ score, (uint16_t)i, e->name_f };
    }
    return hits_out(hits, count, out, max);
}

int catalog_group_size(const Catalog *c, Group g) { return g < GROUP_COUNT ? c->apps_in_group[g] : 0; }

int catalog_group_list(const Catalog *c, Group g, uint16_t *out, int max) {
    static Hit hits[MAX_ENTRIES];
    int count = 0;
    for (int i = 0; i < c->count; i++) {
        const Entry *e = &c->entry[i];
        if (e->kind == KIND_APP && e->group == g) hits[count++] = (Hit){ (int)e->uses, (uint16_t)i, e->name_f };
    }
    return hits_out(hits, count, out, max);
}
