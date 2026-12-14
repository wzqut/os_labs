#ifndef CHAT_H
#define CHAT_H

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define SHARED_FILE "chat.shared"
#define SERVER_LOCK "chat.server.lock"
#define MAGIC 0x43484154u
#define MAX_CLIENTS 16
#define MAX_GROUPS 16
#define NAME_SIZE 32
#define TEXT_SIZE 512
#define MESSAGE_SIZE 640
#define INBOX_SIZE 32
#define REPLY_SIZE 2048
#define TICK_MS 50

typedef enum { FREE, CONNECTING, ACTIVE, REJECTED } ClientState;
typedef enum { NONE, LOGIN, PRIVATE, CREATE, JOIN, GROUP, LEAVE, USERS, GROUPS } Command;

typedef struct {
    Command command;
    char target[NAME_SIZE];
    char text[TEXT_SIZE];
} Request;

typedef struct {
    char messages[INBOX_SIZE][MESSAGE_SIZE];
    unsigned head;
    unsigned count;
} Inbox;

typedef struct {
    ClientState state;
    pid_t pid;
    char login[NAME_SIZE];
    int member[MAX_GROUPS];
    Request request;
    int reply_ready;
    int reply_ok;
    char reply[REPLY_SIZE];
    Inbox inbox;
} Client;

typedef struct {
    int used;
    char name[NAME_SIZE];
} Group;

typedef struct {
    uint32_t magic;
    int running;
    pid_t server_pid;
    Client clients[MAX_CLIENTS];
    Group groups[MAX_GROUPS];
} Shared;

/* Все обращения к общей памяти защищаются одним файловым замком. */
static inline int lock_shared(int fd) {
    int result;
    do { result = flock(fd, LOCK_EX); } while (result == -1 && errno == EINTR);
    return result;
}

static inline int unlock_shared(int fd) {
    int result;
    do { result = flock(fd, LOCK_UN); } while (result == -1 && errno == EINTR);
    return result;
}

static inline void sleep_tick(void) {
    struct timespec delay = {0, TICK_MS * 1000000L};
    nanosleep(&delay, NULL);
}

static inline int process_alive(pid_t pid) {
    if (pid <= 0) return 0;
    return kill(pid, 0) == 0 || errno == EPERM;
}

/* Логины и имена групп: 1–31 символ ASCII, без пробелов. */
static inline int valid_name(const char *s) {
    size_t n = strnlen(s, NAME_SIZE);
    if (n == 0 || n >= NAME_SIZE) return 0;
    for (size_t i = 0; i < n; ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
    }
    return 1;
}

#endif
