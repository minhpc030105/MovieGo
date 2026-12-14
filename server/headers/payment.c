#include "booking_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Wallet payment (internal virtual wallet: users.balance + wallet_transactions).
 * The status flip PENDING -> PAID is the idempotency key: no extra token or table is
 * needed, a repeated PAY_BOOKING cannot charge twice. */

/* Lookup booking status owned by user_id.
 * Returns 0 on match (writing status), 1 if not found / not owned, -1 on DB error. */
static int booking_status(MYSQL *db, unsigned long long booking_id, unsigned long long user_id, char status[16]) {
    StmtRows *rows = stmt_select(db,
        "SELECT status FROM bookings WHERE id = ? AND user_id = ?", "uu", booking_id, user_id);
    if (!rows) return -1;
    if (rows->count == 0) {
        free_stmt_rows(rows);
        return 1;
    }
    snprintf(status, 16, "%s", rows->data[0][0]);
    free_stmt_rows(rows);
    return 0;
}

static bool lock_showtime_row(MYSQL *db, unsigned long long showtime) {
    StmtRows *rows = stmt_select(db, "SELECT id FROM showtimes WHERE id = ? FOR UPDATE", "u", showtime);
    if (!rows) return false;
    bool found = rows->count == 1;
    free_stmt_rows(rows);
    return found;
}

static int pay_in_transaction(MYSQL *db, Session *session, unsigned long long booking_id,
                              unsigned long long showtime,
                              char *resp_buf, size_t buf_size) {
    if (!tx_begin(db)) return DB_QUERY_ERROR;
    if (!lock_showtime_row(db, showtime)) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }

    /* 1. Conditional update: only a PENDING, unexpired booking of THIS user can be paid.
     *    The user_id condition closes the IDOR hole (paying someone else's order). */
    int n = stmt_execute(db,
        "UPDATE bookings SET status = 'PAID' "
        "WHERE id = ? AND user_id = ? AND status = 'PENDING' AND expires_at > NOW()",
        "uu", booking_id, session->user_id);
    if (n < 0) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    if (n == 0) {
        char status[16] = "";
        int st = booking_status(db, booking_id, session->user_id, status);
        tx_rollback(db);
        if (st < 0) return DB_QUERY_ERROR;
        if (st > 0) return BOOKING_NOT_FOUND;
        if (strcmp(status, "PAID") == 0) return PAY_ALREADY_DONE;   /* no second charge */
        return BOOKING_EXPIRED;                                     /* expired hold or cancelled */
    }

    /* 2. Charge the wallet only if the balance covers the server-computed total. */
    n = stmt_execute(db,
        "UPDATE users u JOIN bookings b ON b.user_id = u.id "
        "SET u.balance = u.balance - b.total_amount "
        "WHERE b.id = ? AND u.id = ? AND u.balance >= b.total_amount",
        "uu", booking_id, session->user_id);
    if (n < 0) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    if (n == 0) {
        tx_rollback(db);                       /* also undoes the PAID flip */
        return NOT_ENOUGH_BALANCE;
    }

    /* 3. Issue the real tickets. Explicit check first so SEAT_TAKEN does not depend on
     *    reading a MySQL error number; UNIQUE(showtime_id, seat_id) stays the last safety net. */
    int seat_count = 0, clash = 0;
    if (stmt_get_int(db, &seat_count, "SELECT COUNT(*) FROM booking_seats WHERE booking_id = ?",
                     "u", booking_id) != 0 || seat_count < 1 ||
        stmt_get_int(db, &clash,
                     "SELECT COUNT(*) FROM booking_seats bs JOIN bookings b ON b.id = bs.booking_id "
                     "JOIN tickets t ON t.showtime_id = b.showtime_id AND t.seat_id = bs.seat_id "
                     "WHERE bs.booking_id = ?", "u", booking_id) != 0) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    if (clash > 0) {
        tx_rollback(db);
        return SEAT_TAKEN;
    }
    n = stmt_execute(db,
        "INSERT INTO tickets (user_id, showtime_id, seat_id, booking_id) "
        "SELECT b.user_id, b.showtime_id, bs.seat_id, b.id "
        "FROM bookings b JOIN booking_seats bs ON bs.booking_id = b.id WHERE b.id = ?",
        "u", booking_id);
    if (n != seat_count) {
        int duplicate = n < 0 && mysql_errno(db) == 1062;   /* ER_DUP_ENTRY, best effort */
        tx_rollback(db);
        return duplicate ? SEAT_TAKEN : DB_QUERY_ERROR;
    }

    /* 4. Ledger line. */
    n = stmt_execute(db,
        "INSERT INTO wallet_transactions (user_id, booking_id, amount, type) "
        "SELECT user_id, id, total_amount, 'PAYMENT' FROM bookings WHERE id = ?",
        "u", booking_id);
    if (n != 1) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }

    StmtRows *info = stmt_select(db,
        "SELECT b.total_amount, u.balance FROM bookings b JOIN users u ON u.id = b.user_id WHERE b.id = ?",
        "u", booking_id);
    if (!info || info->count != 1) {
        if (info) free_stmt_rows(info);
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    ResponseBody body = {resp_buf, buf_size, 0};
    bool ok = append_line(&body, "BOOKING|%llu|PAID|%s|%s", booking_id, info->data[0][0], info->data[0][1]);
    free_stmt_rows(info);
    if (!ok) {
        tx_rollback(db);
        return RESPONSE_TOO_LARGE;
    }
    if (!tx_commit(db)) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    return PAY_BOOKING_SUCCESS;
}

