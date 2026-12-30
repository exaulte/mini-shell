#define _POSIX_C_SOURCE 200809L

#include "parse.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- small growable string buffer ------------------------------------ */

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} StrBuf;

static int sb_putc(StrBuf *sb, char c)
{
    if (sb->len + 2 > sb->cap) {
        size_t ncap = sb->cap ? sb->cap * 2 : 32;
        char *nbuf = realloc(sb->buf, ncap);
        if (!nbuf)
            return -1;
        sb->buf = nbuf;
        sb->cap = ncap;
    }
    sb->buf[sb->len++] = c;
    sb->buf[sb->len] = '\0';
    return 0;
}

static int sb_puts(StrBuf *sb, const char *s)
{
    for (; *s; s++) {
        if (sb_putc(sb, *s) != 0)
            return -1;
    }
    return 0;
}

/* ---- tokens ----------------------------------------------------------- */

typedef enum {
    TOK_WORD,
    TOK_PIPE,
    TOK_IN,       /* <   */
    TOK_OUT,      /* >   */
    TOK_APPEND,   /* >>  */
    TOK_ERR,      /* 2>  */
    TOK_ERR_APP,  /* 2>> */
    TOK_AMP,      /* &   */
    TOK_END
} TokKind;

typedef struct {
    TokKind kind;
    char *word; /* only for TOK_WORD */
} Token;

typedef struct {
    Token *toks;
    size_t len;
    size_t cap;
} TokVec;

static int tok_push(TokVec *v, TokKind kind, char *word)
{
    if (v->len == v->cap) {
        size_t ncap = v->cap ? v->cap * 2 : 16;
        Token *nt = realloc(v->toks, ncap * sizeof *nt);
        if (!nt)
            return -1;
        v->toks = nt;
        v->cap = ncap;
    }
    v->toks[v->len].kind = kind;
    v->toks[v->len].word = word;
    v->len++;
    return 0;
}

static void tok_free_all(TokVec *v)
{
    for (size_t i = 0; i < v->len; i++)
        free(v->toks[i].word);
    free(v->toks);
    v->toks = NULL;
    v->len = v->cap = 0;
}

/* Expand $VAR / ${VAR} / $? at *pp (pointing at '$'); advances *pp. */
static int expand_dollar(const char **pp, int last_status, StrBuf *out)
{
    const char *p = *pp + 1; /* skip '$' */
    if (*p == '?') {
        char num[16];
        snprintf(num, sizeof num, "%d", last_status);
        *pp = p + 1;
        return sb_puts(out, num);
    }
    if (*p == '{') {
        const char *close = strchr(p, '}');
        if (!close) { /* literal '$' */
            *pp = p;
            return sb_putc(out, '$');
        }
        size_t nlen = (size_t)(close - (p + 1));
        char *name = strndup(p + 1, nlen);
        if (!name)
            return -1;
        const char *val = getenv(name);
        free(name);
        *pp = close + 1;
        return val ? sb_puts(out, val) : 0;
    }
    if (isalpha((unsigned char)*p) || *p == '_') {
        const char *start = p;
        while (isalnum((unsigned char)*p) || *p == '_')
            p++;
        char *name = strndup(start, (size_t)(p - start));
        if (!name)
            return -1;
        const char *val = getenv(name);
        free(name);
        *pp = p;
        return val ? sb_puts(out, val) : 0;
    }
    *pp = p;
    return sb_putc(out, '$');
}

/*
 * Tokenize the line. Returns 0 on success, -1 on error (*err set).
 * A '#' that starts a word begins a comment running to end of line.
 */
