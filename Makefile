CC     = gcc
CFLAGS = -Wall -Wextra -std=c11
TARGET = minishell
SRCS   = main.c parse.c execute.c builtins.c
OBJS   = $(SRCS:.c=.o)
HDRS   = parse.h execute.h builtins.h

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)

test: $(TARGET)
	bash tests/run_tests.sh
