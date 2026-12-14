#include "chat.h"
#include <fcntl.h>
#include <stdlib.h>

static volatile sig_atomic_t stopping = 0;

static void on_signal(int sig) {
    (void)sig;
    stopping = 1;
}

static int find_client(Shared *s, const char *login) {
    for (int i = 0; i < MAX_CLIENTS; ++i)
        if (s->clients[i].state == ACTIVE && strcmp(s->clients[i].login, login) == 0)
            return i;
    return -1;
}

static int find_group(Shared *s, const char *name) {
    for (int i = 0; i < MAX_GROUPS; ++i)
        if (s->groups[i].used && strcmp(s->groups[i].name, name) == 0)
            return i;
    return -1;
}

static void reply(Client *c, int ok, const char *text) {
    snprintf(c->reply, sizeof(c->reply), "%s", text);
    c->reply_ok = ok;
    c->reply_ready = 1;
}

/* Вызывать только при наличии свободного места в очереди. */
static void enqueue(Client *c, const char *message) {
    Inbox *q = &c->inbox;
    unsigned tail = (q->head + q->count) % INBOX_SIZE;
    snprintf(q->messages[tail], MESSAGE_SIZE, "%s", message);
    ++q->count;
}

static void append(char *buf, size_t capacity, const char *text) {
    size_t used = strlen(buf);
    snprintf(buf + used, capacity - used, "%s", text);
}

static void list_users(Shared *s, Client *c) {
    char buf[REPLY_SIZE] = "Online users:";
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        if (s->clients[i].state == ACTIVE) {
            append(buf, sizeof(buf), "\n  ");
            append(buf, sizeof(buf), s->clients[i].login);
        }
    }
    reply(c, 1, buf);
}

static void list_groups(Shared *s, Client *c) {
    char buf[REPLY_SIZE] = "Groups:";
    int count = 0;
    for (int g = 0; g < MAX_GROUPS; ++g) {
        if (!s->groups[g].used) continue;
        ++count;
        append(buf, sizeof(buf), "\n  ");
        append(buf, sizeof(buf), s->groups[g].name);
        if (c->member[g]) append(buf, sizeof(buf), " (joined)");
    }
    if (!count) append(buf, sizeof(buf), " none");
    reply(c, 1, buf);
}

static void handle_login(Shared *s, Client *c, const char *login) {
    if (!valid_name(login)) {
        c->state = REJECTED;
        reply(c, 0, "Invalid login");
    } else if (find_client(s, login) != -1) {
        c->state = REJECTED;
        reply(c, 0, "Login already in use");
    } else {
        snprintf(c->login, sizeof(c->login), "%s", login);
        c->state = ACTIVE;
        reply(c, 1, "Connected");
    }
}

static void handle_private(Shared *s, Client *c, const Request *r) {
    int target = find_client(s, r->target);
    if (target == -1) {
        reply(c, 0, "User is not online");
        return;
    }
    if (s->clients[target].inbox.count == INBOX_SIZE) {
        reply(c, 0, "Recipient inbox is full; try again");
        return;
    }
    char message[MESSAGE_SIZE];
    snprintf(message, sizeof(message), "[private] %s: %s", c->login, r->text);
    enqueue(&s->clients[target], message);
    reply(c, 1, "Message sent");
}

static void handle_create(Shared *s, Client *c, const char *name) {
    if (find_group(s, name) != -1) {
        reply(c, 0, "Group already exists");
        return;
    }
    for (int g = 0; g < MAX_GROUPS; ++g) {
        if (s->groups[g].used) continue;
        s->groups[g].used = 1;
        snprintf(s->groups[g].name, sizeof(s->groups[g].name), "%s", name);
        c->member[g] = 1;
        reply(c, 1, "Group created; you are a member");
        return;
    }
    reply(c, 0, "Group limit reached");
}

static void handle_group_message(Shared *s, int sender, int g, const char *text) {
    Client *c = &s->clients[sender];
    if (!c->member[g]) {
        reply(c, 0, "Join the group first");
        return;
    }
    /* Сначала проверяем всех получателей, чтобы не было частичной рассылки. */
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        Client *dest = &s->clients[i];
        if (i != sender && dest->state == ACTIVE && dest->member[g] &&
            dest->inbox.count == INBOX_SIZE) {
            reply(c, 0, "A group member inbox is full; try again");
            return;
        }
    }
    char message[MESSAGE_SIZE];
    snprintf(message, sizeof(message), "[group %s] %s: %s", s->groups[g].name, c->login, text);
    int recipients = 0;
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        Client *dest = &s->clients[i];
        if (i != sender && dest->state == ACTIVE && dest->member[g]) {
            enqueue(dest, message);
            ++recipients;
        }
    }
    char result[80];
    snprintf(result, sizeof(result), "Group message sent to %d member(s)", recipients);
    reply(c, 1, result);
}

