#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <unistd.h>
#include "../db/connect.h"
#include "../lib/socket/socket.h"
#include "headers/db_pool.h"
#include "headers/function.h"
#include "headers/logger.h"
#include "headers/queryUser.h"
#include "headers/sweeper.h"

static atomic_int active_clients;

static void *serve_client(void *arg) {
    int fd = *(int *)arg;
    free(arg);
    pthread_detach(pthread_self());
    struct timeval idle_timeout = {.tv_sec = 30 * 60};
    Session session = {.role_id = -1};
    char request[MAX_RESP_BUF_SIZE + 1];
    char response[MAX_RESP_BUF_SIZE + 1];

    if (mysql_thread_init() == 0) {
        if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &idle_timeout, sizeof(idle_timeout)) == 0) {
            while (!session.closing && recv_frame(fd, request, sizeof(request)) == 0) {
                int code = dispatch_request(&session, request, response, sizeof(response));
                logResult(fd, "SEND", code);
                if (sendMessage(fd, response) < 0) break;
            }
        }
        clear_session(&session);
        mysql_thread_end();
    }
    close(fd);
    atomic_fetch_sub(&active_clients, 1);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: ./server_out <port>\n");
        return 1;
    }
    int max_clients = 120;
    const char *limit = getenv("MOVIEGO_MAX_CLIENTS");
    if (limit) {
        char *end;
        errno = 0;
        long parsed = strtol(limit, &end, 10);
        if (errno || end == limit || *end || parsed < 1 || parsed > INT_MAX) {
            fprintf(stderr, "MOVIEGO_MAX_CLIENTS must be a positive integer\n");
            return 1;
        }
        max_clients = (int)parsed;
    }
    if (mysql_library_init(0, NULL, NULL) != 0) return 1;
    if (db_pool_init(SERVER, USER, PASSWORD, DATABASE, DEFAULT_DB_POOL_SIZE) != 0) {
        mysql_library_end();
        return 1;
    }
    MYSQL *db = db_pool_acquire(DB_ACQUIRE_TIMEOUT_MS);
    int migrated = db ? user_migrate_legacy_passwords(db) : -1;
    if (db) db_pool_release(db);
    if (migrated != 0) {
        fprintf(stderr, "Could not migrate legacy account passwords\n");
        db_pool_destroy();
        mysql_library_end();
        return 1;
    }
    initLogger();

    int listener = socket(AF_INET, SOCK_STREAM, 0);
    int reuse = 1;
    struct sockaddr_in addr = {
        .sin_family = AF_INET, .sin_port = htons(atoi(argv[1])), .sin_addr.s_addr = htonl(INADDR_ANY)
    };
    if (listener < 0 || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        bind(listener, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(listener, max_clients) < 0) {
        perror("listen");
        if (listener >= 0) close(listener);
        db_pool_destroy();
        mysql_library_end();
        return 1;
    }
    if (sweeper_start() != 0) {
        fprintf(stderr, "Could not start booking sweeper\n");
        close(listener);
        db_pool_destroy();
        mysql_library_end();
        return 1;
    }
    for (;;) {
        int fd = accept(listener, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }
        if (atomic_load(&active_clients) >= max_clients) {
            char response[5];
            snprintf(response, sizeof(response), "%d", SERVER_BUSY);
            sendMessage(fd, response);
            close(fd);
            continue;
        }
        int *arg = malloc(sizeof(*arg));
        if (arg) {
            *arg = fd;
            pthread_t tid;
            atomic_fetch_add(&active_clients, 1);
            if (pthread_create(&tid, NULL, serve_client, arg) == 0) continue;
            atomic_fetch_sub(&active_clients, 1);
            free(arg);
        }
        close(fd);
    }
    close(listener);
    return 1;
}
