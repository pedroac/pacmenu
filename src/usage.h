#ifndef USAGE_H
#define USAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "tunables.h"

/* What the person opened, and how many times: the only thing pacmenu remembers (principle 31). A
 * table of at most USAGE_MAX records, kept in a text file of "uses id" lines in the person's own
 * state folder, mode 0600. The ids are the catalog's ("firefox.desktop"), never a command line or
 * a file name that was typed. */
typedef struct {
    struct { char id[96]; uint32_t uses; } item[USAGE_MAX];
    int count;
} Usage;

/* Reads the file at `path`. A missing file is no usage. A file that is not a regular file of the
 * person, is writable by others or is too large is ignored. Returns false if it was ignored for
 * one of those reasons (so that the caller can say so once). */
bool usage_load(Usage *u, const char *path);

uint32_t usage_get(const Usage *u, const char *id);

/* Counts one more use. When the table is full the least used record is dropped. */
void usage_bump(Usage *u, const char *id);

/* Writes the table to `path` (made private, through a temporary file renamed into place, in
 * folders made 0700 as needed). False if it could not be written. */
bool usage_save(const Usage *u, const char *path);

/* The path of the usage file in the state folder; false if there is no state folder. */
bool usage_path(char *out, size_t size);

#endif
