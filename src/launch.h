#ifndef LAUNCH_H
#define LAUNCH_H

#include <stdbool.h>
#include <stddef.h>

/* True if `program` (a name looked up in $PATH, or an absolute path) is an executable file. */
bool launch_has(const char *program);

/* `s` in single quotes for the shell, written to out. False if it does not fit. */
bool launch_quote(const char *s, char *out, size_t size);

/* The command that runs `command` in a terminal: `terminal` is the one the settings name, or ""
 * for the first one found. False if there is no terminal or it does not fit. */
bool launch_in_terminal(const char *terminal, const char *command, char *out, size_t size);

/* Starts `command` through the shell, on its own: its own session, nothing on the standard streams,
 * and no wait. False if it could not be started. */
bool launch_run(const char *command);

#endif
