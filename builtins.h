#ifndef BUILTINS_H
#define BUILTINS_H

#include "parse.h"

int is_builtin(const char *name);

/*
 * Run cd / exit / help in this process. cd must run here: a child changing
 * directory would not affect the shell. Sets *should_exit on exit.
 */
int run_builtin(Command *cmd, int *should_exit);

#endif
