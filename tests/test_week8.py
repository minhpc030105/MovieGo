"""Acceptance checks against a running server with a disposable, seeded MovieGo database.

Uses fresh accounts and creates paid tickets. Run against test data, not a shared demo database.
"""

import argparse
import os
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from decimal import Decimal
from uuid import uuid4

from test_week7_booking import Client, parse_booking, request, seat_states


def balance(client):
    reply = client.ask("WALLET_BALANCE")
    assert reply[0] == "1250" and reply[1].startswith("BALANCE|"), reply
    return Decimal(reply[1].split("|")[1])


def free_seats(client, showtime):
    return [seat for seat, state in seat_states(client.ask("SHOW_SEATS", showtime)).items()
            if state == "AVAILABLE"]


def hold_and_pay(client, showtime, seats):
    reply = client.ask("BOOK_TICKETS", showtime, ",".join(map(str, seats)))
    assert reply[0] == "1210", reply
    booking, _, total, _ = parse_booking(reply[1])
    paid = client.ask("PAY_BOOKING", str(booking))
    assert paid[0] == "1220", paid
    return booking, Decimal(total)


def ticket_ids(client):
    reply = client.ask("VIEW_TICKETS")
    if reply == ["3013"]:
        return []
    assert reply[0] == "1080", reply[:2]
    return [row.split("|")[0].strip() for row in reply[2:] if "|" in row]


def check_wallet(connect, accounts, showtime, admin_password, near_showtime):
    owner, other, admin = [connect() for _ in range(3)]
    try:
        assert owner.login(accounts[0], "w8-test") == ["1010"]
        assert other.login(accounts[1], "w8-test") == ["1010"]
        assert admin.login("admin", admin_password) == ["1012"]
        users = admin.ask("SHOW_ALL_USERS")
        assert users[0] == "1300", users[:1]
        user_id = next(row.split("|")[0] for row in users[1:] if row.split("|")[2] == accounts[0])
        opening = balance(owner)
        assert owner.ask("WALLET_TOPUP", user_id, "100") == ["3029"]
        assert admin.ask("WALLET_TOPUP", user_id, "100.123") == ["3039"]
        assert admin.ask("WALLET_TOPUP", user_id, "100.50")[0] == "1252"
        assert owner.ask("WALLET_WITHDRAW", "9999999999.99") == ["3035"]
        assert owner.ask("WALLET_WITHDRAW", "25.25")[0] == "1253"
        expected = opening + Decimal("75.25")
        assert balance(owner) == expected

        seats = free_seats(owner, showtime)[:2]
        assert len(seats) == 2
        booking, total = hold_and_pay(owner, showtime, seats)
        assert balance(owner) == expected - total
        tickets = ticket_ids(owner)
        assert len(tickets) == 2
        assert other.ask("REFUND_BOOKING", tickets[0]) == ["3040"]
        assert admin.ask("DELETE_USER", user_id)[0] != "1301"
        assert owner.ask("REFUND_BOOKING", tickets[0])[0] == "1254"
        assert owner.ask("REFUND_BOOKING", tickets[1]) == ["3040"]
        assert balance(owner) == expected and ticket_ids(owner) == []
        assert set(seats) <= set(free_seats(other, showtime))
        ledger = owner.ask("VIEW_PAYMENTS")
        assert ledger[0] == "1251", ledger
        assert [row.split("|")[2] for row in ledger[1:]] == ["REFUND", "PAYMENT", "WITHDRAW", "TOPUP"]
        assert all(row.split("|")[4] == str(booking) for row in ledger[1:3])
        assert other.ask("VIEW_PAYMENTS") == ["1251"]

        if near_showtime:
            seat = free_seats(owner, near_showtime)[0]
            hold_and_pay(owner, near_showtime, [seat])
            ticket, = ticket_ids(owner)
            assert owner.ask("REFUND_BOOKING", ticket) == ["3040"]
            assert ticket_ids(owner) == [ticket]
            print("PASS refund blocked inside the two-hour cutoff")
    finally:
        for client in (owner, other, admin):
            client.close()
    print("PASS wallet permissions, top-up, withdrawal, ledger and single refund of a two-seat order")


def check_load(connect, accounts, showtime, other_showtime):
    count = len(accounts)
    contested = count // 2
    with connect().peer as peer:
        assert request(peer, "LOGIN", accounts[0], "w8-test") == ["1010"]
        hot = next(seat for seat, state in seat_states(request(peer, "SHOW_SEATS", showtime)).items()
                   if state == "AVAILABLE")
        other = [seat for seat, state in seat_states(request(peer, "SHOW_SEATS", other_showtime)).items()
                 if state == "AVAILABLE"]
        assert len(other) >= count - contested, "Not enough distinct available seats on the second showtime"
        assert request(peer, "LOGOUT") == ["1030"]

    start = threading.Barrier(count, timeout=35)

    def customer(i, username):
        client = connect()
        try:
            start.wait()
            assert client.login(username, "w8-test") == ["1010"]
            assert client.ask("SHOW_FILMS")[0] == "1073"
            show = showtime if i < contested else other_showtime
            seat = hot if i < contested else other[i - contested]
            assert seat in seat_states(client.ask("SHOW_SEATS", show))
            reply = client.ask("BOOK_TICKETS", show, str(seat))
            assert reply[0] in {"1210", "3032"}, (i, reply)
            if reply[0] == "3032":
                assert i < contested, (i, reply)
                return None
            booking, _, _, _ = parse_booking(reply[1])
            reply = client.ask("PAY_BOOKING", str(booking))
            assert reply[0] == "1220", (i, reply)
            tickets = ticket_ids(client)
            assert len(tickets) == 1, (i, tickets)
            return tickets[0]
        finally:
            client.close()

    started = time.monotonic()
    with ThreadPoolExecutor(max_workers=count) as pool:
        futures = [pool.submit(customer, i, name) for i, name in enumerate(accounts)]
        results = [future.result() for future in futures]
    tickets = [ticket for ticket in results if ticket is not None]
    assert len(tickets) == len(set(tickets)) == count - contested + 1
    elapsed = time.monotonic() - started
    print(f"PASS {count}/{count} clients in {elapsed:.2f}s: {len(tickets)} paid, "
          f"{count - len(tickets)} SEAT_TAKEN, zero unexpected responses")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--showtime", default="1")
    parser.add_argument("--other-showtime", default="4")
    parser.add_argument("--near-showtime", help="Optional test showtime starting in less than two hours")
    parser.add_argument("--admin-password", default=os.getenv("MOVIEGO_TEST_ADMIN_PASSWORD", "123456"))
    args = parser.parse_args()
    assert args.showtime != args.other_showtime

    def connect():
        return Client(args.host, args.port, 35)

    prefix = "w8" + uuid4().hex[:8]
    accounts = [f"{prefix}{i:03d}" for i in range(102)]
    with connect().peer as peer:
        for name in accounts:
            assert request(peer, "REGISTER", name, name, "w8-test") == ["1020"]
    check_wallet(connect, accounts[:2], args.showtime, args.admin_password, args.near_showtime)
    check_load(connect, accounts[2:], args.showtime, args.other_showtime)


if __name__ == "__main__":
    main()
