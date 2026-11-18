#ifndef ACCOUNT_H
#define ACCOUNT_H

#include <cairo.h>
#include <stdbool.h>
#include <stddef.h>

/* Who is running the menu, so that the person can see it is the right account. */

/* The login name of the user running the program. False if the system does not know it. */
bool account_name(char *out, size_t size);

/* The picture of the user as a square of px pixels, cropped from the middle, or NULL if there is
 * none: ~/.face, ~/.face.icon, then what AccountsService keeps for the user. PNG only. */
cairo_surface_t *account_avatar(const char *user, int px);

#endif