/* PAY_BOOKING CRLF booking_id
 * Success 1220 + BOOKING|id|PAID|total|balance_after
 * Errors  3036 not yours / not found, 3033 already paid, 3034 hold expired or cancelled,
 *         3035 not enough balance, 3032 seat sold meanwhile, 3031 busy, 3022 database error. */
int handle_pay_booking(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    Fields fields;
    if (!read_fields(payload, "i", &fields)) return INVALID_REQUEST;
    unsigned long long booking_id = strtoull(fields.value[0], NULL, 10);

    /* Peek at the showtime with a SHORT borrow (no lock, no transaction) so the showtime lock
     * can be taken FIRST. Paying uses the same lock as booking, so a payment and a new hold on
     * the same showtime never interleave inside this process. */
    MYSQL *db = booking_db_acquire();
    if (!db) return SERVER_BUSY;
    StmtRows *peek = stmt_select(db,
        "SELECT showtime_id FROM bookings WHERE id = ? AND user_id = ?", "uu", booking_id, session->user_id);
    booking_db_release(db);
    if (!peek) return DB_QUERY_ERROR;
    if (peek->count == 0) {
        free_stmt_rows(peek);
        return BOOKING_NOT_FOUND;
    }
    unsigned long long showtime_id = strtoull(peek->data[0][0], NULL, 10);
    free_stmt_rows(peek);

    if (!showtime_lock(showtime_id)) return SERVER_BUSY;
    int code = SERVER_BUSY;
    db = booking_db_acquire();
    if (db) {
        code = pay_in_transaction(db, session, booking_id, showtime_id, resp_buf, buf_size);
        booking_db_release(db);
    }
    showtime_unlock(showtime_id);
    return code;
}

/* CANCEL_BOOKING CRLF booking_id : release the seats of an unpaid booking immediately.
 * Success 1230. Errors 3036 not found / not yours, 3038 already paid or already cancelled,
 * 3031 server busy, 3022 database error. Cancelling a PAID booking uses REFUND_BOOKING.
 * One conditional UPDATE, so no showtime lock is needed: freeing seats cannot create a
 * double booking, and a race with PAY_BOOKING is decided by the row lock on the booking. */
int handle_cancel_booking(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    (void)resp_buf;
    (void)buf_size;
    Fields fields;
    if (!read_fields(payload, "i", &fields)) return INVALID_REQUEST;
    unsigned long long booking_id = strtoull(fields.value[0], NULL, 10);

    MYSQL *db = booking_db_acquire();
    if (!db) return SERVER_BUSY;
    int code;
    int n = stmt_execute(db,
        "UPDATE bookings SET status = 'CANCELLED' WHERE id = ? AND user_id = ? AND status = 'PENDING'",
        "uu", booking_id, session->user_id);
    if (n == 1) {
        code = CANCEL_BOOKING_SUCCESS;
    } else if (n == 0) {
        char status[16] = "";
        int st = booking_status(db, booking_id, session->user_id, status);
        if (st < 0) code = DB_QUERY_ERROR;
        else if (st > 0) code = BOOKING_NOT_FOUND;
        else code = BOOKING_NOT_PENDING;
    } else {
        code = DB_QUERY_ERROR;
    }
    booking_db_release(db);
    return code;
}

