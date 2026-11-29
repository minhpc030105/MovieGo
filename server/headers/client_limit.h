#ifndef MOVIEGO_CLIENT_LIMIT_H
#define MOVIEGO_CLIENT_LIMIT_H

#include <stdbool.h>

/*
 * Cap on simultaneously connected clients (no MySQL dependency, unit-tested).
 *
 * The number is a setting, not a hard-coded limit: ./server_out <port> [max_clients].
 * 0 means "no cap" (only the operating system limits: open files, threads, memory).
 * Pick it from measurement (open-file limit, memory per thread), see the report.
 */
#define DEFAULT_MAX_CLIENTS 1000
#define LISTEN_BACKLOG 512          /* was 20: a burst of connects above the backlog is delayed or dropped */
#define FD_RESERVE 64               /* descriptors kept for the DB pool, log, listener, ... */

void client_limit_init(long max_clients);

/* Call once per accepted connection. false = over the cap: do NOT start a thread, call refuse_connection(). */
bool client_limit_acquire(void);

/* Call exactly once when a client that got true from acquire is finished (every exit path). */
void client_limit_release(void);

long client_limit_active(void);
long client_limit_max(void);

/*
 * Answer an over-the-cap client with a normal frame "3031" (SERVER_BUSY), then close.
 * Pending bytes the client already sent are discarded first, otherwise close() would reset the
 * connection and the client could lose the 3031 reply. Never blocks the accept loop.
 */
void refuse_connection(int fd);

#endif
