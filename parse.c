#include <stdio.h>
#include <string.h>

#include "parse.h"

/*
 * Parsing turns one line of text into a Pipeline the executor can run.
 * Example:  ls | grep c > out.txt
 *   cmd[0]: argv = {"ls", NULL}
 *   cmd[1]: argv = {"grep", "c", NULL}, outfile = "out.txt"
 *
 * Operators | < > must be separate words (surrounded by spaces).
 * This file does not run anything; it only fills in the structs.
 */

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/*
 * Split `line` into words. tokens[i] points at the first letter of word i
 * inside `line` itself — we do not copy the text.
 * Each space is overwritten with '\0' so that word becomes a C string.
 * Returns the number of tokens, or -1 if there are too many.
 */
static int split_words(char *line, char **tokens, int max)
{
    int n = 0;
    int i = 0;

    while (line[i] != '\0') {
        while (is_space(line[i])) {
            i++;
        }
        if (line[i] == '\0') {
            break;
        }
        if (n >= max) {
            fprintf(stderr, "too many tokens\n");
            return -1;
        }
        tokens[n++] = &line[i]; /* remember where this word starts */
        while (line[i] != '\0' && !is_space(line[i])) {
            i++;
        }
        if (line[i] != '\0') {
            line[i] = '\0'; /* cut the word off from the rest of the line */
            i++;
        }
    }
    tokens[n] = NULL;
    return n;
}

static void init_command(Command *c)
{
    c->argc = 0;
    c->argv[0] = NULL;
    c->infile = NULL;
    c->outfile = NULL;
}

static int is_operator(const char *tok)
{
    return strcmp(tok, "|") == 0 || strcmp(tok, "<") == 0 || strcmp(tok, ">") == 0;
}

int parse_line(char *line, Pipeline *out)
{
    char *tokens[MAX_TOKENS + 1];
    int ntok;
    int t;
    int c = 0; /* 0 = left command, 1 = right command after a pipe */

    out->ncmds = 0;
    init_command(&out->cmd[0]);
    init_command(&out->cmd[1]);

    ntok = split_words(line, tokens, MAX_TOKENS);
    if (ntok < 0) {
        return -1;
    }
    if (ntok == 0) {
        return 0; /* blank line */
    }

    for (t = 0; t < ntok; t++) {
        char *tok = tokens[t];

        if (strcmp(tok, "|") == 0) {
            if (out->cmd[c].argc == 0) {
                fprintf(stderr, "syntax error: empty command before |\n");
                return -1;
            }
            if (c == 1) {
                fprintf(stderr, "this shell supports a single pipe\n");
                return -1;
            }
            c = 1;
            continue;
        }

        if (strcmp(tok, "<") == 0 || strcmp(tok, ">") == 0) {
            if (t + 1 >= ntok || is_operator(tokens[t + 1])) {
                fprintf(stderr, "syntax error: missing filename after %s\n", tok);
                return -1;
            }
            t++;
            if (tok[0] == '<') {
                out->cmd[c].infile = tokens[t];
            } else {
                out->cmd[c].outfile = tokens[t];
            }
            continue;
        }

        if (out->cmd[c].argc >= MAX_ARGS - 1) {
            fprintf(stderr, "too many arguments\n");
            return -1;
        }
        /* Ordinary word: program name or argument. Keep argv NULL-terminated. */
        out->cmd[c].argv[out->cmd[c].argc++] = tok;
        out->cmd[c].argv[out->cmd[c].argc] = NULL;
    }

    if (out->cmd[c].argc == 0) {
        fprintf(stderr, "syntax error: empty command\n");
        return -1;
    }

    out->ncmds = c + 1;
    return 0;
}
