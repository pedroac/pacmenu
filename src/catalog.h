#ifndef CATALOG_H
#define CATALOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "desktop.h"
#include "settings.h"
#include "tunables.h"
#include "usage.h"

/* Everything the menu can open: the apps that are installed, the person's folders, and the
 * actions on the session (lock, log out, ...). One array of plain records, at most MAX_ENTRIES,
 * with all their text in one block of TEXT_POOL bytes: nothing is allocated, and the whole of it
 * is walked in order for a search. An entry is found by its index. */

typedef enum { KIND_APP, KIND_FOLDER, KIND_ACTION } Kind;

/* The few kinds of app the first screen shows instead of hundreds (principle 28). */
typedef enum {
    GROUP_INTERNET, GROUP_OFFICE, GROUP_MEDIA, GROUP_PICTURES, GROUP_GAMES, GROUP_PROGRAMMING,
    GROUP_LEARNING, GROUP_SETTINGS, GROUP_SYSTEM, GROUP_TOOLS, GROUP_OTHER,
    GROUP_COUNT,
    GROUP_NONE = 255
} Group;

typedef enum { ACTION_NONE, ACTION_LOCK, ACTION_LOGOUT } Action;

typedef struct {
    const char *id;         /* "firefox.desktop", "folder:downloads", "action:lock": what is remembered */
    const char *name;
    const char *desc;       /* a few words: "Web Browser" */
    const char *icon;       /* an icon name or path; "a|b": the first that exists */
    const char *command;    /* run through the shell */
    const char *name_f;     /* the name, folded for searching (search.h) */
    const char *other_f;    /* what else describes it, folded: keywords, categories, what people call it */
    uint32_t uses;          /* how many times it was opened (usage.h) */
    uint8_t kind, group, action;
    bool terminal;          /* the app needs a terminal */
    bool confirm;           /* hard to undo: asks a second time */
    uint16_t roles;         /* bit r: an app that can be the role r of catalog.c (a browser, a terminal...) */
} Entry;

#define APP_ROLES 10      /* the rows of app_roles in catalog.c */

typedef struct {
    Entry entry[MAX_ENTRIES];
    int count;
    char pool[TEXT_POOL];
    size_t used;
    int apps_in_group[GROUP_COUNT];
    char default_app[APP_ROLES][96];    /* the person's choice for each role of catalog.c (browser, mail...): "firefox.desktop" */
} Catalog;

void catalog_init(Catalog *c);

/* Adds an entry, copying its text. Returns its index, or -1 if there is no room. `other` is
 * folded here. */
int catalog_add(Catalog *c, const Entry *proto, const char *other);

/* Reads the .desktop files of every applications/ folder in the data folders. The first one
 * found for an id wins, as the specification says. Returns how many apps were added. */
int catalog_scan_apps(Catalog *c, const DesktopLang *lang);
/* Adds one app from the text of a .desktop file (edited in place). */
bool catalog_add_desktop(Catalog *c, const char *id, char *text, const DesktopLang *lang);

/* Home and the person's folders that exist. */
void catalog_add_folders(Catalog *c);
/* Lock and leave (log out), running what the settings say. */
void catalog_add_actions(Catalog *c, const Settings *s);
/* The person's choices of apps (~/.config/mimeapps.list). */
void catalog_read_defaults(Catalog *c);
/* Whether opening it is written down: not an action, and not an "exec COMMAND" tile. */
bool catalog_remembered(const Entry *e);
/* How many times each was opened. */
void catalog_apply_usage(Catalog *c, const Usage *u);

/* The index of an entry by id, or -1. */
int catalog_find(const Catalog *c, const char *id);
/* The entry for a role: "browser", "email", "files", "texteditor", "terminal", "presentation", "spreadsheet",
 * "wordprocessor", "photomanager", "mediaplayer" (the person's choice,
 * else the most used, else the first by name); "home", "documents", "downloads", "pictures",
 * "music", "videos", "desktop"; an action ("lock"); or a .desktop id. -1 if there is none. */
int catalog_role(const Catalog *c, const char *role);

/* Adds an entry for each "exec COMMAND" among the settings' essentials. */
void catalog_add_commands(Catalog *c, const Settings *s);

/* The entries the settings' essentials name, in order, without repeats; those that do not exist here are
 * left out. An item is a role or id (see catalog_role), "auto" (the most used app not yet chosen),
 * "auto KIND" (the most used of a role, or of a kind of app: "internet", "games"...) or "exec COMMAND".
 * Returns how many (at most max). */
int catalog_pick(const Catalog *c, const Settings *s, uint16_t *out, int max);
/* The most opened entries (apps and folders) opened at least RECENT_MIN_USES times and not in
 * skip[0..skip_count). */
int catalog_recent(const Catalog *c, const uint16_t *skip, int skip_count, uint16_t *out, int max);

/* What matches what was typed, best first. Returns how many (at most max). */
int catalog_search(const Catalog *c, const char *typed, uint16_t *out, int max);
/* The apps of a group, the most used first and then by name. */
int catalog_group_list(const Catalog *c, Group g, uint16_t *out, int max);
int catalog_group_size(const Catalog *c, Group g);
const char *group_name(Group g);
const char *group_icon(Group g);

/* Which group an app with these Categories= belongs to. */
Group catalog_group_of(const char *categories);

#endif