static int write_balance(MYSQL *db, unsigned long long user_id, char *resp_buf, size_t buf_size) {
    char balance[32];
    if (stmt_get_string(db, balance, sizeof(balance), "SELECT balance FROM users WHERE id = ?",
                        "u", user_id) != 0) return DB_QUERY_ERROR;
    ResponseBody body = {resp_buf, buf_size, 0};
    return append_line(&body, "BALANCE|%s", balance) ? WALLET_BALANCE_SUCCESS : RESPONSE_TOO_LARGE;
}

int handle_wallet_balance(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    if (*payload) return INVALID_REQUEST;
    return write_balance(session->db, session->user_id, resp_buf, buf_size);
}

int handle_view_payments(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    Fields fields;
    unsigned long long before = 0;
    if (*payload) {
        if (!read_fields(payload, "i", &fields)) return INVALID_REQUEST;
        before = strtoull(fields.value[0], NULL, 10);
    }
    StmtRows *rows = stmt_select(session->db,
        "SELECT id, type, amount, COALESCE(booking_id, 0), created_at FROM wallet_transactions "
        "WHERE user_id = ? AND (? = 0 OR id < ?) ORDER BY id DESC LIMIT 100",
        "uuu", session->user_id, before, before);
    if (!rows) return DB_QUERY_ERROR;
    ResponseBody body = {resp_buf, buf_size, 0};
    int code = VIEW_PAYMENTS_SUCCESS;
    for (int i = 0; i < rows->count; i++) {
        char **row = rows->data[i];
        if (!append_line(&body, "TX|%s|%s|%s|%s|%s", row[0], row[1], row[2], row[3], row[4])) {
            code = RESPONSE_TOO_LARGE;
            break;
        }
    }
    free_stmt_rows(rows);
    return code;
}

static bool valid_amount(const char *amount) {
    size_t digits = strspn(amount, "0123456789");
    if (!digits || digits > 10) return false;
    if (amount[digits]) {
        const char *fraction = amount + digits + 1;
        size_t length = strlen(fraction);
        if (amount[digits] != '.' || length < 1 || length > 2 ||
            strspn(fraction, "0123456789") != length) return false;
    }
    return strpbrk(amount, "123456789") != NULL;
}

static int finish_wallet_write(MYSQL *db, unsigned long long user_id, int success,
                               char *resp_buf, size_t buf_size) {
    int code = write_balance(db, user_id, resp_buf, buf_size);
    if (code == WALLET_BALANCE_SUCCESS) {
        if (tx_commit(db)) return success;
        code = DB_QUERY_ERROR;
    }
    tx_rollback(db);
    return code;
}

static int change_wallet(MYSQL *db, unsigned long long user_id, const char *amount, bool topup,
                         char *resp_buf, size_t buf_size) {
    if (!valid_amount(amount)) return INVALID_WALLET_AMOUNT;
    if (!tx_begin(db)) return DB_QUERY_ERROR;
    const char *update = topup
        ? "UPDATE users SET balance = balance + CAST(? AS DECIMAL(12,2)) "
          "WHERE id = ? AND role_id = 2 AND balance <= 9999999999.99 - CAST(? AS DECIMAL(12,2))"
        : "UPDATE users SET balance = balance - CAST(? AS DECIMAL(12,2)) "
          "WHERE id = ? AND balance >= CAST(? AS DECIMAL(12,2))";
    int changed = stmt_execute(db, update, "sus", amount, user_id, amount);
    if (changed != 1) {
        tx_rollback(db);
        if (changed < 0) return DB_QUERY_ERROR;
        return topup ? WALLET_TOPUP_REJECTED : NOT_ENOUGH_BALANCE;
    }
    if (stmt_execute(db, "INSERT INTO wallet_transactions (user_id, amount, type) "
                         "VALUES (?, CAST(? AS DECIMAL(12,2)), ?)",
                     "uss", user_id, amount, topup ? "TOPUP" : "WITHDRAW") != 1) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    return finish_wallet_write(db, user_id, topup ? WALLET_TOPUP_SUCCESS : WALLET_WITHDRAW_SUCCESS,
                               resp_buf, buf_size);
}