static int tokenize(const char *line, int last_status, TokVec *out, char **err)
{
    const char *p = line;
    while (*p) {
        while (*p && isspace((unsigned char)*p))
            p++;
        if (!*p || *p == '#')
            break;

        if (*p == '|') {
            p++;
            if (tok_push(out, TOK_PIPE, NULL) != 0)
                goto oom;
            continue;
        }
        if (*p == '&') {
            p++;
            if (tok_push(out, TOK_AMP, NULL) != 0)
                goto oom;
            continue;
        }
        if (*p == '<') {
            p++;
            if (tok_push(out, TOK_IN, NULL) != 0)
                goto oom;
            continue;
        }
        if (*p == '>') {
            p++;
            TokKind k = TOK_OUT;
            if (*p == '>') {
                p++;
                k = TOK_APPEND;
            }
            if (tok_push(out, k, NULL) != 0)
                goto oom;
            continue;
        }
        if (*p == '2' && p[1] == '>') {
            p += 2;
            TokKind k = TOK_ERR;
            if (*p == '>') {
                p++;
                k = TOK_ERR_APP;
            }
            if (tok_push(out, k, NULL) != 0)
                goto oom;
            continue;
        }

        /* A word: sequence of quoted/unquoted fragments. */
        StrBuf sb = {0};
        int at_word_start = 1;
        while (*p && !isspace((unsigned char)*p) && *p != '|' && *p != '<' &&
               *p != '>' && *p != '&' &&
               !(*p == '2' && p[1] == '>' && at_word_start)) {
            if (*p == '\'') {
                p++;
                while (*p && *p != '\'') {
                    if (sb_putc(&sb, *p++) != 0)
                        goto oom_word;
                }
                if (!*p) {
                    free(sb.buf);
                    *err = strdup("unterminated single quote");
                    return -1;
                }
                p++; /* closing quote */
            } else if (*p == '"') {
                p++;
                while (*p && *p != '"') {
                    if (*p == '\\' && (p[1] == '"' || p[1] == '\\' ||
                                       p[1] == '$' || p[1] == '`')) {
                        if (sb_putc(&sb, p[1]) != 0)
                            goto oom_word;
                        p += 2;
                    } else if (*p == '$') {
                        if (expand_dollar(&p, last_status, &sb) != 0)
                            goto oom_word;
                    } else {
                        if (sb_putc(&sb, *p++) != 0)
                            goto oom_word;
                    }
                }
                if (!*p) {
                    free(sb.buf);
                    *err = strdup("unterminated double quote");
                    return -1;
                }
                p++;
            } else if (*p == '\\') {
                if (p[1]) {
                    if (sb_putc(&sb, p[1]) != 0)
                        goto oom_word;
                    p += 2;
                } else {
                    p++;
                }
            } else if (*p == '$') {
                if (expand_dollar(&p, last_status, &sb) != 0)
                    goto oom_word;
            } else if (*p == '~' && at_word_start &&
                       (p[1] == '/' || p[1] == '\0' ||
                        isspace((unsigned char)p[1]))) {
                const char *home = getenv("HOME");
                if (home && sb_puts(&sb, home) != 0)
                    goto oom_word;
                if (!home && sb_putc(&sb, '~') != 0)
                    goto oom_word;
                p++;
            } else {
                if (sb_putc(&sb, *p++) != 0)
                    goto oom_word;
            }
            at_word_start = 0;
        }
        if (!sb.buf) { /* empty quoted string "" */
            sb.buf = strdup("");
            if (!sb.buf)
                goto oom;
        }
        if (tok_push(out, TOK_WORD, sb.buf) != 0) {
            free(sb.buf);
            goto oom;
        }
        continue;

    oom_word:
        free(sb.buf);
        goto oom;
    }
    if (tok_push(out, TOK_END, NULL) != 0)
        goto oom;
    return 0;

oom:
    *err = strdup("out of memory");
    return -1;
}

/* ---- pipeline construction -------------------------------------------- */

static int cmd_add_arg(Command *cmd, char *arg)
{
    char **nargv = realloc(cmd->argv, (size_t)(cmd->argc + 2) * sizeof *nargv);
    if (!nargv)
        return -1;
    cmd->argv = nargv;
    cmd->argv[cmd->argc++] = arg;
    cmd->argv[cmd->argc] = NULL;
    return 0;
}

