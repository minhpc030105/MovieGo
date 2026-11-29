#include "client_limit.h"
#include "../../lib/socket/socket.h"
#include <stdatomic.h>
#include <sys/socket.h>
#include <unistd.h>

static atomic_long g_active;
static long g_max = DEFAULT_MAX_CLIENTS;

void client_limit_init(long max_clients) {
    g_max = max_clients < 0 ? 0 : max_clients;
    atomic_store(&g_active, 0);
}

bool client_limit_acquire(void) {
    long now = atomic_fetch_add(&g_active, 1) + 1;
    if (g_max > 0 && now > g_max) {
        atomic_fetch_sub(&g_active, 1);
        return false;
    }
    return true;
}

void client_limit_release(void) { atomic_fetch_sub(&g_active, 1); }
long client_limit_active(void) { return atomic_load(&g_active); }
long client_limit_max(void) { return g_max; }

void refuse_connection(int fd) {
    sendMessage(fd, "3031");
    char sink[512];
    while (recv(fd, sink, sizeof(sink), MSG_DONTWAIT) > 0) {
    }
    shutdown(fd, SHUT_WR);
    close(fd);
}
