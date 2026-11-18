#ifndef PACMENU_TUNABLES_H
#define PACMENU_TUNABLES_H
/* Everything in pacmenu that a person may want to change: sizes, limits and defaults. Each can be
 * set when building, without editing a file:
 *
 *     make CFLAGS="-O2 -DNAME=value"
 *
 * Build every file with the same values. A value that would make the code unsafe or useless is
 * refused by the checks at the end of this file, at build time. */

/* ---- catalog: what the menu knows about ---- */
/* Entries (apps, folders, session actions). A full desktop has 100 to 400 apps; the rest is room. */
#ifndef MAX_ENTRIES
#define MAX_ENTRIES 2048
#endif
/* Bytes of text for all the entries together (names, descriptions, search words, commands): an app
 * takes about 700. Measured on 166 .desktop files: 60 KiB. */
#ifndef TEXT_POOL
#define TEXT_POOL (1024 * 1024)
#endif
/* The largest .desktop file that is read, in bytes. A real one is 1 to 10 KiB. */
#ifndef DESKTOP_MAX_SIZE
#define DESKTOP_MAX_SIZE (64 * 1024)
#endif
/* How deep the folders of applications/ are followed (kde4/foo.desktop has the id kde4-foo). */
#ifndef APPS_MAX_DEPTH
#define APPS_MAX_DEPTH 3
#endif
/* The most results shown for a search or a group. */
#ifndef MAX_LIST
#define MAX_LIST 512
#endif

/* ---- what is shown ---- */
/* Entries in the "Essentials" and "Recent" parts of the first screen. */
#ifndef MAX_ESSENTIALS
#define MAX_ESSENTIALS 8
#endif
#ifndef MAX_RECENT
#define MAX_RECENT 4
#endif
/* An app launched fewer times than this is not "recent": one launch by mistake must not show up. */
#ifndef RECENT_MIN_USES
#define RECENT_MIN_USES 2
#endif

/* ---- usage: what is remembered (principle 31) ---- */
/* Entries kept in the usage file, and the largest the file may be. */
#ifndef USAGE_MAX
#define USAGE_MAX 256
#endif
#ifndef USAGE_FILE_MAX
#define USAGE_FILE_MAX (32 * 1024)
#endif
/* Uses that count towards a search ranking: more than this adds nothing. */
#ifndef USAGE_RANK_CAP
#define USAGE_RANK_CAP 20
#endif

/* ---- text ---- */
/* The search line, in bytes. */
#ifndef QUERY_MAX
#define QUERY_MAX 128
#endif
/* The most words of a search. */
#ifndef QUERY_WORDS
#define QUERY_WORDS 8
#endif

/* How long typing must pause, in milliseconds, before the results are spoken: one announcement for
 * a word, not one for each key. */
#ifndef SPEECH_DEBOUNCE_MS
#define SPEECH_DEBOUNCE_MS 800
#endif

/* The same for moving about (arrow keys, sections, the pointer): short, but enough that holding a
 * key says only where it stops. */
#ifndef SPEECH_NAV_DEBOUNCE_MS
#define SPEECH_NAV_DEBOUNCE_MS 500
#endif

/* How long after the name of what has the focus its description is said, if the focus stays. */
#ifndef SPEECH_DESC_DELAY_MS
#define SPEECH_DESC_DELAY_MS 1500
#endif

/* ---- icons ---- */
/* Pictures kept: what is on the screen at once is about 40; the rest is room for scrolling. */
#ifndef ICON_CACHE
#define ICON_CACHE 160
#endif
/* The most icons made from an SVG file in one frame, each by a run of rsvg-convert (about 15 ms):
 * the rest come in the next frames, so that the menu opens at once. */
#ifndef ICON_SVG_PER_FRAME
#define ICON_SVG_PER_FRAME 6
#endif
/* The longest a rsvg-convert run may take, in milliseconds, and the most it may write, in bytes. */
#ifndef SVG_WAIT_MS
#define SVG_WAIT_MS 1500
#endif
#ifndef SVG_OUT_MAX
#define SVG_OUT_MAX (512 * 1024)
#endif

/* ---- display ---- */
/* The largest scale the compositor may ask for. */
#ifndef MAX_SCALE
#define MAX_SCALE 8.0
#endif
#ifndef DEFAULT_REPEAT_RATE
#define DEFAULT_REPEAT_RATE 25
#endif
#ifndef DEFAULT_REPEAT_DELAY
#define DEFAULT_REPEAT_DELAY 600
#endif

/* ---- checks: a build with values that cannot work stops here ---- */
_Static_assert(MAX_ENTRIES >= 64 && MAX_ENTRIES <= 65535, "MAX_ENTRIES must fit an index of 16 bits");
_Static_assert(MAX_LIST >= 16 && MAX_LIST <= MAX_ENTRIES, "MAX_LIST must be at most MAX_ENTRIES");
_Static_assert(QUERY_WORDS >= 1 && QUERY_WORDS <= 32, "QUERY_WORDS out of range");
_Static_assert(QUERY_MAX >= 16 && QUERY_MAX < 512, "QUERY_MAX must fit a Field (FIELD_MAX is 512)");
_Static_assert(SPEECH_DEBOUNCE_MS >= 0 && SPEECH_DEBOUNCE_MS <= 5000, "SPEECH_DEBOUNCE_MS out of range");
_Static_assert(SPEECH_NAV_DEBOUNCE_MS >= 0 && SPEECH_NAV_DEBOUNCE_MS <= 5000, "SPEECH_NAV_DEBOUNCE_MS out of range");
_Static_assert(USAGE_MAX >= 8, "USAGE_MAX too small");
_Static_assert(TEXT_POOL >= 16 * 1024, "TEXT_POOL too small");

#endif
