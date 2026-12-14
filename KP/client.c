#include "chat.h"
#include <fcntl.h>
#include <sys/select.h>
#include <stdlib.h>

#define LINE_SIZE 1024

static volatile sig_atomic_t stopping = 0;

static void on_signal(int sig) {
    (void)sig;
    stopping = 1;
}

static int server_alive(const Shared *s) {
    return s->magic == MAGIC && s->running && process_alive(s->server_pid);
}

/* Резервируем место, но право входа подтверждает именно сервер. */
static int reserve_slot(Shared *s, int fd) {
    if (lock_shared(fd) == -1) return -1;
    int index = -1;
    if (server_alive(s)) {
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            if (s->clients[i].state != FREE) continue;
            Client *c = &s->clients[i];
            memset(c, 0, sizeof(*c));
            c->pid = getpid();
            c->state = CONNECTING;
            index = i;
            break;
        }
        if (index == -1) fprintf(stderr, "Server is full\n");
    } else fprintf(stderr, "Server is not running\n");
    if (unlock_shared(fd) == -1) return -1;
    return index;
}

static void release_slot(Shared *s, int fd, int index) {
    if (lock_shared(fd) == -1) { perror("lock at exit"); return; }
    Client *c = &s->clients[index];
    if (c->pid == getpid()) memset(c, 0, sizeof(*c));
    if (unlock_shared(fd) == -1) perror("unlock at exit");
}

/* Забираем сообщения и ответ в локальные буферы; печатаем после unlock. */
static int collect(Shared *s, int fd, int index, int *ok) {
    char messages[INBOX_SIZE][MESSAGE_SIZE];
    char response[REPLY_SIZE];
    unsigned n = 0;
    int ready = 0;
    if (lock_shared(fd) == -1) { perror("lock"); return -1; }
    Client *c = &s->clients[index];
    if (!server_alive(s) || c->state == FREE || c->pid != getpid()) {
        unlock_shared(fd);
        fprintf(stderr, "Disconnected from server\n");
        return -1;
    }
    Inbox *q = &c->inbox;
    while (q->count != 0) {
        memcpy(messages[n++], q->messages[q->head], MESSAGE_SIZE);
        q->head = (q->head + 1) % INBOX_SIZE;
        --q->count;
    }
    if (c->reply_ready) {
        memcpy(response, c->reply, REPLY_SIZE);
        *ok = c->reply_ok;
        ready = 1;
        c->reply_ready = 0;
    }
    if (unlock_shared(fd) == -1) { perror("unlock"); return -1; }
    for (unsigned i = 0; i < n; ++i) puts(messages[i]);
    if (ready) printf("%s %s\n", *ok ? "OK:" : "Error:", response);
    fflush(stdout);
    return ready;
}

/* Один запрос за раз: записали запрос, дождались ответа сервера. */
static int exchange(Shared *s, int fd, int index, const Request *r) {
    if (lock_shared(fd) == -1) { perror("lock"); return -1; }
    Client *c = &s->clients[index];
    if (!server_alive(s) || c->pid != getpid() || c->state == FREE) {
        unlock_shared(fd);
        fprintf(stderr, "Disconnected from server\n");
        return -1;
    }
    c->request = *r;
    if (unlock_shared(fd) == -1) { perror("unlock"); return -1; }
    while (!stopping) {
        int ok = 0;
        int ready = collect(s, fd, index, &ok);
        if (ready < 0) return -1;
        if (ready) return ok;
        sleep_tick();
    }
    return -1;
}

static void help(void) {
    puts("Commands:\n"
         "  /msg LOGIN TEXT     - send a private message\n"
         "  /create GROUP       - create and join a group\n"
         "  /join GROUP         - join a group\n"
         "  /group GROUP TEXT   - send a group message\n"
         "  /leave GROUP        - leave a group\n"
         "  /users              - list online users\n"
         "  /groups             - list groups\n"
         "  /help               - show commands\n"
         "  /quit               - disconnect");
}

static char *skip_spaces(char *s) {
    while (*s == ' ' || *s == '\t') ++s;
    return s;
}

/* Отделяем одно слово; остальная строка остаётся для текста сообщения. */
static char *next_word(char **rest) {
    char *start = skip_spaces(*rest);
    char *end = start;
    while (*end && *end != ' ' && *end != '\t') ++end;
    if (*end) *end++ = '\0';
    *rest = skip_spaces(end);
    return start;
}

