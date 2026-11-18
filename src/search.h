#ifndef SEARCH_H
#define SEARCH_H

#include <stdbool.h>
#include <stddef.h>
#include "tunables.h"

/* Matching what is typed with what an entry says. Both are "folded" first: lower case, and the
 * accents of Latin-1 removed, so that "camera" finds "Câmera" and "ARTE" finds "arte". */

/* Folds UTF-8 `in` into `out` (NUL-terminated, cut to `size`); returns the bytes written. */
size_t search_fold(const char *in, char *out, size_t size);

/* What was typed: its folded words, at most QUERY_WORDS of them. */
typedef struct {
    char word[QUERY_WORDS][48];
    int count;
} Query;
void query_parse(Query *q, const char *typed);

/* How well an entry answers the query, 0 for not at all. Every word must be found, in the name
 * (worth most) or in the other words that describe the entry. `name` and `other` are folded. A
 * word counts most at the start of the text, then at the start of a word, then anywhere. */
int search_score(const Query *q, const char *name, const char *other);

#endif
