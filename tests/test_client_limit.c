/*
 * Unit test for the client cap, NO database needed.
 *   1. The cap holds under a race of 2000 threads, and slots come back after release.
 *   2. Cap 0 means no cap.
 *   3. An over-the-cap client on a real TCP connection receives the frame "3031" and a clean
 *      close (no connection reset), even though it had already sent a request.
 * Build and run:  make test_client_limit && ./test_client_limit_out
 */
#include "../server/headers/client_limit.h"
#include "../lib/socket/socket.h"
#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define RACERS 2000
#define CAP 400
static pthread_barrier_t g_start;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_release = PTHREAD_COND_INITIALIZER;
static int g_accepted, g_refused, g_open;
static long g_peak;

static void *racer(void *arg) {
    (void)arg;
    pthread_barrier_wait(&g_start);
    bool ok = client_limit_acquire();
    pthread_mutex_lock(&g_mu);
    if (ok) {
        g_accepted++;
        long a = client_limit_active();
        if (a > g_peak) g_peak = a;
        while (!g_open) pthread_cond_wait(&g_release, &g_mu);   /* stay connected until told */
    } else {
        g_refused++;
    }
    pthread_mutex_unlock(&g_mu);
    if (ok) client_limit_release();
    return NULL;
}

static void run_race(long cap, int expect_accepted) {
    client_limit_init(cap);
    g_accepted = g_refused = g_open = 0;
    g_peak = 0;
    pthread_t t[RACERS];
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);   /* small stacks: many threads must fit on a small VM */
    pthread_barrier_init(&g_start, NULL, RACERS);
    for (int i = 0; i < RACERS; i++) {
        if (pthread_create(&t[i], &attr, racer, NULL) != 0) {   /* never wait on a barrier that cannot fill */
            fprintf(stderr, "cannot create thread %d (check 'ulimit -u'); test aborted\n", i);
            exit(2);
        }
    }
    pthread_attr_destroy(&attr);
    while (1) {                                    /* wait until every racer has decided */
        pthread_mutex_lock(&g_mu);
        int done = g_accepted + g_refused;
        pthread_mutex_unlock(&g_mu);
        if (done == RACERS) break;
        usleep(1000);
    }
    assert(g_accepted == expect_accepted);
    assert(client_limit_active() == expect_accepted);
    assert(cap == 0 || g_peak <= cap);
    pthread_mutex_lock(&g_mu);
    g_open = 1;
    pthread_cond_broadcast(&g_release);
    pthread_mutex_unlock(&g_mu);
    for (int i = 0; i < RACERS; i++) pthread_join(t[i], NULL);
    pthread_barrier_destroy(&g_start);
    assert(client_limit_active() == 0);            /* every slot came back */
}

static void test_cap(void) {
    run_race(CAP, CAP);
    printf("[1] cap %d, %d racing threads: exactly %d accepted, %d refused, peak %ld, slots all returned\n",
           CAP, RACERS, CAP, RACERS - CAP, g_peak);
    client_limit_init(3);
    assert(client_limit_acquire() && client_limit_acquire() && client_limit_acquire());
    assert(!client_limit_acquire());
    client_limit_release();
    assert(client_limit_acquire());                /* a freed slot is reusable at once */
    assert(!client_limit_acquire());
    client_limit_init(1000);
    run_race(0, RACERS);
    printf("[2] cap 0: all %d accepted (no software limit)\n", RACERS);
}

static void test_refuse_over_tcp(void) {
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    assert(bind(listener, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(listener, 8) == 0);
    socklen_t len = sizeof(addr);
    assert(getsockname(listener, (struct sockaddr *)&addr, &len) == 0);

    int client = socket(AF_INET, SOCK_STREAM, 0);
    assert(connect(client, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    int server_side = accept(listener, NULL, NULL);
    assert(server_side >= 0);

    /* the client sends its first request immediately, like the real clients do */
    assert(sendMessage(client, "LOGIN\r\nuser\r\n123456") == 0);
    usleep(50000);                                 /* the request is now unread in the server's socket */
    refuse_connection(server_side);

    char reply[16];
    assert(recv_frame(client, reply, sizeof(reply)) == 0);
    assert(strcmp(reply, "3031") == 0);
    char byte;
    assert(recv(client, &byte, 1, 0) == 0);        /* clean EOF, not ECONNRESET */
    close(client);
    close(listener);
    printf("[3] over-the-cap client got \"3031\" and a clean close even with its request unread\n");
}

int main(void) {
    test_cap();
    test_refuse_over_tcp();
    printf("ALL CLIENT LIMIT TESTS PASSED\n");
    return 0;
}
