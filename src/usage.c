#include "usage.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "atomic_file.h"
#include "paths.h"

bool usage_path(char *out, size_t size) {
    char state[PATHS_LEN];
    return paths_state(state, sizeof state) && snprintf(out, size, "%s/pac/pacmenu/usage", state) < (int)size;
}

static bool valid_id(const char *id) {
    if (id[0] == '\0') return false;
    for (const unsigned char *p = (const unsigned char *)id; *p; p++)
        if (*p < 0x20 || *p == 0x7F) return false;
    return true;
}

bool usage_load(Usage *u, const char *path) {
    u->count = 0;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT;
    struct stat st;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
              (st.st_mode & (S_IWGRP | S_IWOTH)) == 0 && st.st_size <= USAGE_FILE_MAX;
    if (ok) {
        static char buf[USAGE_FILE_MAX + 1];
        ssize_t n = read(fd, buf, USAGE_FILE_MAX);
        if (n < 0) n = 0;
        buf[n] = '\0';
        for (char *line = buf, *next; line && *line && u->count < USAGE_MAX; line = next) {
            next = strchr(line, '\n');
            if (next) *next++ = '\0';
            char *end = line;
            unsigned long uses = isdigit((unsigned char)line[0]) ? strtoul(line, &end, 10) : 0;
            if (uses == 0 || end == line || *end != ' ' || uses > 1000000) continue;
            const char *id = end + 1;
            if (!valid_id(id) || strlen(id) >= sizeof u->item[0].id) continue;
            strcpy(u->item[u->count].id, id);
            u->item[u->count].uses = (uint32_t)uses;
            u->count++;
        }
    }
    close(fd);
    return ok;
}

uint32_t usage_get(const Usage *u, const char *id) {
    for (int i = 0; i < u->count; i++)
        if (strcmp(u->item[i].id, id) == 0) return u->item[i].uses;
    return 0;
}

void usage_bump(Usage *u, const char *id) {
    if (!valid_id(id) || strlen(id) >= sizeof u->item[0].id) return;
    for (int i = 0; i < u->count; i++)
        if (strcmp(u->item[i].id, id) == 0) {
            if (u->item[i].uses < 1000000) u->item[i].uses++;
            return;
        }
    int at = u->count;
    if (at == USAGE_MAX) {      /* full: the record of what is used least makes room */
        at = 0;
        for (int i = 1; i < u->count; i++)
            if (u->item[i].uses < u->item[at].uses) at = i;
    } else {
        u->count++;
    }
    strcpy(u->item[at].id, id);
    u->item[at].uses = 1;
}

/* mkdir -p, each folder 0700 (given here, not left to the umask). */
static bool make_dirs(const char *path) {
    char tmp[PATHS_LEN * 2];
    if (snprintf(tmp, sizeof tmp, "%s", path) >= (int)sizeof tmp) return false;
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (mkdir(tmp, 0700) < 0 && errno != EEXIST) return false;
        *p = '/';
    }
    return true;
}

bool usage_save(const Usage *u, const char *path) {
    /* One line is "uses id\n": at most 10 digits, a space, the id and a newline. */
    static char text[USAGE_MAX * (10 + 1 + sizeof(u->item[0].id) + 1)];
    char dir[PATHS_LEN * 2];
    if (snprintf(dir, sizeof dir, "%s", path) >= (int)sizeof dir) return false;
    char *slash = strrchr(dir, '/');
    if (!slash) return false;
    *slash = '\0';
    if (!make_dirs(dir) || (mkdir(dir, 0700) < 0 && errno != EEXIST)) return false;

    size_t len = 0;
    for (int i = 0; i < u->count; i++) {
        int n = snprintf(text + len, sizeof text - len, "%u %s\n", (unsigned)u->item[i].uses, u->item[i].id);
        if (n < 0 || (size_t)n >= sizeof text - len) return false;
        len += (size_t)n;
    }
    return atomic_write(path, text, len);
}
