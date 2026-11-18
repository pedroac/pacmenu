#include "desktop.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void desktop_lang(DesktopLang *l, const char *language) {
    l->full[0] = l->base[0] = '\0';
    if (!language) return;
    size_t n = strcspn(language, ".@:");      /* "pt_BR.UTF-8" and "pt_BR:pt" are "pt_BR" */
    if (n == 0 || n >= sizeof l->full) return;
    memcpy(l->full, language, n);
    l->full[n] = '\0';
    size_t b = strcspn(l->full, "_");
    memcpy(l->base, l->full, b);
    l->base[b] = '\0';
}

bool desktop_copy(char *dst, size_t size, const char *src) {
    size_t n = strlen(src);
    bool fits = n < size;
    if (!fits) {
        n = size - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;   /* not in the middle of a character */
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
    return fits;
}

/* The escapes of a value: \s \n \t \r \\ (a list's \; becomes ';'). */
static void unescape(char *s) {
    char *w = s;
    for (const char *r = s; *r; r++) {
        if (*r == '\\' && r[1]) {
            r++;
            *w++ = *r == 's' ? ' ' : *r == 'n' ? '\n' : *r == 't' ? '\t' : *r == 'r' ? '\r' : *r;
        } else {
            *w++ = *r;
        }
    }
    *w = '\0';
}

/* A key that may have a translation, and how well the one found so far fits (-1 none, 0 plain,
 * 1 language, 2 language and country), so that "Name[pt_BR]" beats "Name[pt]", which beats "Name". */
typedef struct { const char *key; char *dst; size_t size; int rank; } Field;

bool desktop_has_item(const char *list, const char *item) {
    size_t n = strlen(item);
    for (const char *p = list; *p;) {
        size_t len = strcspn(p, ";");
        if (len == n && strncmp(p, item, n) == 0) return true;
        p += len + (p[len] ? 1 : 0);
    }
    return false;
}

bool desktop_parse(char *text, const DesktopLang *lang, DesktopEntry *out) {
    memset(out, 0, sizeof *out);
    Field fields[] = {
        { "Name", out->name, sizeof out->name, -1 },
        { "GenericName", out->generic, sizeof out->generic, -1 },
        { "Comment", out->comment, sizeof out->comment, -1 },
        { "Keywords", out->keywords, sizeof out->keywords, -1 },
    };
    bool in_entry = false, found = false, is_app = false, no_display = false, hidden = false, only_show = false;
    bool exec_cut = false;

    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        size_t len = strlen(line);
        if (len && line[len - 1] == '\r') line[--len] = '\0';
        if (len == 0 || line[0] == '#') continue;
        if (line[0] == '[') {
            in_entry = strcmp(line, "[Desktop Entry]") == 0;
            found |= in_entry;
            continue;
        }
        if (!in_entry) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = line, *value = eq + 1;
        while (*value == ' ') value++;
        for (char *e = key + strlen(key); e > key && e[-1] == ' '; ) *--e = '\0';

        char *bracket = strchr(key, '[');
        int rank = 0;
        if (bracket) {
            size_t blen = strlen(bracket);
            if (bracket[blen - 1] != ']') continue;
            bracket[blen - 1] = '\0';
            const char *loc = bracket + 1;
            *bracket = '\0';
            if (lang->full[0] && strcmp(loc, lang->full) == 0) rank = strcmp(lang->full, lang->base) == 0 ? 1 : 2;
            else if (lang->base[0] && strcmp(loc, lang->base) == 0) rank = 1;
            else continue;                  /* another language */
        }
        unescape(value);
        for (size_t i = 0; i < sizeof fields / sizeof *fields; i++)
            if (strcmp(key, fields[i].key) == 0 && rank > fields[i].rank) {
                fields[i].rank = rank;
                desktop_copy(fields[i].dst, fields[i].size, value);
            }
        if (bracket) continue;              /* nothing else is translated */
        if (strcmp(key, "Type") == 0) is_app = strcmp(value, "Application") == 0;
        else if (strcmp(key, "Exec") == 0) exec_cut = !desktop_copy(out->exec, sizeof out->exec, value);
        else if (strcmp(key, "TryExec") == 0) desktop_copy(out->tryexec, sizeof out->tryexec, value);
        else if (strcmp(key, "Icon") == 0) desktop_copy(out->icon, sizeof out->icon, value);
        else if (strcmp(key, "Categories") == 0) desktop_copy(out->categories, sizeof out->categories, value);
        else if (strcmp(key, "Terminal") == 0) out->terminal = strcmp(value, "true") == 0;
        else if (strcmp(key, "NoDisplay") == 0) no_display = strcmp(value, "true") == 0;
        else if (strcmp(key, "Hidden") == 0) hidden = strcmp(value, "true") == 0;
        else if (strcmp(key, "OnlyShowIn") == 0) only_show = value[0] != '\0';
    }
    /* An entry for one desktop only (GNOME, KDE...) is not for this one. */
    out->shown = found && is_app && !exec_cut && out->name[0] && out->exec[0] && !no_display && !hidden && !only_show;
    return found && is_app;
}

bool desktop_command(const char *exec, char *out, size_t size) {
    size_t n = 0;
    for (const char *p = exec; *p; p++) {
        if (*p == '%' && p[1]) {
            p++;
            if (*p != '%') continue;        /* %f, %U, %i ...: arguments the menu has none for */
        }
        if (n + 1 >= size) return false;
        out[n++] = *p;
    }
    out[n] = '\0';
    while (n > 0 && isspace((unsigned char)out[n - 1])) out[--n] = '\0';
    size_t start = strspn(out, " \t");
    memmove(out, out + start, n - start + 1);
    return out[0] != '\0';
}
