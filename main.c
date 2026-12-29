/* Ask the headers for POSIX functions such as getline() and sigaction(). */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>  /* errno, EINTR */
#include <signal.h> /* SIGINT, sigaction */
#include <stdio.h>  /* printf, getline */
#include <stdlib.h> /* free */
#include <unistd.h> /* getcwd, isatty, write */

#include "execute.h"
#include "parse.h"

/*
 * Called when the user presses Ctrl-C.
 * write() is safe inside a signal handler; printf() is not.
 * We only print a newline so the next prompt starts on a fresh line.
 */
static void on_sigint(int signo)
{
    (void)signo; /* we do not need the signal number */
    write(STDOUT_FILENO, "\n", 1);
}

/* Tell the kernel: when SIGINT arrives, call on_sigint instead of killing us. */
static void install_signals(void)
{
    struct sigaction sa;

    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* do not restart getline/waitpid after Ctrl-C */
    sigaction(SIGINT, &sa, NULL);
}

/* Prompt is the current directory plus "$ ", for example: /tmp$  */
static void print_prompt(void)
{
    char cwd[4096];

    if (getcwd(cwd, sizeof cwd) != NULL) {
        printf("%s$ ", cwd);
    } else {
        printf("mini-shell$ ");
    }
    fflush(stdout); /* print the prompt now, before we wait for input */
}

int main(void)
{
    char *line = NULL; /* getline allocates and grows this buffer */
    size_t cap = 0;
    /* If stdin is a terminal, show a prompt. If commands are piped in, hide it. */
    int interactive = isatty(STDIN_FILENO);

    install_signals();

    /* The shell loop: prompt, read, parse, execute, repeat. */
    for (;;) {
        Pipeline pipeline;
        ssize_t nread;
        int should_exit = 0;

        if (interactive) {
            print_prompt();
        }

        nread = getline(&line, &cap, stdin);
        if (nread < 0) {
            if (errno == EINTR) {
                /* Ctrl-C while typing: drop the partial line and prompt again. */
                clearerr(stdin);
                continue;
            }
            /* Ctrl-D, or the end of a script piped into the shell. */
            if (interactive) {
                printf("\n");
            }
            break;
        }

        if (parse_line(line, &pipeline) != 0) {
            continue; /* syntax error already printed */
        }
        if (pipeline.ncmds == 0) {
            continue; /* empty input: just show the prompt again */
        }

        execute(&pipeline, &should_exit);
        if (should_exit) {
            break;
        }
    }

    free(line);
    return 0;
}
