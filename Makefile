CC      ?= cc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -O2 -g
LDFLAGS ?=

SRC := src/main.c src/parse.c src/exec.c src/builtins.c src/jobs.c
OBJ := $(SRC:.c=.o)
BIN := minish

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

src/main.o: src/builtins.h src/exec.h src/jobs.h src/parse.h
src/parse.o: src/parse.h
src/exec.o: src/exec.h src/builtins.h src/jobs.h src/parse.h
src/builtins.o: src/builtins.h src/jobs.h src/parse.h
src/jobs.o: src/jobs.h

test: $(BIN)
	./tests/run_tests.sh

clean:
	rm -f $(OBJ) $(BIN)

.PHONY: all test clean