static void command_free(Command *cmd)
{
    for (int i = 0; i < cmd->argc; i++)
        free(cmd->argv[i]);
    free(cmd->argv);
    free(cmd->infile);
    free(cmd->outfile);
    free(cmd->errfile);
    memset(cmd, 0, sizeof *cmd);
}

void pipeline_free(Pipeline *pipeline)
{
    if (!pipeline)
        return;
    for (int i = 0; i < pipeline->ncmds; i++)
        command_free(&pipeline->cmds[i]);
    free(pipeline->cmds);
    memset(pipeline, 0, sizeof *pipeline);
}

int parse_line(const char *line, int last_status, Pipeline *out, char **err)
{
    memset(out, 0, sizeof *out);
    *err = NULL;

    TokVec toks = {0};
    if (tokenize(line, last_status, &toks, err) != 0) {
        tok_free_all(&toks);
        return -1;
    }
    if (toks.len == 1) { /* only TOK_END */
        tok_free_all(&toks);
        return 1;
    }

    size_t i = 0;
    int cap = 0;
    for (;;) {
        if (out->ncmds == cap) {
            cap = cap ? cap * 2 : 4;
            Command *nc = realloc(out->cmds, (size_t)cap * sizeof *nc);
            if (!nc) {
                *err = strdup("out of memory");
                goto fail;
            }
            out->cmds = nc;
        }
        Command *cmd = &out->cmds[out->ncmds];
        memset(cmd, 0, sizeof *cmd);
        out->ncmds++;

        /* Consume words and redirections for this stage. */
        while (toks.toks[i].kind == TOK_WORD ||
               toks.toks[i].kind == TOK_IN || toks.toks[i].kind == TOK_OUT ||
               toks.toks[i].kind == TOK_APPEND ||
               toks.toks[i].kind == TOK_ERR ||
               toks.toks[i].kind == TOK_ERR_APP) {
            TokKind k = toks.toks[i].kind;
            if (k == TOK_WORD) {
                if (cmd_add_arg(cmd, toks.toks[i].word) != 0) {
                    *err = strdup("out of memory");
                    goto fail;
                }
                toks.toks[i].word = NULL; /* ownership moved */
                i++;
            } else {
                i++; /* operator */
                if (toks.toks[i].kind != TOK_WORD) {
                    *err = strdup("redirection missing target file");
                    goto fail;
                }
                char *target = toks.toks[i].word;
                toks.toks[i].word = NULL;
                i++;
                char **slot = (k == TOK_IN)    ? &cmd->infile
                              : (k == TOK_ERR || k == TOK_ERR_APP)
                                  ? &cmd->errfile
                                  : &cmd->outfile;
                free(*slot);
                *slot = target;
                if (k == TOK_APPEND)
                    cmd->append = 1;
                if (k == TOK_OUT)
                    cmd->append = 0;
                if (k == TOK_ERR_APP)
                    cmd->err_append = 1;
                if (k == TOK_ERR)
                    cmd->err_append = 0;
            }
        }

        if (cmd->argc == 0) {
            *err = strdup("empty command in pipeline");
            goto fail;
        }

        if (toks.toks[i].kind == TOK_PIPE) {
            i++;
            if (toks.toks[i].kind == TOK_END || toks.toks[i].kind == TOK_AMP) {
                *err = strdup("pipe missing right-hand command");
                goto fail;
            }
            continue;
        }
        if (toks.toks[i].kind == TOK_AMP) {
            out->background = 1;
            i++;
        }
        break;
    }

    if (toks.toks[i].kind != TOK_END) {
        *err = strdup("unexpected token after command");
        goto fail;
    }

    tok_free_all(&toks);
    return 0;

fail:
    tok_free_all(&toks);
    pipeline_free(out);
    return -1;
}
