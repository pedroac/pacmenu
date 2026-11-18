#include "account.h"

#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define ACCOUNTS_DIR "/var/lib/AccountsService"
#define AVATAR_MAX_PIXELS 4096          /* a larger picture is refused before it is decoded */

bool account_name(char *out, size_t size) {
    const struct passwd *pw = getpwuid(getuid());
    if (!pw || !pw->pw_name[0] || strlen(pw->pw_name) >= size) return false;
    snprintf(out, size, "%s", pw->pw_name);
    return true;
}

static bool readable_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, R_OK) == 0;
}

/* The Icon= line of the [User] part of AccountsService's file, if it is a path. */
static bool account_icon(const char *user, char *path, size_t size) {
    char file[512];
    snprintf(file, sizeof file, ACCOUNTS_DIR "/users/%s", user);
    FILE *f = fopen(file, "r");
    if (!f) return false;
    char line[1100];
    bool in_user = false, found = false;
    while (!found && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '[') in_user = strcmp(line, "[User]") == 0;
        else if (in_user && strncmp(line, "Icon=/", 6) == 0) found = snprintf(path, size, "%s", line + 5) < (int)size;
    }
    fclose(f);
    return found;
}

static bool find_file(const char *user, char *path, size_t size) {
    const char *home = getenv("HOME");
    static const char *const in_home[] = { "%s/.face", "%s/.face.icon" };
    for (int i = 0; home && home[0] && i < 2; i++) {
        snprintf(path, size, in_home[i], home);
        if (readable_file(path)) return true;
    }
    snprintf(path, size, ACCOUNTS_DIR "/icons/%s", user);
    if (readable_file(path)) return true;
    return account_icon(user, path, size) && readable_file(path);
}

cairo_surface_t *account_avatar(const char *user, int px) {
    char path[1200];
    if (px <= 0 || !find_file(user, path, sizeof path)) return NULL;
    cairo_surface_t *png = cairo_image_surface_create_from_png(path);
    int w = cairo_image_surface_get_width(png), h = cairo_image_surface_get_height(png);
    cairo_surface_t *s = NULL;
    if (cairo_surface_status(png) == CAIRO_STATUS_SUCCESS && w > 0 && h > 0 && w <= AVATAR_MAX_PIXELS && h <= AVATAR_MAX_PIXELS) {
        s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
        cairo_t *cr = cairo_create(s);
        double side = w < h ? w : h, k = px / side;
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, png, -(w - side) / 2, -(h - side) / 2);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
        cairo_paint(cr);
        cairo_destroy(cr);
    }
    cairo_surface_destroy(png);
    return s;
}
