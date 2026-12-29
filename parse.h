#ifndef PARSE_H
#define PARSE_H

#define MAX_TOKENS 64
#define MAX_ARGS   32

/*
 * One command after parsing.
 * argv[0] is the program name, argv[1]... are arguments, and the last slot is NULL
 * because execvp() expects that. infile/outfile are NULL when < or > was not used.
 */
typedef struct {
    char *argv[MAX_ARGS];
    int argc;
    char *infile;  /* filename after <, or NULL */
    char *outfile; /* filename after >, or NULL */
} Command;

/* ncmds is 0 for a blank line, 1 for a command, 2 for "a | b". */
typedef struct {
    Command cmd[2];
    int ncmds;
} Pipeline;

/* Parse `line` in place. Returns 0 on success, -1 on a syntax error. */
int parse_line(char *line, Pipeline *out);

#endif
