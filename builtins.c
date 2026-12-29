#include <stdio.h>
#include <stdlib.h> /* getenv */
#include <string.h> /* strcmp */
#include <unistd.h> /* chdir */

#include "builtins.h"

/*
 * Built-ins are commands the shell runs itself, instead of fork/exec.
 * cd must work this way: it has to change the shell's own directory.
 */

int is_builtin(const char *name)
{
    if (name == NULL) {
        return 0;
    }
    /* strcmp returns 0 when the two strings are equal. */
    return strcmp(name, "cd") == 0
        || strcmp(name, "exit") == 0
        || strcmp(name, "help") == 0;
}

static int builtin_cd(Command *cmd)
{
    const char *dir = cmd->argv[1];

    if (dir == NULL) { /* "cd" with no path goes home */
        dir = getenv("HOME");
        if (dir == NULL) {
            fprintf(stderr, "cd: HOME is not set\n");
            return 1;
        }
    }
    if (chdir(dir) != 0) { /* changes THIS process's directory */
        perror("cd");
        return 1;
    }
    return 0;
}

static int builtin_help(void)
{
    printf("mini-shell: a tiny Unix shell for learning OS concepts\n");
    printf("Built-ins:\n");
    printf("  cd [dir]   change directory (no dir = home)\n");
    printf("  exit       leave the shell\n");
    printf("  help       show this message\n");
    printf("Also: external programs, one pipe (|), redirects (< and >).\n");
    printf("Write | < > as separate words, for example: ls | grep c > out.txt\n");
    return 0;
}

int run_builtin(Command *cmd, int *should_exit)
{
    if (strcmp(cmd->argv[0], "cd") == 0) {
        return builtin_cd(cmd);
    }
    if (strcmp(cmd->argv[0], "exit") == 0) {
        *should_exit = 1; /* main() sees this and leaves the loop */
        return 0;
    }
    if (strcmp(cmd->argv[0], "help") == 0) {
        return builtin_help();
    }
    return 1;
}
