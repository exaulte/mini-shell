#ifndef EXECUTE_H
#define EXECUTE_H

#include "parse.h"

/* Run one command or a single pipe. Sets *should_exit if the user typed exit. */
int execute(Pipeline *pipeline, int *should_exit);

#endif
