#include "launch.h"
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool executable_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
}

bool launch_has(const char *program) {
    if (program[0] == '\0') return false;
    if (program[0] == '/') return executable_file(program);
    const char *path = getenv("PATH");
    if (!path) return false;
    char full[1024];
    for (const char *p = path; *p;) {
        size_t len = strcspn(p, ":");
        if (len > 0 && snprintf(full, sizeof full, "%.*s/%s", (int)len, p, program) < (int)sizeof full && executable_file(full))
            return true;
        p += len + (p[len] ? 1 : 0);
    }
    return false;
}

bool launch_quote(const char *s, char *out, size_t size) {
    size_t n = 0;
    if (size < 3) return false;
    out[n++] = '\'';
    for (; *s; s++) {
        size_t need = *s == '\'' ? 4 : 1;      /* ' becomes '\'' */
        if (n + need + 2 > size) return false;
        if (*s == '\'') {
            memcpy(out + n, "'\\''", 4);
            n += 4;
        } else {
            out[n++] = *s;
        }
    }
    out[n++] = '\'';
    out[n] = '\0';
    return true;
}

/* Terminals, in the order they are tried when the settings name none. */
static const char *const terminals[] = {
    "xdg-terminal-exec", "foot", "kitty", "alacritty", "wezterm", "ghostty", "konsole",
    "gnome-terminal", "xfce4-terminal", "xterm",
};

bool launch_in_terminal(const char *terminal, const char *command, char *out, size_t size) {
    char word[128];
    if (terminal[0]) {
        snprintf(word, sizeof word, "%s", terminal);
        word[strcspn(word, " ")] = '\0';        /* "kitty --single-instance": the program is the first word */
    } else {
        word[0] = '\0';
        for (size_t i = 0; i < sizeof terminals / sizeof *terminals && !word[0]; i++)
            if (launch_has(terminals[i])) snprintf(word, sizeof word, "%s", terminals[i]);
        if (!word[0]) return false;
        terminal = word;
    }
    const char *base = strrchr(word, '/');
    base = base ? base + 1 : word;
    /* How each one is told to run a command: xdg-terminal-exec takes it as it is, GNOME's after "--". */
    const char *flag = strcmp(base, "xdg-terminal-exec") == 0 ? "" :
                       strcmp(base, "gnome-terminal") == 0 ? "-- " : "-e ";
    char quoted[1024];
    if (!launch_quote(command, quoted, sizeof quoted)) return false;
    return snprintf(out, size, "%s %ssh -c %s", terminal, flag, quoted) < (int)size;
}

bool launch_run(const char *command) {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        setsid();
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGCHLD, SIG_DFL);       /* this process ignores it, which a program should not inherit */
        signal(SIGPIPE, SIG_DFL);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            dup2(null, STDIN_FILENO);
            dup2(null, STDOUT_FILENO);
            dup2(null, STDERR_FILENO);
        }
        for (int fd = 3; fd < 64; fd++) close(fd);   /* the Wayland connection, among others */
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    return true;
}