/* 0 — продолжать, 1 — пользователь вышел, -1 — ошибка связи. */
static int handle_line(Shared *s, int fd, int index, char *line) {
    Request r = {0};
    char *rest = line;
    char *command = next_word(&rest);
    if (!*command) return 0;
    if (strcmp(command, "/quit") == 0 || strcmp(command, "/help") == 0) {
        if (*rest) { puts("Error: unexpected arguments"); return 0; }
        if (strcmp(command, "/quit") == 0) return 1;
        help();
        return 0;
    }
    if (strcmp(command, "/msg") == 0) r.command = PRIVATE;
    else if (strcmp(command, "/create") == 0) r.command = CREATE;
    else if (strcmp(command, "/join") == 0) r.command = JOIN;
    else if (strcmp(command, "/group") == 0) r.command = GROUP;
    else if (strcmp(command, "/leave") == 0) r.command = LEAVE;
    else if (strcmp(command, "/users") == 0) r.command = USERS;
    else if (strcmp(command, "/groups") == 0) r.command = GROUPS;
    else { puts("Error: unknown command; use /help"); return 0; }

    if (r.command != USERS && r.command != GROUPS) {
        char *target = next_word(&rest);
        if (!valid_name(target)) {
            puts("Error: name must contain 1-31 ASCII letters, digits, '_' or '-'");
            return 0;
        }
        snprintf(r.target, sizeof(r.target), "%s", target);
    }
    if (r.command == PRIVATE || r.command == GROUP) {
        size_t len = strlen(rest);
        if (len == 0 || len >= TEXT_SIZE) {
            printf("Error: message must contain 1-%d bytes\n", TEXT_SIZE - 1);
            return 0;
        }
        memcpy(r.text, rest, len + 1);
    } else if (*rest) {
        puts("Error: unexpected arguments");
        return 0;
    }
    return exchange(s, fd, index, &r) < 0 ? -1 : 0;
}

int main(int argc, char **argv) {
    if (argc != 2 || !valid_name(argv[1])) {
        fprintf(stderr, "Usage: %s LOGIN (1-31 ASCII letters, digits, '_' or '-')\n", argv[0]);
        return EXIT_FAILURE;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) == -1 || sigaction(SIGTERM, &sa, NULL) == -1) {
        perror("sigaction"); return EXIT_FAILURE;
    }
    int fd = open(SHARED_FILE, O_RDWR);
    if (fd == -1) { perror("open shared file (start server first)"); return EXIT_FAILURE; }
    struct stat info;
    if (fstat(fd, &info) == -1) { perror("fstat"); close(fd); return EXIT_FAILURE; }
    if (info.st_size != (off_t)sizeof(Shared)) {
        fprintf(stderr, "Invalid shared file size\n"); close(fd); return EXIT_FAILURE;
    }
    Shared *s = mmap(NULL, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (s == MAP_FAILED) { perror("mmap"); close(fd); return EXIT_FAILURE; }
    int index = reserve_slot(s, fd);
    int result = EXIT_FAILURE;
    if (index < 0) goto cleanup;
    Request login = {0};
    login.command = LOGIN;
    snprintf(login.target, sizeof(login.target), "%s", argv[1]);
    if (exchange(s, fd, index, &login) != 1) goto cleanup;
    help();
    result = EXIT_SUCCESS;

    /* select ждёт ввод в терминале не более 50 мс. */
    char line[LINE_SIZE];
    size_t used = 0;
    int overflow = 0;
    while (!stopping) {
        int ok = 0;
        if (collect(s, fd, index, &ok) < 0) { result = EXIT_FAILURE; break; }
        /* select изменяет набор дескрипторов и тайм-аут, поэтому
           перед каждым вызовом создаём их заново. */
        fd_set input;
        FD_ZERO(&input);
        FD_SET(STDIN_FILENO, &input);
        struct timeval timeout = {TICK_MS / 1000, (TICK_MS % 1000) * 1000};
        int ready = select(STDIN_FILENO + 1, &input, NULL, NULL, &timeout);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("select"); result = EXIT_FAILURE; break;
        }
        if (ready == 0 || !FD_ISSET(STDIN_FILENO, &input)) continue;
        char chunk[256];
        ssize_t n = read(STDIN_FILENO, chunk, sizeof(chunk));
        if (n < 0) {
            if (errno == EINTR) continue;
            perror("read"); result = EXIT_FAILURE; break;
        }
        if (n == 0) {
            /* Обрабатываем последнюю строку, даже если нет перевода строки. */
            if (used && !overflow) {
                line[used] = '\0';
                if (handle_line(s, fd, index, line) < 0 && !stopping) result = EXIT_FAILURE;
            } else if (overflow) puts("Error: input line too long or contains NUL");
            break;
        }
        for (ssize_t i = 0; i < n && !stopping; ++i) {
            char ch = chunk[i];
            if (ch == '\n') {
                if (overflow) puts("Error: input line too long or contains NUL");
                else {
                    if (used && line[used - 1] == '\r') --used;
                    line[used] = '\0';
                    int action = handle_line(s, fd, index, line);
                    if (action != 0) {
                        if (action < 0 && !stopping) result = EXIT_FAILURE;
                        goto cleanup;
                    }
                }
                used = 0;
                overflow = 0;
            } else if (ch == '\0' || used == sizeof(line) - 1) overflow = 1;
            else if (!overflow) line[used++] = ch;
        }
    }

cleanup:
    if (index >= 0) release_slot(s, fd, index);
    munmap(s, sizeof(*s));
    close(fd);
    puts("Client stopped");
    return result;
}
