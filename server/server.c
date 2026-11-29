#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>
#include "../db/connect.h"
#include "../lib/socket/socket.h"
#include "headers/client_limit.h"
#include "headers/db_pool.h"
#include "headers/function.h"
#include "headers/logger.h"
#include "headers/sweeper.h"

static void *serve_client(void *arg) {
    int fd = *(int *)arg;
    free(arg);
    pthread_detach(pthread_self());
    struct timeval idle_timeout = {.tv_sec = 30 * 60};
    Session session = {.role_id = -1};
    char request[MAX_RESP_BUF_SIZE + 1];
    char response[MAX_RESP_BUF_SIZE + 1];

    if (mysql_thread_init() != 0) {
        close(fd);
        client_limit_release();
        return NULL;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &idle_timeout, sizeof(idle_timeout)) == 0) {
        while (!session.closing && recv_frame(fd, request, sizeof(request)) == 0) {
            int code = dispatch_request(&session, request, response, sizeof(response));
            logResult(fd, "SEND", code);
            if (sendMessage(fd, response) < 0) break;
        }
    }
    clear_session(&session);
    mysql_thread_end();
    close(fd);
    client_limit_release();
    return NULL;
}

/* Raise the open-file soft limit to the hard limit and warn if the cap cannot fit. */
static void check_fd_limit(long max_clients) {
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) != 0) return;
    if (rl.rlim_cur < rl.rlim_max) {
        struct rlimit raised = {.rlim_cur = rl.rlim_max, .rlim_max = rl.rlim_max};
        if (setrlimit(RLIMIT_NOFILE, &raised) == 0) rl = raised;
    }
    long needed = max_clients + DEFAULT_DB_POOL_SIZE + FD_RESERVE;
    if (max_clients > 0 && rl.rlim_cur != RLIM_INFINITY && (long)rl.rlim_cur < needed)
        fprintf(stderr, "warning: open-file limit is %ld but %ld clients need about %ld; run 'ulimit -n %ld' first\n",
                (long)rl.rlim_cur, max_clients, needed, needed);
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Usage: ./server_out <port> [max_clients]   (default %d, 0 = no cap)\n", DEFAULT_MAX_CLIENTS);
        return 1;
    }
    long max_clients = DEFAULT_MAX_CLIENTS;
    if (argc == 3) {
        char *end = NULL;
        max_clients = strtol(argv[2], &end, 10);
        if (*argv[2] == '\0' || *end != '\0' || max_clients < 0) {
            fprintf(stderr, "max_clients must be a number >= 0 (0 = no cap)\n");
            return 1;
        }
    }
    client_limit_init(max_clients);
    check_fd_limit(max_clients);
    if (mysql_library_init(0, NULL, NULL) != 0) return 1;
    if (db_pool_init(SERVER, USER, PASSWORD, DATABASE, DEFAULT_DB_POOL_SIZE) != 0) {
        mysql_library_end();
        return 1;
    }
    initLogger();
    if (sweeper_start() != 0) fprintf(stderr, "warning: sweeper thread not started\n");

    int listener = socket(AF_INET, SOCK_STREAM, 0);
    int reuse = 1;
    struct sockaddr_in addr = {
        .sin_family = AF_INET, .sin_port = htons(atoi(argv[1])), .sin_addr.s_addr = htonl(INADDR_ANY)
    };
    if (listener < 0 || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        bind(listener, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(listener, LISTEN_BACKLOG) < 0) {
        perror("listen");
        if (listener >= 0) close(listener);
        db_pool_destroy();
        mysql_library_end();
        return 1;
    }
    fprintf(stderr, "listening on port %s, client cap %ld%s\n", argv[1], client_limit_max(),
            client_limit_max() == 0 ? " (none)" : "");
    for (;;) {
        int fd = accept(listener, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR || errno == ECONNABORTED) continue;
            if (errno == EMFILE || errno == ENFILE || errno == ENOBUFS || errno == ENOMEM) {
                perror("accept");       /* out of descriptors/memory: keep serving, retry shortly */
                usleep(10000);
                continue;
            }
            perror("accept");
            break;
        }
        if (!client_limit_acquire()) {
            logResult(fd, "REFUSE", SERVER_BUSY);
            refuse_connection(fd);
            continue;
        }
        int *arg = malloc(sizeof(*arg));
        if (arg) {
            *arg = fd;
            pthread_t tid;
            if (pthread_create(&tid, NULL, serve_client, arg) == 0) continue;
            free(arg);
        }
        close(fd);
        client_limit_release();
    }
    close(listener);
    return 1;
}