static void handle_request(Shared *s, int index) {
    Client *c = &s->clients[index];
    Request r = c->request;
    c->request.command = NONE;
    /* Гарантируем завершение строк даже при некорректном запросе. */
    r.target[NAME_SIZE - 1] = '\0';
    r.text[TEXT_SIZE - 1] = '\0';

    if (c->state == CONNECTING && r.command == LOGIN) {
        handle_login(s, c, r.target);
        return;
    }
    if (c->state != ACTIVE) {
        reply(c, 0, "Not connected");
        return;
    }
    if (r.command == USERS) { list_users(s, c); return; }
    if (r.command == GROUPS) { list_groups(s, c); return; }
    if (!valid_name(r.target)) { reply(c, 0, "Invalid user/group name"); return; }
    if ((r.command == PRIVATE || r.command == GROUP) && r.text[0] == '\0') {
        reply(c, 0, "Empty message");
        return;
    }
    if (r.command == PRIVATE) { handle_private(s, c, &r); return; }
    if (r.command == CREATE) { handle_create(s, c, r.target); return; }

    int g = find_group(s, r.target);
    if (g == -1) { reply(c, 0, "Group not found"); return; }
    switch (r.command) {
        case JOIN:
            if (c->member[g]) reply(c, 0, "Already a group member");
            else { c->member[g] = 1; reply(c, 1, "Joined group"); }
            break;
        case LEAVE:
            if (!c->member[g]) reply(c, 0, "Not a group member");
            else { c->member[g] = 0; reply(c, 1, "Left group"); }
            break;
        case GROUP: handle_group_message(s, index, g, r.text); break;
        default: reply(c, 0, "Unknown request"); break;
    }
}

int main(void) {
    int guard = open(SERVER_LOCK, O_CREAT | O_RDWR, 0600);
    if (guard == -1) { perror("open server lock"); return EXIT_FAILURE; }
    if (flock(guard, LOCK_EX | LOCK_NB) == -1) {
        if (errno == EWOULDBLOCK || errno == EAGAIN) fprintf(stderr, "Server already running\n");
        else perror("flock server lock");
        close(guard);
        return EXIT_FAILURE;
    }

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) == -1 || sigaction(SIGTERM, &sa, NULL) == -1) {
        perror("sigaction"); close(guard); return EXIT_FAILURE;
    }

    /* Новый inode: старые клиенты не смогут писать в память нового сервера. */
    char temp[] = "chat.shared.XXXXXX";
    int fd = mkstemp(temp);
    if (fd == -1) { perror("mkstemp"); close(guard); return EXIT_FAILURE; }
    Shared *s = MAP_FAILED;
    int published = 0;
    int result = EXIT_FAILURE;
    if (ftruncate(fd, (off_t)sizeof(Shared)) == -1) { perror("ftruncate"); goto cleanup; }
    s = mmap(NULL, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (s == MAP_FAILED) { perror("mmap"); goto cleanup; }
    memset(s, 0, sizeof(*s));
    s->magic = MAGIC;
    s->server_pid = getpid();
    s->running = 1;
    if (rename(temp, SHARED_FILE) == -1) { perror("rename"); goto cleanup; }
    published = 1;
    printf("Server started (PID %ld). Press Ctrl+C to stop.\n", (long)getpid());
    fflush(stdout);

    result = EXIT_SUCCESS;
    while (!stopping) {
        if (lock_shared(fd) == -1) { perror("lock"); result = EXIT_FAILURE; break; }
        /* Освобождаем места клиентов, аварийно завершивших работу. */
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            Client *c = &s->clients[i];
            if (c->state != FREE && !process_alive(c->pid)) memset(c, 0, sizeof(*c));
        }
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            Client *c = &s->clients[i];
            if (c->state != FREE && c->request.command != NONE && !c->reply_ready)
                handle_request(s, i);
        }
        if (unlock_shared(fd) == -1) { perror("unlock"); result = EXIT_FAILURE; break; }
        sleep_tick();
    }
    if (lock_shared(fd) == 0) {
        s->running = 0;
        if (unlock_shared(fd) == -1) { perror("unlock"); result = EXIT_FAILURE; }
    } else { perror("lock at shutdown"); result = EXIT_FAILURE; }
    puts("Server stopped");

cleanup:
    if (published) {
        if (unlink(SHARED_FILE) == -1) { perror("unlink"); result = EXIT_FAILURE; }
    } else {
        if (unlink(temp) == -1) perror("unlink temporary file");
    }
    if (s != MAP_FAILED) munmap(s, sizeof(*s));
    close(fd);
    close(guard); /* Замок освобождается, сам lock-файл намеренно остаётся. */
    return result;
}
