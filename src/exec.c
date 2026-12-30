#define _POSIX_C_SOURCE 200809L

#include "exec.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include "builtins.h"
#include "jobs.h"

/* Apply a command's redirections to fds 0/1/2. Child-side; exits on error. */
static void apply_redirections_or_exit(const Command *cmd)
{
    if (cmd->infile) {
        int fd = open(cmd->infile, O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "minish: %s: %s\n", cmd->infile, strerror(errno));
            _exit(1);
        }
        dup2(fd, STDIN_FILENO);
        close(fd);
    }
    if (cmd->outfile) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        int fd = open(cmd->outfile, flags, 0644);
        if (fd < 0) {
            fprintf(stderr, "minish: %s: %s\n", cmd->outfile, strerror(errno));
            _exit(1);
        }
        dup2(fd, STDOUT_FILENO);
        close(fd);
    }
    if (cmd->errfile) {
        int flags = O_WRONLY | O_CREAT | (cmd->err_append ? O_APPEND : O_TRUNC);
        int fd = open(cmd->errfile, flags, 0644);
        if (fd < 0) {
            fprintf(stderr, "minish: %s: %s\n", cmd->errfile, strerror(errno));
            _exit(1);
        }
        dup2(fd, STDERR_FILENO);
        close(fd);
    }
}

/*
 * Run a single builtin in-process, temporarily applying its redirections
 * so e.g. `echo hi > file` and `jobs > file` behave as expected.
 */
static int run_builtin_with_redirects(const Command *cmd, int interactive,
                                      int *should_exit)
{
    int saved[3] = {-1, -1, -1};
    const char *files[3] = {cmd->infile, cmd->outfile, cmd->errfile};
    int flags[3] = {O_RDONLY,
                    O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC),
                    O_WRONLY | O_CREAT | (cmd->err_append ? O_APPEND : O_TRUNC)};

    fflush(stdout);
    for (int fd = 0; fd < 3; fd++) {
        if (!files[fd])
            continue;
        int nfd = open(files[fd], flags[fd], 0644);
        if (nfd < 0) {
            fprintf(stderr, "minish: %s: %s\n", files[fd], strerror(errno));
            for (int i = 0; i < fd; i++) {
                if (saved[i] >= 0) {
                    dup2(saved[i], i);
                    close(saved[i]);
                }
            }
            return 1;
        }
        saved[fd] = dup(fd);
        dup2(nfd, fd);
        close(nfd);
    }

    int status = run_builtin(cmd, interactive, should_exit);

    fflush(stdout);
    for (int fd = 0; fd < 3; fd++) {
        if (saved[fd] >= 0) {
            dup2(saved[fd], fd);
            close(saved[fd]);
        }
    }
    return status;
}

static void child_reset_signals(void)
{
    signal(SIGINT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
}

int execute_pipeline(const Pipeline *pipeline, const char *raw_line,
                     int interactive, int *should_exit)
{
    int n = pipeline->ncmds;

    /* Single builtin, foreground: run in the shell process. */
    if (n == 1 && !pipeline->background &&
        is_builtin(pipeline->cmds[0].argv[0])) {
        return run_builtin_with_redirects(&pipeline->cmds[0], interactive,
                                          should_exit);
    }

    int (*pipes)[2] = NULL;
    if (n > 1) {
        pipes = malloc((size_t)(n - 1) * sizeof *pipes);
        if (!pipes) {
            fprintf(stderr, "minish: out of memory\n");
            return 1;
        }
        for (int i = 0; i < n - 1; i++) {
            if (pipe(pipes[i]) != 0) {
                fprintf(stderr, "minish: pipe: %s\n", strerror(errno));
                for (int j = 0; j < i; j++) {
                    close(pipes[j][0]);
                    close(pipes[j][1]);
                }
                free(pipes);
                return 1;
            }
        }
    }

    pid_t *pids = malloc((size_t)n * sizeof *pids);
    if (!pids) {
        fprintf(stderr, "minish: out of memory\n");
        free(pipes);
        return 1;
    }

    pid_t pgid = 0;
    int launched = 0;
    for (int i = 0; i < n; i++) {
        const Command *cmd = &pipeline->cmds[i];
        fflush(stdout);
        pid_t pid = fork();
        if (pid < 0) {
            fprintf(stderr, "minish: fork: %s\n", strerror(errno));
            break;
        }
        if (pid == 0) {
            /* Child. Join the pipeline's process group and take the
             * terminal BEFORE resetting signals: SIGTTOU is still ignored
             * (inherited from the shell), so tcsetpgrp cannot stop us. */
            if (pgid == 0)
                pgid = getpid();
            setpgid(0, pgid);
            if (interactive && !pipeline->background)
                tcsetpgrp(STDIN_FILENO, pgid);
            child_reset_signals();

            if (i > 0)
                dup2(pipes[i - 1][0], STDIN_FILENO);
            if (i < n - 1)
                dup2(pipes[i][1], STDOUT_FILENO);
            for (int j = 0; j < n - 1; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }
            apply_redirections_or_exit(cmd);

            if (is_builtin(cmd->argv[0])) {
                int dummy_exit = 0;
                int status = run_builtin(cmd, 0, &dummy_exit);
                fflush(stdout);
                _exit(status);
            }
            execvp(cmd->argv[0], cmd->argv);
            int e = errno;
            fprintf(stderr, "minish: %s: %s\n", cmd->argv[0], strerror(e));
            _exit(e == ENOENT ? 127 : 126);
        }
        /* Parent. */
        if (pgid == 0)
            pgid = pid;
        /* Race with the child's own setpgid is expected and harmless. */
        setpgid(pid, pgid);
        pids[launched++] = pid;
    }

    for (int j = 0; j < n - 1; j++) {
        close(pipes[j][0]);
        close(pipes[j][1]);
    }
    free(pipes);

    if (launched == 0) {
        free(pids);
        return 1;
    }

    Job *job = jobs_add(pgid, pids, launched, raw_line);
    free(pids);
    if (!job) {
        fprintf(stderr, "minish: out of memory\n");
        return 1;
    }

    if (pipeline->background) {
        printf("[%d] %ld\n", job->id, (long)pgid);
        fflush(stdout);
        return 0;
    }
    return jobs_wait_foreground(job, interactive);
}
