# mini-shell

A small Unix shell in C: commands, `cd`, pipes, and redirects — plus
background jobs and real job control (`jobs` / `fg` / `bg`, Ctrl-C and
Ctrl-Z acting on the foreground job, not the shell).

Written from scratch in C11 against POSIX APIs only — no external
dependencies, no readline. Built to understand how a shell actually works
underneath: tokenizing, `fork`/`execvp`, pipe plumbing, process groups,
and signal handling.

## Features

- **REPL** with a prompt showing the current directory (`~` for `$HOME`);
  reads lines with `getline`, exits cleanly on EOF
- **Tokenizer** with single/double quotes, backslash escapes, `#` comments,
  `$VAR` / `${VAR}` / `$?` expansion, and `~` expansion
- **External commands** via `fork` + `execvp` (PATH lookup); unknown
  commands report `minish: <cmd>: No such file or directory` and exit 127
- **Pipelines** with any number of stages (`cmd1 | cmd2 | cmd3`);
  exit status is the last stage's, like a POSIX shell without `pipefail`
- **Redirection**: `<`, `>`, `>>`, `2>`, `2>>`, combined freely with pipes
- **Builtins**: `cd` (including `cd -`), `pwd`, `echo -n`, `history`
  (in-memory), `jobs`, `fg`, `bg`, `wait`, `export`, `unset`, `help`, `exit`
- **Job control**: background jobs with `&`, each pipeline in its own
  process group, terminal handoff with `tcsetpgrp`, SIGCHLD reaping so
  no zombies, `[id] Done/Stopped` notifications before the prompt

## Build and run

```sh
make        # builds ./minish (-std=c11 -Wall -Wextra -Werror)
./minish
make test   # runs the test suite
make clean
```

## Example session

Real output from an actual run (prompt shown as it appears interactively;
job ids count every pipeline launched):

```text
$ ./minish
minish:~$ echo "hello, shell" | tr a-z A-Z
HELLO, SHELL
minish:~$ mkdir demo
minish:~$ cd demo
minish:~/demo$ echo first > notes.txt
minish:~/demo$ echo second >> notes.txt
minish:~/demo$ cat notes.txt
first
second
minish:~/demo$ sleep 0.2 &
[4] 10266
minish:~/demo$ jobs
[4] Running	sleep 0.2 &
minish:~/demo$ wait
minish:~/demo$ echo status=$?
status=0
```

Ctrl-C / Ctrl-Z behave as you'd expect interactively (verified over a pty):

```text
minish:~$ sleep 3
^C
minish:~$ echo alive $?
alive 130
minish:~$ sleep 3
^Z[3] Stopped	sleep 3
minish:~$ bg
[3] sleep 3 &
minish:~$ jobs
[3] Running	sleep 3
```

## Architecture

```text
line ──► parse.c ──► Pipeline { Command[] } ──► exec.c ──► fork/execvp
              │              │                       │
              │              │                       ├─ pipes + dup2
              │              │                       ├─ redirections
              │              │                       └─ process group + tcsetpgrp
              │              └─ argv, infile/outfile/errfile, background flag
              └─ tokenizer: quotes, escapes, $VAR/$?, ~, comments
builtins.c ── cd/pwd/echo/history/jobs/fg/bg/wait/export/unset/help/exit
jobs.c ────── job table, waitpid bookkeeping, notifications
main.c ────── REPL, prompt, signal setup
```

- `src/parse.c` — tokenizer + recursive-descent-free pipeline builder.
  Produces a `Pipeline` of `Command`s, each with an argv vector and
  optional redirection targets. Syntax errors (unterminated quote, pipe
  with no right-hand side, redirection with no target) are reported
  without executing anything.
- `src/exec.c` — creates `n-1` pipes for an `n`-stage pipeline, forks
  each stage into a shared process group, wires stdin/stdout with `dup2`,
  applies redirections, and `execvp`s. A single foreground builtin runs
  in-process (so `cd`/`export` persist), with its redirections applied
  temporarily via saved fds; builtins inside pipelines run in a child.
- `src/jobs.c` — the job table. Tracks every pid in a pipeline so the
  exit status comes from the last stage even if it finishes first.
  `jobs_wait_foreground` waits with `WUNTRACED` so a stopped job returns
  control to the prompt instead of hanging the shell.
- `src/main.c` — the shell ignores `SIGINT`/`SIGTSTP`/`SIGTTIN`/`SIGTTOU`
  and children reset them to `SIG_DFL`, so terminal signals hit the
  foreground job. `SIGCHLD` sets a flag (no `SA_RESTART`) so `getline`
  wakes, finished background jobs are reaped and reported, and no
  zombies accumulate. One subtlety: children take the terminal with
  `tcsetpgrp` *before* resetting `SIGTTOU`, otherwise the call itself
  would stop them.

## Tests

`make test` runs `tests/run_tests.sh`: 18 cases that feed command scripts
to the shell via stdin in isolated temp directories and diff stdout —
echo/quotes/escapes, comments, two- and three-stage pipes, all
redirection forms, pipe+redirect, `cd`/`pwd`, pipeline exit-status rules,
127 for unknown commands, export/unset/expansion, history, background
jobs with `jobs`/`wait`, and exit-code propagation. Interactive job
control (Ctrl-C, Ctrl-Z, `fg`/`bg`) was verified manually over a pty.

## Limitations

Honest list — this is a teaching shell, not bash:

- No `&&`, `||`, `;` sequencing, subshells, or command substitution
  (`$(...)` / backticks)
- No globbing (`*` is passed through literally), no brace expansion
- No line editing or persistent history file (history is in-memory;
  arrow keys send escape sequences to the line)
- No `2>&1` / fd duplication, here-documents, or process substitution
- `export NAME` without `=value` is a no-op; no shell-local variables
  separate from the environment
- Job ids increment for foreground pipelines too, and `fg`/`bg` accept
  `%id` or a bare id (no `%+` / `%-` / prefix matching)

## Roadmap

- `&&` / `||` / `;` list execution with short-circuiting
- Glob expansion and `2>&1`
- Line editing (own termios-based editor) + history file
- CI running `make test` on every push

## License

MIT — see [LICENSE](LICENSE).
