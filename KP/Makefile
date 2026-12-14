CC = clang
CPPFLAGS += -D_POSIX_C_SOURCE=200809L
ifeq ($(shell uname -s),Darwin)
CPPFLAGS += -D_DARWIN_C_SOURCE
endif
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic

.PHONY: all clean
all: server client

server: server.c chat.h
	$(CC) $(CPPFLAGS) $(CFLAGS) server.c -o server

client: client.c chat.h
	$(CC) $(CPPFLAGS) $(CFLAGS) client.c -o client

clean:
	rm -f server client
