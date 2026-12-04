#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include "tunables.h"

/* Everything the settings files and the command line can set. */
typedef struct {
    /* the pac tools have these in common */
    bool high_contrast;         /* contrast = high: black and white, nothing dimmed */
    double text_scale;
    char font[128];             /* a font name for fontconfig: "Sans" */
    bool theme_icons;           /* icons = auto or theme; icons = 0: a letter instead of a picture */
    char language[64];          /* language = pt_BR: for the names in .desktop files; empty: the environment's */
    bool speech;                /* speech = no: nothing is spoken; no effect in a build without speech */
    /* normal: everything; low, minimal: no extras (here, who is logged in). privacy wins over resources. */
    enum { RESOURCES_NORMAL, RESOURCES_LOW, RESOURCES_MINIMAL } resources;
    /* normal; medium, high, paranoid each hide more. Here: from medium on, nothing about the account is shown. */
    enum { PRIVACY_NORMAL, PRIVACY_MEDIUM, PRIVACY_HIGH, PRIVACY_PARANOID } privacy;
    /* pacmenu's own */
    bool remember;              /* remember = no: the apps launched are not written down */
    bool confirm;               /* confirm = yes: leave asks a second time */
    /* What the first screen shows first, one item for each "essentials =" line (the first one in a file
     * replaces the defaults and what earlier files said): a role or desktop file name, "auto", "auto KIND", or "exec COMMAND". */
    char essentials[MAX_ESSENTIALS][ESSENTIAL_LEN];
    int essentials_count;
    bool essentials_set;        /* a line of the file being read has replaced the list */
    char terminal[128];         /* the terminal for apps that need one; empty: the first one found */
    char lock_command[256], logout_command[256];
} Settings;

/* The keys the file may set, for the test that keeps pacmenu.conf complete. */
const char *const *settings_keys(size_t *count);

void settings_defaults(Settings *s);
/* Whether the user name and picture are shown: resources and privacy both normal. */
bool settings_show_account(const Settings *s);
/* A PacConfigHandler: sets one key. Also what the command-line options go through. */
bool settings_set(const char *key, const char *value, void *data);

/* Reads one settings file of pacmenu: its first "essentials" line starts the list again. */
void settings_load_file(Settings *s, const char *path);
/* All of them, the shared ones first, each overriding the earlier. */
void settings_load(Settings *s);

#endif
