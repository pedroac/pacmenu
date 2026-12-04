#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tunables.h"
#include "config_file.h"
#include "length.h"

static const char *const keys[] = {
    "contrast", "text_scale", "font", "icons", "language", "resources", "privacy", "speech",
    "remember", "confirm", "essentials", "terminal",
    "lock_command", "logout_command",
};

void settings_load_file(Settings *s, const char *path) {
    s->essentials_set = false;
    pac_config_load_file("pacmenu", path, settings_set, s);
}

void settings_load(Settings *s) {
    pac_config_load_shared("pacmenu", settings_set, s);
    char path[PAC_CONFIG_PATH_MAX];
    for (int which = 0; which < PAC_CONFIG_LOCATIONS; which++)
        if (pac_config_path(NULL, "pacmenu", which, path, sizeof path)) settings_load_file(s, path);
}

const char *const *settings_keys(size_t *count) {
    *count = sizeof keys / sizeof *keys;
    return keys;
}

void settings_defaults(Settings *s) {
    *s = (Settings){
        .text_scale = 1.0,
        .font = "auto",
        .theme_icons = true,
        .remember = true,
        .speech = true,
        .essentials = { "browser", "email", "home", "documents", "downloads", "pictures", "terminal", "texteditor" },
        .essentials_count = 8,
        .lock_command = "paclock",
        .logout_command = "",           /* empty: the first program found that logs out, see catalog.c */
    };
}

static bool copy(char *dst, size_t size, const char *value) {
    if (strlen(value) >= size) return false;
    strcpy(dst, value);
    return true;
}

static bool yes_no(const char *value, bool *out) {
    if (strcmp(value, "yes") == 0) *out = true;
    else if (strcmp(value, "no") == 0) *out = false;
    else return false;
    return true;
}

bool settings_show_account(const Settings *s) {
    return s->resources == RESOURCES_NORMAL && s->privacy == PRIVACY_NORMAL;
}

bool settings_set(const char *key, const char *value, void *data) {
    Settings *s = data;
    if (strcmp(key, "contrast") == 0) {
        if (strcmp(value, "high") != 0 && strcmp(value, "normal") != 0) return false;
        s->high_contrast = value[0] == 'h';
        return true;
    }
    if (strcmp(key, "text_scale") == 0) return pac_text_scale_parse(value, &s->text_scale);
    if (strcmp(key, "icons") == 0) {
        if (strcmp(value, "0") == 0) s->theme_icons = false;
        else if (strcmp(value, "auto") == 0 || strcmp(value, "theme") == 0) s->theme_icons = true;
        else return false;
        return true;
    }
    if (strcmp(key, "resources") == 0) {
        if (strcmp(value, "normal") == 0) s->resources = RESOURCES_NORMAL;
        else if (strcmp(value, "low") == 0) s->resources = RESOURCES_LOW;
        else if (strcmp(value, "minimal") == 0) s->resources = RESOURCES_MINIMAL;
        else return false;
        return true;
    }
    if (strcmp(key, "privacy") == 0) {
        if (strcmp(value, "normal") == 0) s->privacy = PRIVACY_NORMAL;
        else if (strcmp(value, "medium") == 0) s->privacy = PRIVACY_MEDIUM;
        else if (strcmp(value, "high") == 0) s->privacy = PRIVACY_HIGH;
        else if (strcmp(value, "paranoid") == 0) s->privacy = PRIVACY_PARANOID;
        else return false;
        return true;
    }
    if (strcmp(key, "speech") == 0) return yes_no(value, &s->speech);
    if (strcmp(key, "font") == 0) return value[0] && copy(s->font, sizeof s->font, value);
    if (strcmp(key, "language") == 0) return copy(s->language, sizeof s->language, value);
    if (strcmp(key, "remember") == 0) return yes_no(value, &s->remember);
    if (strcmp(key, "confirm") == 0) return yes_no(value, &s->confirm);
    if (strcmp(key, "essentials") == 0) {
        if (!value[0]) return false;
        /* Refused, so that the loader reports it and the tiles stay: a comma list (it is one item for
         * each line) and "editor", the old name of "texteditor". A command may hold commas. */
        if (strncmp(value, "exec ", 5) != 0 && (strchr(value, ',') || strcmp(value, "editor") == 0)) return false;
        if (!s->essentials_set) s->essentials_count = 0, s->essentials_set = true;
        if (s->essentials_count >= MAX_ESSENTIALS) return false;
        if (!copy(s->essentials[s->essentials_count], sizeof s->essentials[0], value)) return false;
        s->essentials_count++;
        return true;
    }
    if (strcmp(key, "terminal") == 0) return copy(s->terminal, sizeof s->terminal, value);
    if (strcmp(key, "lock_command") == 0) return value[0] && copy(s->lock_command, sizeof s->lock_command, value);
    if (strcmp(key, "logout_command") == 0) return copy(s->logout_command, sizeof s->logout_command, value);
    return false;
}
