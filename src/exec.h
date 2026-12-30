#ifndef MINISH_EXEC_H
#define MINISH_EXEC_H

#include "parse.h"

/*
 * Execute a parsed pipeline: builtins in-process when the pipeline is a
 * single command, otherwise fork/exec with pipes and redirections.
 * Handles foreground waiting and background job registration.
 * Sets *should_exit when the `exit` builtin runs.
 * Returns the pipeline exit status (status of the last stage).
 */
int execute_pipeline(const Pipeline *pipeline, const char *raw_line,
                     int interactive, int *should_exit);

#endif /* MINISH_EXEC_H */
