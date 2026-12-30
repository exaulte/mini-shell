#!/bin/sh
# Feed command scripts to minish via stdin and diff against expected output.
# Each case runs in its own temp directory so redirects/cd are isolated.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN="$ROOT/minish"
PASS=0
FAIL=0

# run_case <name> <input> <expected-stdout>
run_case() {
    name=$1
    input=$2
    expected=$3
    dir=$(mktemp -d)
    actual=$(cd "$dir" && printf '%s\n' "$input" | timeout 10 "$BIN" 2>/dev/null)
    rm -rf "$dir"
    if [ "$actual" = "$expected" ]; then
        PASS=$((PASS + 1))
        printf 'ok   %s\n' "$name"
    else
        FAIL=$((FAIL + 1))
        printf 'FAIL %s\n  expected: [%s]\n  actual:   [%s]\n' \
            "$name" "$expected" "$actual"
    fi
}

# run_case_contains <name> <input> <substring>
run_case_contains() {
    name=$1
    input=$2
    needle=$3
    dir=$(mktemp -d)
    actual=$(cd "$dir" && printf '%s\n' "$input" | timeout 10 "$BIN" 2>/dev/null)
    rm -rf "$dir"
    case "$actual" in
        *"$needle"*)
            PASS=$((PASS + 1))
            printf 'ok   %s\n' "$name"
            ;;
        *)
            FAIL=$((FAIL + 1))
            printf 'FAIL %s\n  expected to contain: [%s]\n  actual: [%s]\n' \
                "$name" "$needle" "$actual"
            ;;
    esac
}

run_case "echo builtin" \
    'echo hello world' \
    'hello world'

run_case "quotes and escapes" \
    'echo "a  b" '\''c d'\'' e\ f' \
    'a  b c d e f'

run_case "comment" \
    'echo hi # there' \
    'hi'

run_case "two-stage pipe" \
    'echo hello | tr a-z A-Z' \
    'HELLO'

run_case "three-stage pipe" \
    'printf "b\na\nc\n" | sort | head -n 2' \
    'a
b'

run_case "output redirect and append" \
    'echo one > out.txt
echo two >> out.txt
cat out.txt' \
    'one
two'

run_case "input redirect" \
    'echo secret > in.txt
cat < in.txt' \
    'secret'

run_case "pipe plus redirect" \
    'echo abc | tr a-z A-Z > up.txt
cat up.txt' \
    'ABC'

run_case "stderr redirect" \
    'ls /nonexistent-minish-path 2> err.txt
echo rc=$?
grep -q . err.txt
echo grep=$?' \
    'rc=2
grep=0'

run_case "cd and pwd" \
    'mkdir sub
cd sub
pwd | sed "s|.*/||"
cd ..
pwd | sed "s|.*/||" | grep -c . ' \
    'sub
1'

run_case "exit status of last pipeline stage" \
    'false | true
echo $?
true | false
echo $?' \
    '0
1'

run_case "command not found is 127" \
    'definitely-not-a-command-minish
echo $?' \
    '127'

run_case "export, expansion, unset" \
    'export GREETING=hello
echo $GREETING
echo ${GREETING}-world
unset GREETING
echo "[$GREETING]"' \
    'hello
hello-world
[]'

run_case "history" \
    'echo first
echo second
history' \
    'first
second
    1  echo first
    2  echo second
    3  history'

# Background launch prints "[id] pid" (pid varies), so check loosely.
run_case_contains "background job completes before wait returns" \
    'sleep 0.2 &
wait
echo done' \
    'done'

run_case_contains "jobs lists running job" \
    'sleep 2 &
jobs
wait
echo finished' \
    'Running'

run_case "exit builtin status" \
    'exit 7
echo unreachable' \
    ''

# Shell process exit code propagates the last status.
dir=$(mktemp -d)
(cd "$dir" && printf 'exit 7\n' | timeout 10 "$BIN" >/dev/null 2>&1)
rc=$?
rm -rf "$dir"
if [ "$rc" -eq 7 ]; then
    PASS=$((PASS + 1))
    printf 'ok   %s\n' "process exit code"
else
    FAIL=$((FAIL + 1))
    printf 'FAIL %s (rc=%s)\n' "process exit code" "$rc"
fi

printf '\n%d passed, %d failed\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
