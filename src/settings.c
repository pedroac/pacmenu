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

const char *const *settings_keys(size_t *count) {
    *count = sizeof keys / sizeof *keys;
    return keys;
}

/* Which compositor to ask: the shell (not this program) looks at the variables that say so. */
#define DEFAULT_LOGOUT \
    "if [ -n \"$SWAYSOCK\" ]; then swaymsg exit; " \
    "elif [ -n \"$HYPRLAND_INSTANCE_SIGNATURE\" ]; then hyprctl dispatch exit; " \
    "else loginctl terminate-session \"$XDG_SESSION_ID\"; fi"

void settings_defaults(Settings *s) {
    *s = (Settings){
        .text_scale = 1.0,
        .font = "auto",
        .theme_icons = true,
        .remember = true,
        .speech = true,
        .essentials = "browser, email, home, documents, downloads, pictures, terminal, editor",
        .lock_command = "paclock",
        .logout_command = DEFAULT_LOGOUT,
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
    if (strcmp(key, "essentials") == 0) return copy(s->essentials, sizeof s->essentials, value);
    if (strcmp(key, "terminal") == 0) return copy(s->terminal, sizeof s->terminal, value);
    if (strcmp(key, "lock_command") == 0) return value[0] && copy(s->lock_command, sizeof s->lock_command, value);
    if (strcmp(key, "logout_command") == 0) return value[0] && copy(s->logout_command, sizeof s->logout_command, value);
    return false;
}
