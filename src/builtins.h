#ifndef MINISH_BUILTINS_H
#define MINISH_BUILTINS_H

#include "parse.h"

/* Record a line in the in-memory history list. */
void history_add(const char *line);

/* Nonzero if `name` is a shell builtin. */
int is_builtin(const char *name);

/*
 * Run a builtin in the shell process (so cd/export/history take effect).
 * `interactive` tells fg whether it may hand over the terminal.
 * Sets *should_exit when the `exit` builtin runs.
 * Returns the builtin's exit status.
 */
int run_builtin(const Command *cmd, int interactive, int *should_exit);

#endif /* MINISH_BUILTINS_H */
