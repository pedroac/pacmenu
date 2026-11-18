#ifndef DESKTOP_H
#define DESKTOP_H

#include <stdbool.h>
#include <stddef.h>

/* What pacmenu reads from one .desktop file (freedesktop Desktop Entry Specification): a fixed
 * record, so that reading a file allocates nothing. Text that does not fit is cut at a character. */
typedef struct {
    char name[160], generic[96], comment[256], keywords[256], categories[256];
    char icon[192], exec[512], tryexec[128];
    bool terminal;
    bool shown;             /* an application that may be listed: not NoDisplay, not Hidden, not for one desktop only */
} DesktopEntry;

/* The language the localized keys (Name[pt_BR]) are picked for: "pt_BR", or "pt", or "pt_BR.UTF-8@x". */
typedef struct { char full[32], base[32]; } DesktopLang;
void desktop_lang(DesktopLang *l, const char *language);

/* Reads the [Desktop Entry] group of `text` (NUL-terminated, edited in place). Returns false if
 * there is none, or it is not an application. */
bool desktop_parse(char *text, const DesktopLang *lang, DesktopEntry *out);

/* The command of an Exec value without its field codes (%f %U ...): "firefox %u" gives "firefox".
 * Returns false if nothing is left, or it does not fit. */
bool desktop_command(const char *exec, char *out, size_t size);

/* Copies src into dst (of size), cutting at a character if it does not fit. False if it was cut. */
bool desktop_copy(char *dst, size_t size, const char *src);

/* True if the ';'-separated list ("Network;WebBrowser;") has exactly this item. */
bool desktop_has_item(const char *list, const char *item);

#endif
