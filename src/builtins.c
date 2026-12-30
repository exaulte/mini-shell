#define _POSIX_C_SOURCE 200809L

#include "builtins.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "jobs.h"

/* ---- history ---------------------------------------------------------- */

static char **history_items = NULL;
static int history_len = 0;
static int history_cap = 0;

void history_add(const char *line)
{
    if (history_len == history_cap) {
        int ncap = history_cap ? history_cap * 2 : 64;
        char **ni = realloc(history_items, (size_t)ncap * sizeof *ni);
        if (!ni)
            return;
        history_items = ni;
        history_cap = ncap;
    }
    history_items[history_len] = strdup(line);
    if (history_items[history_len])
        history_len++;
}

static int builtin_history(const Command *cmd)
{
    (void)cmd;
    for (int i = 0; i < history_len; i++)
        printf("%5d  %s\n", i + 1, history_items[i]);
    fflush(stdout);
    return 0;
}

/* ---- simple builtins --------------------------------------------------- */

static int builtin_cd(const Command *cmd)
{
    const char *dir = cmd->argc > 1 ? cmd->argv[1] : getenv("HOME");
    if (!dir) {
        fprintf(stderr, "minish: cd: HOME not set\n");
        return 1;
    }
    if (strcmp(dir, "-") == 0) {
        dir = getenv("OLDPWD");
        if (!dir) {
            fprintf(stderr, "minish: cd: OLDPWD not set\n");
            return 1;
        }
        printf("%s\n", dir);
    }
    char cwd[PATH_MAX];
    const char *oldpwd = getcwd(cwd, sizeof cwd) ? cwd : NULL;
    if (chdir(dir) != 0) {
        fprintf(stderr, "minish: cd: %s: %s\n", dir, strerror(errno));
        return 1;
    }
    if (oldpwd)
        setenv("OLDPWD", oldpwd, 1);
    if (getcwd(cwd, sizeof cwd))
        setenv("PWD", cwd, 1);
    return 0;
}

static int builtin_pwd(const Command *cmd)
{
    (void)cmd;
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof cwd)) {
        fprintf(stderr, "minish: pwd: %s\n", strerror(errno));
        return 1;
    }
    printf("%s\n", cwd);
    fflush(stdout);
    return 0;
}

static int builtin_echo(const Command *cmd)
{
    int i = 1;
    int newline = 1;
    if (i < cmd->argc && strcmp(cmd->argv[i], "-n") == 0) {
        newline = 0;
        i++;
    }
    for (; i < cmd->argc; i++) {
        if (i > 1 && !(i == 2 && !newline))
            putchar(' ');
        fputs(cmd->argv[i], stdout);
    }
    if (newline)
        putchar('\n');
    fflush(stdout);
    return 0;
}

static int builtin_exit(const Command *cmd, int *should_exit)
{
    *should_exit = 1;
    if (cmd->argc > 1)
        return atoi(cmd->argv[1]) & 0xFF;
    return 0;
}

static int builtin_export(const Command *cmd)
{
    if (cmd->argc < 2) {
        extern char **environ;
        for (char **e = environ; *e; e++)
            printf("%s\n", *e);
        fflush(stdout);
        return 0;
    }
    int status = 0;
    for (int i = 1; i < cmd->argc; i++) {
        char *eq = strchr(cmd->argv[i], '=');
        if (eq) {
            *eq = '\0';
            if (setenv(cmd->argv[i], eq + 1, 1) != 0) {
                fprintf(stderr, "minish: export: %s: %s\n", cmd->argv[i],
                        strerror(errno));
                status = 1;
            }
            *eq = '=';
        }
        /* `export NAME` alone: already in environment or a no-op here. */
    }
    return status;
}

static int builtin_unset(const Command *cmd)
{
    for (int i = 1; i < cmd->argc; i++)
        unsetenv(cmd->argv[i]);
    return 0;
}

static int builtin_help(const Command *cmd)
{
    (void)cmd;
    printf(
        "minish — a small Unix shell in C\n"
        "Builtins: cd [dir|-], pwd, echo [-n] [args...], history,\n"
        "          jobs, fg [%%id], bg [%%id], wait [%%id],\n"
        "          export [NAME=value...], unset NAME..., help, exit [n]\n"
        "Syntax:   pipelines (cmd1 | cmd2), redirection (<, >, >>, 2>, 2>>),\n"
        "          background jobs (cmd &), quotes, $VAR / $? expansion,\n"
        "          # comments\n");
    fflush(stdout);
    return 0;
}

/* ---- job-control builtins ---------------------------------------------- */

/* Parse an optional %id / id argument; default is the most recent job. */
static Job *job_arg(const Command *cmd, const char *who)
{
    if (cmd->argc < 2)
        return jobs_most_recent();
    const char *arg = cmd->argv[1];
    if (arg[0] == '%')
        arg++;
    char *end = NULL;
    long id = strtol(arg, &end, 10);
    if (!end || *end != '\0' || id <= 0) {
        fprintf(stderr, "minish: %s: %s: not a job id\n", who, cmd->argv[1]);
        return NULL;
    }
    Job *job = jobs_find((int)id);
    if (!job)
        fprintf(stderr, "minish: %s: %%%ld: no such job\n", who, id);
    return job;
}

