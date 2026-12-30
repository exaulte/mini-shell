#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "builtins.h"
#include "exec.h"
#include "jobs.h"
#include "parse.h"

static volatile sig_atomic_t child_changed = 0;

static void on_sigchld(int signo)
{
    (void)signo;
    child_changed = 1;
}

static void print_prompt(void)
{
    char cwd[PATH_MAX];
    const char *shown = "?";
    char display[PATH_MAX];
    if (getcwd(cwd, sizeof cwd)) {
        const char *home = getenv("HOME");
        size_t hlen = home ? strlen(home) : 0;
        if (home && strncmp(cwd, home, hlen) == 0 &&
            (cwd[hlen] == '\0' || cwd[hlen] == '/'))
            snprintf(display, sizeof display, "~%s", cwd + hlen);
        else
            snprintf(display, sizeof display, "%s", cwd);
        shown = display;
    }
    printf("minish:%s$ ", shown);
    fflush(stdout);
}

/* Trim trailing newline and surrounding whitespace for history display. */
static char *trimmed_dup(const char *line)
{
    while (*line == ' ' || *line == '\t')
        line++;
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                       line[len - 1] == ' ' || line[len - 1] == '\t'))
        len--;
    return strndup(line, len);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    int interactive = isatty(STDIN_FILENO);

    /*
     * The shell itself ignores job-control signals; foreground children
     * reset them to SIG_DFL (see exec.c) so Ctrl-C / Ctrl-Z act on the
     * job, not the shell. SIGCHLD just sets a flag (no SA_RESTART, so
     * getline wakes up and we can reap + notify before the next prompt).
     */
    signal(SIGINT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGCHLD, &sa, NULL);

    if (interactive) {
        /* Become our own process-group leader and take the terminal. */
        setpgid(0, 0);
        tcsetpgrp(STDIN_FILENO, getpgrp());
    }

    char *line = NULL;
    size_t line_cap = 0;
    int last_status = 0;
    int should_exit = 0;

    while (!should_exit) {
        jobs_reap_notify();
        child_changed = 0;
        if (interactive)
            print_prompt();

        errno = 0;
        ssize_t nread = getline(&line, &line_cap, stdin);
        if (nread < 0) {
            if (errno == EINTR) {
                clearerr(stdin);
                continue; /* reap + reprompt */
            }
            if (interactive)
                putchar('\n');
            break; /* EOF */
        }

        char *trimmed = trimmed_dup(line);
        if (!trimmed || trimmed[0] == '\0') {
            free(trimmed);
            continue;
        }
        history_add(trimmed);

        Pipeline pipeline;
        char *err = NULL;
        int rc = parse_line(line, last_status, &pipeline, &err);
        if (rc == 1) { /* blank / comment only */
            free(trimmed);
            continue;
        }
        if (rc < 0) {
            fprintf(stderr, "minish: %s\n", err ? err : "syntax error");
            free(err);
            free(trimmed);
            last_status = 2;
            continue;
        }

        last_status = execute_pipeline(&pipeline, trimmed, interactive,
                                       &should_exit);
        pipeline_free(&pipeline);
        free(trimmed);
    }

    free(line);
    return last_status;
}