int handle_wallet_topup(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    Fields fields;
    if (!read_fields(payload, "is", &fields)) return INVALID_REQUEST;
    return change_wallet(session->db, strtoull(fields.value[0], NULL, 10), fields.value[1], true,
                         resp_buf, buf_size);
}

int handle_wallet_withdraw(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    Fields fields;
    if (!read_fields(payload, "s", &fields)) return INVALID_REQUEST;
    return change_wallet(session->db, session->user_id, fields.value[0], false, resp_buf, buf_size);
}

static int refund_in_transaction(MYSQL *db, unsigned long long user_id, unsigned long long booking,
                                 unsigned long long showtime, char *resp_buf, size_t buf_size) {
    if (!tx_begin(db)) return DB_QUERY_ERROR;
    if (!lock_showtime_row(db, showtime)) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    int changed = stmt_execute(db,
        "UPDATE bookings b JOIN showtimes st ON st.id = b.showtime_id SET b.status = 'CANCELLED' "
        "WHERE b.id = ? AND b.user_id = ? AND b.status = 'PAID' "
        "AND st.start_time >= DATE_ADD(NOW(), INTERVAL 2 HOUR)",
        "uu", booking, user_id);
    if (changed != 1) {
        tx_rollback(db);
        return changed < 0 ? DB_QUERY_ERROR : REFUND_NOT_ALLOWED;
    }
    if (stmt_execute(db,
            "UPDATE users u JOIN bookings b ON b.user_id = u.id SET u.balance = u.balance + b.total_amount "
            "WHERE b.id = ? AND u.balance <= 9999999999.99 - b.total_amount", "u", booking) != 1 ||
        stmt_execute(db, "DELETE FROM tickets WHERE booking_id = ?", "u", booking) < 1 ||
        stmt_execute(db, "INSERT INTO wallet_transactions (user_id, booking_id, amount, type) "
                         "SELECT user_id, id, total_amount, 'REFUND' FROM bookings WHERE id = ?",
                     "u", booking) != 1) {
        tx_rollback(db);
        return DB_QUERY_ERROR;
    }
    return finish_wallet_write(db, user_id, REFUND_BOOKING_SUCCESS, resp_buf, buf_size);
}

/* REFUND_BOOKING CRLF ticket_id : cancel a PAID booking and refund its total_amount to wallet.
 * Allowed only for the ticket owner when the showtime starts at least 2 hours from NOW().
 * Deletes all tickets of the order (freeing UNIQUE(showtime_id, seat_id)) and logs REFUND.
 * Success 1254 + BALANCE|balance. Errors 3040 not eligible / too late, 3031 busy, 3022 DB error. */
int handle_refund_booking(Session *session, const char *payload, char *resp_buf, size_t buf_size) {
    Fields fields;
    if (!read_fields(payload, "i", &fields)) return INVALID_REQUEST;
    unsigned long long ticket = strtoull(fields.value[0], NULL, 10);
    MYSQL *db = booking_db_acquire();
    if (!db) return SERVER_BUSY;
    StmtRows *rows = stmt_select(db,
        "SELECT booking_id, showtime_id FROM tickets WHERE id = ? AND user_id = ? AND booking_id IS NOT NULL",
        "uu", ticket, session->user_id);
    booking_db_release(db);
    if (!rows) return DB_QUERY_ERROR;
    if (!rows->count) {
        free_stmt_rows(rows);
        return REFUND_NOT_ALLOWED;
    }
    unsigned long long booking = strtoull(rows->data[0][0], NULL, 10);
    unsigned long long showtime = strtoull(rows->data[0][1], NULL, 10);
    free_stmt_rows(rows);

    if (!showtime_lock(showtime)) return SERVER_BUSY;
    int code = SERVER_BUSY;
    db = booking_db_acquire();
    if (db) {
        code = refund_in_transaction(db, session->user_id, booking, showtime, resp_buf, buf_size);
        booking_db_release(db);
    }
    showtime_unlock(showtime);
    return code;
}