static int builtin_jobs(const Command *cmd)
{
    (void)cmd;
    jobs_print();
    return 0;
}

static int builtin_fg(const Command *cmd, int interactive)
{
    jobs_reap_notify();
    Job *job = job_arg(cmd, "fg");
    if (!job) {
        if (cmd->argc < 2)
            fprintf(stderr, "minish: fg: no current job\n");
        return 1;
    }
    printf("%s\n", job->cmdline);
    fflush(stdout);
    job->state = JOB_RUNNING;
    job->stopped = 0;
    kill(-job->pgid, SIGCONT);
    return jobs_wait_foreground(job, interactive);
}

static int builtin_bg(const Command *cmd)
{
    jobs_reap_notify();
    Job *job = job_arg(cmd, "bg");
    if (!job) {
        if (cmd->argc < 2)
            fprintf(stderr, "minish: bg: no current job\n");
        return 1;
    }
    if (job->state == JOB_RUNNING) {
        fprintf(stderr, "minish: bg: job %d already running\n", job->id);
        return 1;
    }
    job->state = JOB_RUNNING;
    job->stopped = 0;
    kill(-job->pgid, SIGCONT);
    printf("[%d] %s &\n", job->id, job->cmdline);
    fflush(stdout);
    return 0;
}

static int builtin_wait(const Command *cmd)
{
    if (cmd->argc >= 2) {
        Job *job = job_arg(cmd, "wait");
        if (!job)
            return 1;
        /* Wait without terminal handoff: job stays in background. */
        while (job->remaining > 0 && job->state != JOB_STOPPED) {
            int ws;
            pid_t pid = waitpid(-job->pgid, &ws, WUNTRACED);
            if (pid < 0) {
                if (errno == EINTR)
                    continue;
                break;
            }
            /* Reuse foreground bookkeeping via a manual note: simplest is
             * to mark progress here mirroring jobs.c semantics. */
            if (WIFSTOPPED(ws)) {
                job->state = JOB_STOPPED;
                job->last_status = 128 + WSTOPSIG(ws);
                break;
            }
            job->remaining--;
            if (pid == job->pids[job->npids - 1]) {
                job->last_status = WIFEXITED(ws) ? WEXITSTATUS(ws)
                                   : WIFSIGNALED(ws)
                                       ? 128 + WTERMSIG(ws)
                                       : 1;
            }
        }
        int status = job->last_status;
        if (job->remaining == 0)
            jobs_remove(job);
        return status;
    }
    /* Wait for every background job. */
    int status = 0;
    Job *job;
    while ((job = jobs_most_recent()) != NULL) {
        Command fake = {0};
        char idbuf[16];
        snprintf(idbuf, sizeof idbuf, "%d", job->id);
        char *argv[] = {(char *)"wait", idbuf, NULL};
        fake.argv = argv;
        fake.argc = 2;
        int waited_id = job->id;
        status = builtin_wait(&fake);
        if (jobs_find(waited_id) != NULL)
            break; /* stopped job: don't spin */
    }
    jobs_reap_notify();
    return status;
}

/* ---- dispatch ------------------------------------------------------------ */

static const char *const BUILTIN_NAMES[] = {
    "cd", "pwd", "exit", "echo", "history", "jobs",
    "fg", "bg", "wait", "export", "unset", "help",
};

int is_builtin(const char *name)
{
    for (size_t i = 0; i < sizeof BUILTIN_NAMES / sizeof *BUILTIN_NAMES; i++) {
        if (strcmp(name, BUILTIN_NAMES[i]) == 0)
            return 1;
    }
    return 0;
}

int run_builtin(const Command *cmd, int interactive, int *should_exit)
{
    const char *name = cmd->argv[0];
    if (strcmp(name, "cd") == 0)
        return builtin_cd(cmd);
    if (strcmp(name, "pwd") == 0)
        return builtin_pwd(cmd);
    if (strcmp(name, "exit") == 0)
        return builtin_exit(cmd, should_exit);
    if (strcmp(name, "echo") == 0)
        return builtin_echo(cmd);
    if (strcmp(name, "history") == 0)
        return builtin_history(cmd);
    if (strcmp(name, "jobs") == 0)
        return builtin_jobs(cmd);
    if (strcmp(name, "fg") == 0)
        return builtin_fg(cmd, interactive);
    if (strcmp(name, "bg") == 0)
        return builtin_bg(cmd);
    if (strcmp(name, "wait") == 0)
        return builtin_wait(cmd);
    if (strcmp(name, "export") == 0)
        return builtin_export(cmd);
    if (strcmp(name, "unset") == 0)
        return builtin_unset(cmd);
    if (strcmp(name, "help") == 0)
        return builtin_help(cmd);
    return 127;
}
