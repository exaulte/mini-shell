#ifndef MINISH_PARSE_H
#define MINISH_PARSE_H

#include <stddef.h>

/* One stage of a pipeline: an argv vector plus optional redirections. */
typedef struct {
    char **argv; /* NULL-terminated */
    int argc;
    char *infile;  /* <  file, or NULL */
    char *outfile; /* >  or >> file, or NULL */
    int append;    /* outfile opened with O_APPEND */
    char *errfile; /* 2> or 2>> file, or NULL */
    int err_append;
} Command;

/* A full command line: one or more commands joined by pipes. */
typedef struct {
    Command *cmds;
    int ncmds;
    int background; /* trailing & */
} Pipeline;

/*
 * Parse one input line into a Pipeline.
 *
 * Handles single/double quotes, backslash escapes, # comments,
 * $VAR / $? expansion, ~ expansion, pipes, redirections
 * (<, >, >>, 2>, 2>>) and a trailing & for background jobs.
 *
 * Returns 0 on success, 1 if the line was empty/comment-only,
 * and -1 on a syntax error (message stored in *err, caller frees).
 * On success the caller owns the Pipeline and must pipeline_free() it.
 */
int parse_line(const char *line, int last_status, Pipeline *out, char **err);

void pipeline_free(Pipeline *pipeline);

#endif /* MINISH_PARSE_H */
