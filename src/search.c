#include "search.h"
#include <ctype.h>
#include <string.h>

/* What U+00C0..U+00FF (the second byte 0x80..0xBF after 0xC3) become; '\0' is kept as it is. */
static const char latin1[65] =
    "aaaaaaaceeeeiiiidnooooo\0ouuuuyts"   /* U+00C0..U+00DF: A-grave .. sharp s */
    "aaaaaaaceeeeiiiidnooooo\0ouuuuyty";   /* U+00E0..U+00FF */

size_t search_fold(const char *in, char *out, size_t size) {
    size_t n = 0;
    if (size == 0) return 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && n + 1 < size; p++) {
        unsigned char c = *p;
        if (c == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) {
            char folded = latin1[p[1] - 0x80];
            p++;
            if (folded) {
                out[n++] = folded;
                continue;
            }
            /* x and the division sign: keep the two bytes if they fit */
            if (n + 2 >= size) break;
            out[n++] = (char)0xC3;
            out[n++] = (char)*p;
            continue;
        }
        out[n++] = (char)tolower(c);   /* ASCII only: the locale is "C", and bytes of other characters are left alone */
    }
    out[n] = '\0';
    return n;
}

void query_parse(Query *q, const char *typed) {
    char folded[QUERY_MAX * 2 + 1];
    q->count = 0;
    search_fold(typed, folded, sizeof folded);
    for (const char *p = folded; *p && q->count < QUERY_WORDS;) {
        p += strspn(p, " \t");
        size_t n = strcspn(p, " \t");
        if (n == 0) break;
        if (n >= sizeof q->word[0]) n = sizeof q->word[0] - 1;
        memcpy(q->word[q->count], p, n);
        q->word[q->count][n] = '\0';
        q->count++;
        p += strcspn(p, " \t");
    }
}

/* 3: the text starts with the word; 2: a word of the text does; 1: it is inside one; 0: not found. */
static int where(const char *text, const char *word) {
    int best = 0;
    for (const char *p = strstr(text, word); p; p = strstr(p + 1, word)) {
        if (p == text) return 3;
        if (!isalnum((unsigned char)p[-1]) && (unsigned char)p[-1] < 0x80) best = 2;
        else if (best == 0) best = 1;
    }
    return best;
}

int search_score(const Query *q, const char *name, const char *other) {
    static const int in_name[4] = { 0, 55, 80, 100 }, in_other[4] = { 0, 15, 40, 45 };
    int total = 0;
    if (q->count == 0) return 0;
    for (int i = 0; i < q->count; i++) {
        int a = in_name[where(name, q->word[i])], b = in_other[where(other, q->word[i])];
        if (a == 0 && b == 0) return 0;
        total += a > b ? a : b;
    }
    if (q->count == 1 && strcmp(name, q->word[0]) == 0) total += 30;   /* exactly the name */
    return total;
}
