#!/usr/bin/env bash
# Pipe commands into mini-shell and check the results.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SHELL_BIN="$ROOT/minishell"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

fail() {
    echo "FAIL: $1" >&2
    exit 1
}

pass() {
    echo "ok  $1"
}

run_shell() {
    # Feed a script on stdin. The shell hides the prompt when stdin is not a tty.
    printf '%s\n' "$@" "exit" | "$SHELL_BIN"
}

# --- echo ---
out="$(run_shell "echo hello world")"
[[ "$out" == *"hello world"* ]] || fail "echo hello world"
pass "external command"

# --- empty input and unknown command ---
out="$(run_shell "" "   " "definitely_not_a_command_xyz" 2>&1)"
[[ "$out" == *"definitely_not_a_command_xyz: command not found"* ]] || fail "unknown command"
pass "empty input and unknown command"

# --- cd and pwd ---
out="$(run_shell "cd $TMP" "pwd")"
[[ "$out" == *"$TMP"* ]] || fail "cd then pwd"
pass "cd"

out="$(run_shell "cd /no/such/mini-shell-dir" "echo still-here" 2>&1)"
[[ "$out" == *"still-here"* ]] || fail "shell continues after bad cd"
pass "bad cd does not kill the shell"

# --- pipe ---
out="$(run_shell "echo hello | grep hello")"
[[ "$out" == *"hello"* ]] || fail "pipe"
pass "single pipe"

# --- output redirect ---
run_shell "echo redirected > $TMP/out.txt" >/dev/null
[[ "$(cat "$TMP/out.txt")" == "redirected" ]] || fail "output redirect"
pass "output redirect >"

# --- input redirect ---
echo "from-file" > "$TMP/in.txt"
out="$(run_shell "cat < $TMP/in.txt")"
[[ "$out" == *"from-file"* ]] || fail "input redirect"
pass "input redirect <"

# --- pipe plus redirect ---
run_shell "echo piped | grep piped > $TMP/pipe.txt" >/dev/null
[[ "$(cat "$TMP/pipe.txt")" == "piped" ]] || fail "pipe with redirect"
pass "pipe and redirect"

# --- help ---
out="$(run_shell "help")"
[[ "$out" == *"cd"* && "$out" == *"exit"* ]] || fail "help"
pass "help"

# --- syntax error ---
out="$(run_shell "echo hi |" 2>&1)"
[[ "$out" == *"syntax error"* ]] || fail "syntax error"
pass "syntax error"

# --- Ctrl-C must not kill the shell ---
FIFO="$TMP/in.fifo"
mkfifo "$FIFO"
"$SHELL_BIN" < "$FIFO" > "$TMP/sig.out" &
pid=$!
exec 3>"$FIFO"
sleep 0.1
kill -INT "$pid"
sleep 0.1
echo "echo alive-after-int" >&3
echo "exit" >&3
exec 3>&-
wait "$pid"
grep -q "alive-after-int" "$TMP/sig.out" || fail "Ctrl-C killed the shell"
pass "Ctrl-C does not kill the shell"

echo "all tests passed"
