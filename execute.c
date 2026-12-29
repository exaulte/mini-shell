#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>  /* open, O_RDONLY, O_CREAT, ... */
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h> /* waitpid, WIFEXITED, ... */
#include <unistd.h>   /* fork, execvp, pipe, dup2, close */

#include "builtins.h"
#include "execute.h"

/*
 * A file descriptor is a small integer that stands for an open file.
 * 0 = stdin, 1 = stdout, 2 = stderr.
 *
 * dup2(fd, 1) makes stdout refer to the same open file as fd.
 * After that, anything the program prints goes to that file.
 *
 * _exit() leaves immediately. We use it in the child so we do not flush
 * the parent's stdio buffers a second time.
 */

/*
 * Rewire stdin (fd 0) and stdout (fd 1) for < and >.
 * Only the child calls this, so the shell keeps its own terminal.
 */
static void apply_redirects(Command *cmd)
{
    if (cmd->infile != NULL) {
        int fd = open(cmd->infile, O_RDONLY);
        if (fd < 0) {
            perror(cmd->infile);
            _exit(1);
        }
        dup2(fd, STDIN_FILENO); /* fd 0 now reads from the file */
        close(fd);              /* stdin still holds the file open */
    }
    if (cmd->outfile != NULL) {
        /* Create the file if needed; erase it first if it already exists. */
        int fd = open(cmd->outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            perror(cmd->outfile);
            _exit(1);
        }
        dup2(fd, STDOUT_FILENO); /* fd 1 now writes to the file */
        close(fd);
    }
}

/* Run one command in this child. Never returns. */
static void run_command(Command *cmd)
{
    signal(SIGINT, SIG_DFL); /* Ctrl-C should kill the command, not the shell */
    apply_redirects(cmd);

    if (is_builtin(cmd->argv[0])) {
        int should_exit = 0;
        _exit(run_builtin(cmd, &should_exit));
    }

    /*
     * execvp looks up argv[0] on PATH (so "ls" finds /bin/ls).
     * On success it never returns: this same PID is now the new program,
     * and it still has the stdin/stdout we set up above.
     */
    execvp(cmd->argv[0], cmd->argv);

    /* execvp only returns if it failed, usually because the command is unknown. */
    fprintf(stderr, "%s: command not found\n", cmd->argv[0]);
    _exit(127);
}

/* Wait until child `pid` finishes. Return its exit status. */
static int wait_for(pid_t pid)
{
    int status;
    pid_t w;

    do {
        w = waitpid(pid, &status, 0); /* retry if Ctrl-C interrupted the wait */
    } while (w < 0 && errno == EINTR);

    if (w < 0) {
        perror("waitpid");
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status); /* normal exit, e.g. 0 for success */
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status); /* killed by a signal, e.g. Ctrl-C */
    }
    return 1;
}

/* Built-ins run in the parent so cd and exit change the shell itself. */
static int run_single(Command *cmd, int *should_exit)
{
    pid_t pid;

    if (is_builtin(cmd->argv[0])) {
        return run_builtin(cmd, should_exit);
    }

    /*
     * fork() clones this process. After it returns, two processes run here:
     *   child  sees pid == 0
     *   parent sees pid == the child's PID
     */
    pid = fork();
    if (pid < 0) {
        perror("fork");
        return 1;
    }
    if (pid == 0) {
        run_command(cmd); /* child: never returns */
    }
    return wait_for(pid); /* parent: wait, then the prompt comes back */
}

/*
 * ls | grep foo
 * pipefd[0] is the read end, pipefd[1] is the write end.
 * Left stdout -> pipe; right stdin <- pipe.
 */
static int run_pipe(Pipeline *p)
{
    int pipefd[2];
    pid_t left;
    pid_t right;

    if (pipe(pipefd) < 0) {
        perror("pipe");
        return 1;
    }

    left = fork();
    if (left < 0) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return 1;
    }
    if (left == 0) {
        close(pipefd[0]);                 /* left does not read from the pipe */
        dup2(pipefd[1], STDOUT_FILENO);   /* left's stdout goes into the pipe */
        close(pipefd[1]);
        run_command(&p->cmd[0]);
    }

    right = fork();
    if (right < 0) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        wait_for(left);
        return 1;
    }
    if (right == 0) {
        close(pipefd[1]);                /* right does not write to the pipe */
        dup2(pipefd[0], STDIN_FILENO);   /* right's stdin comes from the pipe */
        close(pipefd[0]);
        run_command(&p->cmd[1]);
    }

    /* Parent must close both ends, or the reader never sees end-of-file. */
    close(pipefd[0]);
    close(pipefd[1]);
    wait_for(left);
    return wait_for(right);
}

int execute(Pipeline *pipeline, int *should_exit)
{
    if (pipeline->ncmds == 1) {
        return run_single(&pipeline->cmd[0], should_exit);
    }
    return run_pipe(pipeline);
}
