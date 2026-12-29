# mini-shell

A small Unix shell in C. It prints a prompt, reads a command, and runs it — the same loop every terminal uses, written so each step is easy to follow.

## What it does

- Shows the current directory in the prompt
- Runs external programs (`ls`, `grep`, `echo`, …)
- Built-ins: `cd`, `exit`, `help`
- One pipe: `ls | grep foo`
- Redirects: `echo hi > out.txt` and `cat < out.txt`
- Survives empty input, unknown commands, and Ctrl-C

Operators `|`, `<`, and `>` must be separate words. Quotes and extra pipes are not supported.

## Demo

```
/home/daniel/mini-shell$ echo hello
hello
/home/daniel/mini-shell$ ls | grep Makefile
Makefile
/home/daniel/mini-shell$ echo saved > note.txt
/home/daniel/mini-shell$ cat < note.txt
saved
/home/daniel/mini-shell$ cd /tmp
/tmp$ pwd
/tmp
/tmp$ not_a_command
not_a_command: command not found
/tmp$ help
mini-shell: a tiny Unix shell for learning OS concepts
Built-ins:
  cd [dir]   change directory (no dir = home)
  exit       leave the shell
  help       show this message
Also: external programs, one pipe (|), redirects (< and >).
Write | < > as separate words, for example: ls | grep c > out.txt
/tmp$ exit
```

## Build and run

Needs `gcc` and `make`.

```
make
./minishell
make test
make clean
```

## How it works

The shell is a loop: print a prompt, read a line, split it into words, then run the command.

**Processes.** A process is a running program. The shell is one process. To run `ls`, it cannot just call `ls` itself — that would replace the shell. Instead it uses three system calls:

1. **`fork`** — clone the current process. After `fork`, two processes run the same code. The child gets return value `0`; the parent gets the child's PID.
2. **`execvp`** — the child asks the kernel to replace itself with `ls`. Same PID, same open files, new program. If `execvp` returns, the command was not found.
3. **`waitpid`** — the parent sleeps until that child exits, then prints the prompt again.

```
  shell (parent)                    child
  --------------                    -----
  print prompt
  read "ls"
  fork()  ----------------------->  execvp("ls")  -->  ls runs
  waitpid()  <--- ls exits -------
  print prompt
```

**File descriptors.** Every open file (and the terminal) is a small integer. By convention:

- `0` = stdin (keyboard)
- `1` = stdout (screen)
- `2` = stderr (screen, for errors)

`dup2(fd, 1)` makes stdout point at `fd`. After that, anything the program prints goes to that file. That is how `>` works: `open` the file, `dup2` it onto stdout, then `exec`. `<` does the same with stdin.

**Pipes.** `pipe()` creates a one-way byte channel with two descriptors: a read end and a write end. For `ls | grep foo`:

```
  ls                         grep foo
  stdout ----+               +---- stdin
             |     pipe      |
             +--> write  read +
```

The left child `dup2`s the write end onto stdout. The right child `dup2`s the read end onto stdin. The parent closes both ends so `grep` sees end-of-file when `ls` finishes.

**Built-ins.** `cd` must run *inside* the shell. If it ran in a child, only the child would change directory. `exit` and `help` are built-ins for the same reason: they belong to the shell, not to a separate program.

**Ctrl-C.** The terminal sends `SIGINT` to the foreground processes. The shell installs a handler that prints a newline and keeps running. A child resets `SIGINT` to the default so Ctrl-C still stops `sleep 10` or another long command.

## OS concepts

| Concept | Where it shows up |
| --- | --- |
| Processes and PIDs | `fork`, parent vs child |
| Program loading | `execvp` |
| Waiting and exit status | `waitpid` |
| File descriptors | stdin/stdout, `open`, `dup2` |
| Pipes and IPC | `ls \| grep foo` |
| Signals | Ctrl-C / `SIGINT` |
| System calls vs the shell | the kernel does the real work; the shell is the loop around it |

## Files

- `main.c` — prompt, read line, signals, main loop
- `parse.c` — split a line into commands, pipes, and redirects
- `execute.c` — `fork` / `execvp` / `waitpid`, pipes, redirects
- `builtins.c` — `cd`, `exit`, `help`
